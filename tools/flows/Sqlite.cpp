#include "Sqlite.h"

#include "Flow.h"

#include "verity/tools/Text.h"

#include <sqlite3.h>

#include <utility>

namespace verity::flows {

namespace fs = std::filesystem;

namespace {

// MYSQL_CI: the two texts without their trailing spaces, compared without ASCII case.
int CompareCaseless(void*, int aSize, const void* aData, int bSize, const void* bData)
{
    auto trimmed = [](const void* data, int size) {
        std::string_view text(static_cast<const char*>(data), static_cast<std::size_t>(size));
        while (!text.empty() && text.back() == ' ') {
            text.remove_suffix(1);
        }
        return tools::Lower(std::string(text));
    };
    const std::string a = trimmed(aData, aSize);
    const std::string b = trimmed(bData, bSize);
    return a < b ? -1 : a > b ? 1 : 0;
}

struct Finalizer {
    void operator()(sqlite3_stmt* statement) const { sqlite3_finalize(statement); }
};

} // namespace

const Cell* Row::find(const std::string& name) const
{
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (names[i] == name) {
            return &cells[i];
        }
    }
    return nullptr;
}

Database::Database(const fs::path& file, Mode mode) : name_(Utf8(file))
{
    const int flags = mode == Mode::ReadOnly    ? SQLITE_OPEN_READONLY
                      : mode == Mode::ReadWrite ? SQLITE_OPEN_READWRITE
                                                : SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
    if (sqlite3_open_v2(name_.c_str(), &db_, flags, nullptr) != SQLITE_OK) {
        const std::string why = db_ != nullptr ? sqlite3_errmsg(db_) : "out of memory";
        sqlite3_close(db_);
        db_ = nullptr;
        throw FlowError("cannot open " + name_ + ": " + why);
    }
    sqlite3_busy_timeout(db_, 10000);
    sqlite3_create_collation(db_, "MYSQL_CI", SQLITE_UTF8, nullptr, CompareCaseless);
}

Database::~Database()
{
    sqlite3_close(db_);
}

void Database::PassMysqlFunctionsThrough()
{
    const auto first = [](sqlite3_context* context, int, sqlite3_value** values) {
        sqlite3_result_value(context, values[0]);
    };
    for (const auto& [name, arguments] :
         {std::pair{"MYSQL_INT", 3}, std::pair{"MYSQL_CHAR", 2}, std::pair{"MYSQL_DATE", 1}}) {
        sqlite3_create_function(db_, name, arguments, SQLITE_UTF8 | SQLITE_DETERMINISTIC, nullptr, first, nullptr,
                                nullptr);
    }
}

void Database::Script(const std::string& script)
{
    char* error = nullptr;
    if (sqlite3_exec(db_, script.c_str(), nullptr, nullptr, &error) != SQLITE_OK) {
        const std::string why = error != nullptr ? error : sqlite3_errmsg(db_);
        sqlite3_free(error);
        throw FlowError(name_ + ": " + why);
    }
}

std::vector<Row> Database::Rows(const std::string& sql, const std::vector<Value>& params)
{
    sqlite3_stmt* prepared = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &prepared, nullptr) != SQLITE_OK) {
        throw FlowError(name_ + ": " + sqlite3_errmsg(db_));
    }
    const std::unique_ptr<sqlite3_stmt, Finalizer> statement(prepared);
    for (std::size_t i = 0; i < params.size(); ++i) {
        const int at = static_cast<int>(i + 1);
        if (const auto* number = std::get_if<long long>(&params[i])) {
            sqlite3_bind_int64(prepared, at, *number);
        } else if (const auto* text = std::get_if<std::string>(&params[i])) {
            sqlite3_bind_text(prepared, at, text->data(), static_cast<int>(text->size()), SQLITE_TRANSIENT);
        } else {
            sqlite3_bind_null(prepared, at);
        }
    }
    std::vector<Row> rows;
    for (int step = sqlite3_step(prepared); step != SQLITE_DONE; step = sqlite3_step(prepared)) {
        if (step != SQLITE_ROW) {
            throw FlowError(name_ + ": " + sqlite3_errmsg(db_));
        }
        Row row;
        for (int c = 0; c < sqlite3_column_count(prepared); ++c) {
            Cell cell;
            switch (sqlite3_column_type(prepared, c)) {
            case SQLITE_INTEGER:
                cell.type = Cell::Type::Integer;
                cell.integer = sqlite3_column_int64(prepared, c);
                break;
            case SQLITE_FLOAT:
                cell.type = Cell::Type::Real;
                cell.real = sqlite3_column_double(prepared, c);
                break;
            case SQLITE_TEXT:
            case SQLITE_BLOB: {
                cell.type = sqlite3_column_type(prepared, c) == SQLITE_TEXT ? Cell::Type::Text : Cell::Type::Blob;
                const auto* data = static_cast<const char*>(sqlite3_column_blob(prepared, c));
                cell.bytes.assign(data != nullptr ? data : "",
                                  static_cast<std::size_t>(sqlite3_column_bytes(prepared, c)));
                break;
            }
            default:
                break;
            }
            row.names.emplace_back(sqlite3_column_name(prepared, c));
            row.cells.push_back(std::move(cell));
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<std::string> Database::Columns(const std::string& table)
{
    std::vector<std::string> names;
    for (const Row& row : Rows("PRAGMA table_info(`" + table + "`)")) {
        names.push_back(row.find("name")->bytes);
    }
    return names;
}

std::vector<Row> Query(const fs::path& db, const std::string& sql, const std::vector<std::string>& params)
{
    Database database(db, Database::Mode::ReadOnly);
    return database.Rows(sql, std::vector<Value>(params.begin(), params.end()));
}

} // namespace verity::flows
