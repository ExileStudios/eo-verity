// verity-dbtool: the SQLite database of the port, and the way in from (and back to) the original MySQL database.
//
//   verity-dbtool init   <db.sqlite>                 a new, empty endless_db (server/sql/schema.sqlite.sql, and the
//                                                    password_hash column)
//   verity-dbtool import <dump.sql> <db.sqlite>      the rows of a mysqldump of endless_db (into a new database;
//                                                    password_hash when the dump has it)
//   verity-dbtool export <db.sqlite> <out.sql>       the rows as MySQL INSERT statements, mysqldump escaping
//                                                    (not the resume tokens: session state)
//   verity-dbtool verify <dump.sql> <db.sqlite>      row for row: every table of the dump equals the database (rows
//                                                    matched by primary key, in any order)
//
// [security] password_hash = argon2id (docs/server/CONFIG.md, SCHEMA.md); <target> is <db.sqlite>, or
// --config FILE for the database of a settings file (run from the server folder; FILE's [security] parameters are
// used, and VERITY_* overrides apply):
//   verity-dbtool upgrade-schema <target>                       adds endl_accounts.password_hash (once)
//   verity-dbtool migrate-passwords <target> --backup <file>    backs endl_accounts up to <file> (which must not
//                                                              exist), then hashes every legacy password
//   verity-dbtool restore-accounts <target> <file>              endl_accounts from such a backup again
// Only counts are printed, never a password or a hash.
//
// Moving from EOSERV or etheos (docs/server/EOSERV_IMPORT.md, docs/MIGRATING_FROM_EOSERV.md):
//   verity-dbtool setup --sqlite <db.sqlite> [--check]   a new database with the import tables (an existing one
//                                                         is checked, never changed)
//   verity-dbtool setup --mysql --user NAME ...           a MariaDB database, every table, and a user with SELECT,
//                                                         INSERT, UPDATE and DELETE only (tools/Setup.h)
//   verity-dbtool import-eoserv --from sqlite:PATH|dump:PATH|csv:DIR ... --to <db.sqlite> | --config FILE
//                                                         the source's accounts, characters, guilds and bans
//                                                         (--check, --dry-run, --report json; exit codes 0-6)
//   verity-dbtool verify-import --from ... --to ...      the source mapped again and compared with the target, field
//                                                         by field (10.3)
//   verity-dbtool set-password <target> <account>         a new password from stdin or VERITY_SET_PASSWORD_FILE
//   verity-dbtool ban-account <target> <account>          the original's permanent account ban (banned = 1);
//   verity-dbtool unban-account <target> <account>        unban-account lifts it. Both need the server stopped
//
// The dump is parsed, not run: only INSERT statements are taken (CREATE/DROP/LOCK and comments are skipped), and
// they go through the same MySQL dialect translation the server uses, into tables that apply MySQL's storage rules.
#include "app/Seh.h"
#include "app/Settings.h"
#include "db/Database.h"
#include "db/MysqlDialect.h"
#include "db/PasswordStore.h"
#include "resume/Resume.h"
#include "tools/Setup.h"
#include "tools/import/Command.h"
#include "tools/import/Report.h"
#include "tools/import/Source.h"
#include "verity/tools/Text.h"
#include "verity/tools/ToolMain.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

extern const char* const kVeritySqliteSchema; // generated from server/sql/schema.sqlite.sql
extern const char* const kVerityMysqlSchema;  // generated from server/sql/schema.mysql.sql

namespace {

using Row = std::vector<std::optional<std::string>>;

// The dump's statements and INSERTs, read as import-eoserv reads them (tools/import/Source.h).
std::vector<std::string> splitStatements(const std::string& text)
{
    return verity::import::SplitStatements(text);
}

bool startsWithWord(const std::string& s, const char* word)
{
    return verity::import::StartsWithWord(s, word);
}

std::string insertTable(const std::string& s)
{
    return verity::import::InsertTable(s);
}

std::vector<std::string> insertColumns(const std::string& s)
{
    return verity::import::InsertColumns(s);
}

std::vector<Row> insertRows(const std::string& s)
{
    return verity::import::InsertRows(s, verity::import::EmptyValues::Kept);
}

// A file or database a command needs is not there: the exit codes import-eoserv gives a missing input
// (EOSERV_IMPORT.md 8.6), 5 for what a command reads from and 4 for the database it changes. Each is checked before
// anything is opened, as SQLite would make an empty database at a path that has none.
void needInput(const std::string& path, const char* what)
{
    if (!std::filesystem::is_regular_file(path)) {
        throw verity::tools::ExitError(std::string(what) + " " + path + " does not exist",
                                       verity::tools::kExitSourceUnknown);
    }
}

void needTarget(const std::string& path)
{
    if (!std::filesystem::is_regular_file(path)) {
        throw verity::tools::ExitError("the database " + path +
                                           " does not exist: make it with verity-dbtool init or setup",
                                       verity::tools::kExitTargetNotReady);
    }
}

void init(const std::string& path)
{
    if (std::filesystem::exists(path)) {
        throw std::runtime_error(path + " exists already");
    }
    // The folder it goes in (data/ of a fresh server folder) is made first.
    const std::filesystem::path folder = std::filesystem::absolute(path).parent_path();
    std::error_code made;
    std::filesystem::create_directories(folder, made);
    if (made || !std::filesystem::is_directory(folder)) {
        throw std::runtime_error("cannot make the folder " + folder.string() + " for " + path + ": " +
                                 (made ? made.message() : "a file of that name is in the way"));
    }
    verity::db::CreateSqliteDatabase(path, kVeritySqliteSchema);
}

std::size_t columnCount(verity::db::Connection& c, const std::string& table)
{
    return c.query("PRAGMA table_info(" + table + ")")->rows.size();
}

// What came after the base schema, made in an imported database only when its dump has it, so a 1.0.0 dump is
// imported as before:
// - endl_accounts.password_hash, which init and upgrade-schema add (A-PWHASH) and an export writes: named in a column
//   list or, in a mysqldump without one, the one value past the base schema's (the column is the table's last);
// - endl_resume_tokens, the server's own (A-RESUME), with its schema: an export leaves it out, but an older export or
//   a mysqldump may have its rows.
void addLaterSchema(verity::db::Connection& c, const std::string& table, const std::vector<std::string>& columns,
                    const std::vector<Row>& rows)
{
    if (table == verity::resume::kTokensTable) {
        c.exec(verity::resume::kTokensSchema);
        return;
    }
    if (table != "endl_accounts" || verity::db::HasPasswordHashColumn(c)) {
        return;
    }
    const bool named = std::find(columns.begin(), columns.end(), "password_hash") != columns.end();
    const bool extra = columns.empty() && !rows.empty() && rows.front().size() == columnCount(c, table) + 1;
    if (named || extra) {
        verity::db::AddPasswordHashColumn(c);
    }
}

std::vector<std::string> tableNames(verity::db::Connection& c)
{
    std::vector<std::string> names;
    const auto r = c.query("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%' "
                           "ORDER BY name");
    for (const auto& row : r->rows) {
        names.push_back(row[0].value_or(""));
    }
    return names;
}

// The table's primary key: the indexes of its columns in key order (PRAGMA table_info's pk column), empty for a table
// without one (endl_server).
std::vector<std::size_t> primaryKey(verity::db::Connection& c, const std::string& table)
{
    std::map<long long, std::size_t> key;
    const auto info = c.query("PRAGMA table_info(" + table + ")");
    for (const auto& column : info->rows) {
        const long long position = column.size() > 5 && column[5] ? std::atoll(column[5]->c_str()) : 0;
        if (position > 0 && column[0]) {
            key[position] = static_cast<std::size_t>(std::atoll(column[0]->c_str()));
        }
    }
    std::vector<std::size_t> columns;
    for (const auto& [position, index] : key) {
        columns.push_back(index);
    }
    return columns;
}

struct Comparison {
    std::size_t equal = 0;
    std::vector<std::string> problems;
};

// verify's comparison of one table. A dump need not list its rows in key order (a mysqldump of a table written out of
// order, a hand-made dump) and the database reads them back in rowid order, so rows are matched by the table's primary
// key: a dump row equals the database row with its key, and a key on one side only is a problem. A table without a
// primary key is compared as a multiset: each dump row takes an equal database row, and what is left over on either
// side is a problem.
Comparison compareRows(const std::string& table, const std::vector<std::size_t>& key,
                       const std::vector<std::string>& names, const std::vector<Row>& dump,
                       const std::vector<Row>& database)
{
    const auto keyOf = [&key](const Row& row) {
        Row values;
        for (const std::size_t column : key) {
            values.push_back(column < row.size() ? row[column] : std::nullopt);
        }
        return values;
    };
    const auto named = [&](const Row& values) {
        std::string text = table + " row";
        for (std::size_t i = 0; i < key.size(); ++i) {
            text += (i > 0 ? ", " : " ") + (key[i] < names.size() ? names[key[i]] : std::string("?")) + " " +
                    values[i].value_or("NULL");
        }
        return text;
    };
    Comparison result;
    if (key.empty()) {
        std::map<Row, std::size_t> left;
        for (const Row& row : database) {
            ++left[row];
        }
        for (std::size_t i = 0; i < dump.size(); ++i) {
            const auto found = left.find(dump[i]);
            if (found != left.end() && found->second > 0) {
                --found->second;
                ++result.equal;
            } else {
                result.problems.push_back(table + " dump row " + std::to_string(i + 1) + " is not in the database");
            }
        }
        for (const auto& [row, count] : left) {
            for (std::size_t i = 0; i < count; ++i) {
                result.problems.push_back(table + ": a database row is not in the dump");
            }
        }
        return result;
    }
    std::map<Row, const Row*> stored;
    for (const Row& row : database) {
        stored.emplace(keyOf(row), &row);
    }
    std::map<Row, bool> inDump;
    for (const Row& row : dump) {
        const Row values = keyOf(row);
        if (!inDump.emplace(values, true).second) {
            result.problems.push_back(named(values) + " is in the dump twice");
            continue;
        }
        const auto found = stored.find(values);
        if (found == stored.end()) {
            result.problems.push_back(named(values) + " is not in the database");
        } else if (*found->second == row) {
            ++result.equal;
        } else {
            result.problems.push_back(named(values) + " differs");
        }
    }
    for (const auto& [values, row] : stored) {
        if (inDump.find(values) == inDump.end()) {
            result.problems.push_back(named(values) + " is not in the dump");
        }
    }
    return result;
}

// The database a password command works on, and the Argon2id parameters to use.
struct Target {
    std::unique_ptr<verity::db::Connection> connection;
    verity::security::PasswordPolicy policy;
    std::vector<std::string> rest; // the arguments that are not part of the target
};

Target target(const std::vector<std::string>& args)
{
    Target t;
    std::string config;
    std::string backup;
    std::vector<std::string> positional;
    for (std::size_t i = 1; i < args.size(); ++i) {
        if ((args[i] == "--config" || args[i] == "--backup") && i + 1 < args.size()) {
            (args[i] == "--config" ? config : backup) = args[i + 1];
            ++i;
        } else {
            positional.push_back(args[i]);
        }
    }
    verity::db::Config database;
    if (!config.empty()) {
        const auto settings = verity::app::LoadSettings(config);
        verity::security::ValidatePolicy(settings.passwords);
        t.policy = settings.passwords;
        database = settings.database;
    } else {
        if (positional.empty()) {
            throw std::runtime_error("no database: give <db.sqlite> or --config FILE");
        }
        database.sqlitePath = positional.front();
        positional.erase(positional.begin());
    }
    if (database.backend == "sqlite") {
        needTarget(database.sqlitePath);
    }
    t.connection = verity::db::MakeConnection(database);
    t.connection->open();
    if (!backup.empty()) {
        t.rest.push_back("--backup");
        t.rest.push_back(backup);
    }
    t.rest.insert(t.rest.end(), positional.begin(), positional.end());
    return t;
}

int passwordCommand(const std::vector<std::string>& args)
{
    Target t = target(args);
    if (args[0] == "upgrade-schema" && t.rest.empty()) {
        std::printf(verity::db::AddPasswordHashColumn(*t.connection)
                        ? "endl_accounts.password_hash added\n"
                        : "endl_accounts.password_hash is there already: nothing to do\n");
        return 0;
    }
    if (args[0] == "migrate-passwords" && t.rest.size() == 2 && t.rest[0] == "--backup") {
        const std::string& file = t.rest[1];
        if (std::filesystem::exists(file)) {
            throw std::runtime_error("the backup file " + file + " exists already: give a new one");
        }
        if (!verity::db::HasPasswordHashColumn(*t.connection)) {
            throw std::runtime_error(
                "endl_accounts has no password_hash column: run verity-dbtool upgrade-schema first");
        }
        std::size_t saved = 0;
        {
            std::ofstream out(file, std::ios::binary);
            if (!out) {
                throw std::runtime_error("cannot write the backup file " + file);
            }
            saved = verity::db::BackupAccounts(*t.connection, out);
        }
        std::printf("backup: %zu accounts in %s\n", saved, file.c_str());
        const auto counts = verity::db::MigratePasswords(*t.connection, t.policy);
        std::printf("accounts %zu: hashed now %zu, hashed already %zu, without a password %zu\n", counts.accounts,
                    counts.hashed, counts.alreadyHashed, counts.noPassword);
        return 0;
    }
    if (args[0] == "restore-accounts" && t.rest.size() == 1) {
        needInput(t.rest[0], "the backup file");
        const std::size_t rows = verity::db::RestoreAccounts(*t.connection, verity::tools::ReadFile(t.rest[0]));
        std::printf("restored %zu accounts\n", rows);
        return 0;
    }
    return -1;
}

// Every command, as `verity-dbtool --help` lists them (import-eoserv, verify-import, setup, set-password and the ban
// commands give their own with --help)
const char* const kUsage =
    "usage: verity-dbtool init <db> | import <dump.sql> <db> | export <db> <out.sql> | "
    "verify <dump.sql> <db>\n"
    "       verity-dbtool upgrade-schema <target> | migrate-passwords <target> --backup <file> | "
    "restore-accounts <target> <file>\n"
    "       verity-dbtool setup --sqlite <db> [--check] | setup --mysql --user <name> ... | import-eoserv ... | "
    "verify-import ...\n"
    "       verity-dbtool set-password <target> <account>\n"
    "       verity-dbtool ban-account <target> <account> | unban-account <target> <account>\n"
    "       <target>: <db.sqlite> or --config FILE\n"
    "       verity-dbtool --version\n";

int run(const std::vector<std::string>& args)
{
    // --help is a request, not a usage error: the usage on stdout, exit 0 (the six commands below answer it themselves)
    const bool own =
        !args.empty() && (args[0] == "import-eoserv" || args[0] == "verify-import" || args[0] == "setup" ||
                          args[0] == "set-password" || args[0] == "ban-account" || args[0] == "unban-account");
    if (!own && verity::import::AsksForHelp(args)) {
        std::fputs(kUsage, stdout);
        return 0;
    }
    if (args.size() == 1 && args[0] == "--version") {
        std::printf("verity-dbtool %s\n", VERITY_VERSION);
        return 0;
    }
    if (args.size() == 2 && args[0] == "init") {
        init(args[1]);
        // A new database is ready for either [security] password_hash: the example config sets argon2id, which needs
        // the password_hash column; legacy never reads it (CONFIG.md, Security). An import makes it only when its
        // dump has it (addLaterSchema).
        auto c = verity::db::MakeSqliteConnection(args[1]);
        c->open();
        verity::db::AddPasswordHashColumn(*c);
        std::printf("created %s\n", args[1].c_str());
        return 0;
    }
    if (args.size() == 3 && args[0] == "import") {
        needInput(args[1], "the dump");
        init(args[2]);
        auto c = verity::db::MakeSqliteConnection(args[2]);
        c->open();
        std::map<std::string, std::size_t> counts;
        c->exec("BEGIN");
        for (const auto& statement : splitStatements(verity::tools::ReadFile(args[1]))) {
            if (!startsWithWord(statement, "INSERT")) {
                continue;
            }
            const std::string table = insertTable(statement);
            const auto rows = insertRows(statement);
            addLaterSchema(*c, table, insertColumns(statement), rows);
            counts[table] += rows.size();
            c->exec(statement);
        }
        c->exec("COMMIT");
        for (const auto& [table, n] : counts) {
            std::printf("%-18s %zu rows\n", table.c_str(), n);
        }
        return 0;
    }
    if (args.size() == 3 && args[0] == "export") {
        needInput(args[1], "the database");
        auto c = verity::db::MakeSqliteConnection(args[1]);
        c->open();
        std::ofstream out(args[2], std::ios::binary);
        out << "-- verity-dbtool export of " << args[1] << "\n";
        for (const auto& table : tableNames(*c)) {
            if (table == verity::resume::kTokensTable) {
                continue; // session state, not data (CONFIG.md, Moving data)
            }
            const auto r = c->query("SELECT * FROM " + table + " ORDER BY rowid");
            for (const auto& row : r->rows) {
                out << "INSERT INTO `" << table << "` (";
                for (std::size_t i = 0; i < r->names.size(); ++i) {
                    out << (i > 0 ? "," : "") << '`' << r->names[i] << '`';
                }
                out << ") VALUES (";
                for (std::size_t i = 0; i < row.size(); ++i) {
                    out << (i > 0 ? "," : "") << verity::db::MysqlLiteral(row[i], r->kinds[i]);
                }
                out << ");\n";
            }
        }
        return 0;
    }
    if (args.size() == 3 && args[0] == "verify") {
        needInput(args[1], "the dump");
        needInput(args[2], "the database");
        std::map<std::string, std::vector<Row>> dump;
        for (const auto& statement : splitStatements(verity::tools::ReadFile(args[1]))) {
            if (startsWithWord(statement, "INSERT")) {
                auto rows = insertRows(statement);
                auto& list = dump[insertTable(statement)];
                list.insert(list.end(), rows.begin(), rows.end());
            }
        }
        auto c = verity::db::MakeSqliteConnection(args[2]);
        c->open();
        int problems = 0;
        for (const auto& [table, rows] : dump) {
            const auto r = c->query("SELECT * FROM " + table + " ORDER BY rowid");
            const Comparison compared = compareRows(table, primaryKey(*c, table), r->names, rows, r->rows);
            for (const std::string& problem : compared.problems) {
                if (++problems <= 20) {
                    std::printf("%s\n", problem.c_str());
                }
            }
            std::printf("%-18s dump %zu, database %zu, equal %zu\n", table.c_str(), rows.size(), r->rows.size(),
                        compared.equal);
        }
        std::printf(problems == 0 ? "verify: OK\n" : "verify: %d rows differ\n", problems);
        return problems == 0 ? 0 : 1;
    }
    if (!args.empty() && (args[0] == "import-eoserv" || args[0] == "verify-import" || args[0] == "setup" ||
                          args[0] == "set-password" || args[0] == "ban-account" || args[0] == "unban-account")) {
        verity::import::Context context{
            VERITY_VERSION, kVeritySqliteSchema, &std::cout, &std::cerr, &std::cin, {}, {}, {}};
        context.mysqlSchema = kVerityMysqlSchema;
        const std::vector<std::string> rest(args.begin() + 1, args.end());
        if (args[0] == "import-eoserv") {
            return verity::import::ImportEoserv(rest, context);
        }
        if (args[0] == "verify-import") {
            return verity::import::VerifyImport(rest, context);
        }
        if (args[0] == "setup") {
            return verity::tools::Setup(rest, context);
        }
        if (args[0] == "set-password") {
            return verity::import::SetPassword(rest, context);
        }
        return verity::import::BanAccount(rest, context, args[0] == "ban-account");
    }
    if (!args.empty() &&
        (args[0] == "upgrade-schema" || args[0] == "migrate-passwords" || args[0] == "restore-accounts")) {
        if (const int code = passwordCommand(args); code >= 0) {
            return code;
        }
    }
    std::fputs(kUsage, stderr);
    return 2;
}

} // namespace

namespace {

// Every command ends with "exit N" (verity/tools/ToolMain.h): on stdout, or on stderr after the summary when
// import-eoserv --report json keeps stdout for the JSON report (its exit_code). A usage error ends with it too. Only
// --version is left alone: it prints the version and nothing else, which verity-release reads.
verity::tools::ExitLine exitLineOf(const std::vector<std::string>& args)
{
    using verity::tools::ExitLine;
    if (args.size() == 1 && args[0] == "--version") {
        return ExitLine::None;
    }
    if (!args.empty() && args[0] == "import-eoserv") {
        for (std::size_t i = 1; i + 1 < args.size(); ++i) {
            if (args[i] == "--report" && args[i + 1] == "json") {
                return ExitLine::Stderr;
            }
        }
    }
    return ExitLine::Stdout;
}

} // namespace

int main(int argc, char** argv)
{
    try {
        verity::app::InstallCrashReporting(); // a crash logs and exits, never a dialog
        const std::vector<std::string> args(argv + 1, argv + argc);
        return verity::tools::ToolMain("verity-dbtool", [&args] { return run(args); }, exitLineOf(args));
    } catch (const std::exception&) {
        return 1; // out of memory before ToolMain could report anything
    }
}
