#include "tools/import/Load.h"

#include "db/PasswordStore.h"
#include "verity/tools/OwnerOnlyFile.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace verity::import {

namespace fs = std::filesystem;

const std::vector<LoadTable>& LoadTables()
{
    // the guilds before the characters that name them, the accounts before their characters and passwords
    static const std::vector<LoadTable> tables = {{"guilds", "endl_guilds", "ident"},
                                                  {"accounts", "endl_accounts", "ident"},
                                                  {"characters", "endl_characters", "ident"},
                                                  {"banlist", "endl_banlist", "ident"},
                                                  {"passwords", "endl_import_passwords", "ident_account"}};
    return tables;
}

void StageConverted(const std::string& path, const std::string& sqliteSchema, const Converted& rows)
{
    // The rows go to PATH.tmp, which becomes PATH once they are committed and the file is closed: a staging file
    // under its own name is always whole, so a --resume never takes what a stopped run left (an empty or part-written
    // database) for the conversion. A PATH.tmp that a crash left is made again.
    const fs::path whole(path);
    const std::string partial = path + ".tmp";
    std::error_code ec;
    if (fs::exists(whole, ec)) {
        throw std::runtime_error(path + " exists already");
    }
    fs::remove(fs::path(partial), ec);
    tools::CreateOwnerOnlyFile(partial); // accounts, password values, e-mail addresses: owner-only before any row
    try {
        db::FillNewSqliteDatabase(partial, sqliteSchema);
        auto staging = db::MakeSqliteConnection(partial);
        staging->open();
        db::AddPasswordHashColumn(*staging);
        db::CreateImportTables(*staging);
        staging->exec("BEGIN");
        WriteConverted(*staging, rows);
        staging->exec("COMMIT");
        staging->close();
        fs::rename(fs::path(partial), whole);
    } catch (...) {
        fs::remove(fs::path(partial), ec); // its connection is closed: the exception left the try block's scope
        throw;
    }
}

namespace {

std::string insertOf(const char* table, const db::ResultSet& r, std::size_t from, std::size_t to)
{
    std::string sql = std::string("INSERT INTO ") + table + " (";
    for (std::size_t i = 0; i < r.names.size(); ++i) {
        sql += (i > 0 ? "," : "") + r.names[i];
    }
    sql += ") VALUES ";
    for (std::size_t row = from; row < to; ++row) {
        sql += row > from ? ",(" : "(";
        for (std::size_t i = 0; i < r.rows[row].size(); ++i) {
            sql += (i > 0 ? "," : "") + db::MysqlLiteral(r.rows[row][i], db::FieldKind::Text);
        }
        sql += ')';
    }
    return sql;
}

long long keyOf(const db::ResultSet& r, std::size_t row, std::size_t keyColumn)
{
    return std::stoll(r.rows[row][keyColumn].value_or("0"));
}

} // namespace

bool LoadStaged(db::Connection& target, const std::string& stagingPath, const db::ImportRun& run,
                const LoadOptions& options, long long finishedAt)
{
    const auto& tables = LoadTables();
    std::size_t first = tables.size();
    for (std::size_t i = 0; i < tables.size(); ++i) {
        if (run.phase == tables[i].phase) {
            first = i;
        }
    }
    if (first == tables.size()) {
        throw std::runtime_error("endl_import_runs names the phase '" + run.phase + "', which no load has");
    }
    auto staging = db::MakeSqliteConnection(stagingPath);
    staging->open();
    // Below its first key a table holds no row of this load: the target's own rows, when --merge put the source after
    // them. Nothing there is deleted.
    auto belowFirst = [&](const LoadTable& table) {
        const auto r = staging->query(std::string("SELECT MIN(") + table.key + ") FROM " + table.table);
        const auto low = r->rows.empty() ? std::nullopt : r->rows[0][0];
        return low ? std::stoll(*low) - 1 : -1;
    };
    // what an interrupted batch may have left: the rest of this table, and the later tables, from the start
    for (std::size_t i = first; i < tables.size(); ++i) {
        const long long floor = belowFirst(tables[i]);
        if (floor < 0) {
            continue; // the staging file has none of this table's rows
        }
        const long long from = i == first ? std::max(run.lastIdent, floor) : floor;
        target.exec(std::string("DELETE FROM ") + tables[i].table + " WHERE " + tables[i].key + " > " +
                    std::to_string(from));
    }
    const std::size_t batchRows = options.batchRows == 0 ? 1 : options.batchRows;
    std::size_t batches = 0;
    for (std::size_t t = first; t < tables.size(); ++t) {
        const LoadTable& table = tables[t];
        const long long after = std::max(t == first ? run.lastIdent : 0LL, std::max(belowFirst(table), 0LL));
        const auto rows = staging->query(std::string("SELECT * FROM ") + table.table + " WHERE " + table.key + " > " +
                                         std::to_string(after) + " ORDER BY " + table.key);
        std::size_t keyColumn = rows->names.size();
        for (std::size_t i = 0; i < rows->names.size(); ++i) {
            if (rows->names[i] == table.key) {
                keyColumn = i;
            }
        }
        if (keyColumn == rows->names.size() && !rows->rows.empty()) {
            throw std::runtime_error(std::string("the staging file's ") + table.table + " has no " + table.key);
        }
        long long done = after;
        for (std::size_t from = 0; from < rows->rows.size(); from += batchRows) {
            const std::size_t to = std::min(rows->rows.size(), from + batchRows);
            const long long high = keyOf(*rows, to - 1, keyColumn);
            // the batch's whole range, so a batch loaded twice gives the same rows
            target.exec(std::string("DELETE FROM ") + table.table + " WHERE " + table.key + " > " +
                        std::to_string(done) + " AND " + table.key + " <= " + std::to_string(high));
            target.exec(insertOf(table.table, *rows, from, to));
            db::AdvanceImportRun(target, run.runId, table.phase, high);
            done = high;
            if (options.stopAfterBatches && ++batches >= *options.stopAfterBatches) {
                return false;
            }
        }
        if (t + 1 < tables.size()) {
            db::AdvanceImportRun(target, run.runId, tables[t + 1].phase, 0);
        }
    }
    db::FinishImportRun(target, run.runId, finishedAt);
    return true;
}

void BackupMysql(db::Connection& target, const std::string& path)
{
    if (fs::exists(path)) {
        throw std::runtime_error(path + " exists already");
    }
    fs::create_directories(fs::absolute(path).parent_path());
    tools::CreateOwnerOnlyFile(path); // the target's accounts: owner-only before any row
    // NOLINTNEXTLINE(bugprone-signed-bitwise): MSVC's std::ios::openmode is a plain int; the flags are positive
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw std::runtime_error("cannot write " + path);
    }
    out << "-- verity-dbtool import-eoserv: the target's endl_ tables before the import\n";
    const auto tables = target.query("SHOW TABLES LIKE 'endl\\_%'");
    for (const auto& name : tables->rows) {
        const std::string table = name.empty() ? std::string() : name[0].value_or("");
        if (table.empty()) {
            continue;
        }
        const auto r = target.query("SELECT * FROM `" + table + "`");
        for (const auto& row : r->rows) {
            out << "INSERT INTO `" << table << "` (";
            for (std::size_t i = 0; i < r->names.size(); ++i) {
                out << (i > 0 ? "," : "") << '`' << r->names[i] << '`';
            }
            out << ") VALUES (";
            for (std::size_t i = 0; i < row.size(); ++i) {
                out << (i > 0 ? "," : "") << db::MysqlLiteral(row[i], r->kinds[i]);
            }
            out << ");\n";
        }
    }
    out.close();
    if (!out) {
        throw std::runtime_error("cannot write " + path);
    }
}

} // namespace verity::import
