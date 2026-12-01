// SQLite under the original's MySQL SQL (SEMANTICS.md S-SQL). Per connection:
// - ENCODE/DECODE: MySQL's algorithm (MysqlCrypt); NOW(): local 'YYYY-MM-DD HH:MM:SS'; LENGTH(): bytes, as MySQL's
//   LENGTH (SQLite counts UTF-8 characters, and the data is latin1);
// - the MYSQL_CI collation the schema puts on CHAR columns: latin1 case-insensitive, trailing spaces ignored;
// - results: CHAR columns lose trailing spaces (MySQL CHAR); DATE columns are read as DATE whatever the delimiter
//   they were written with ('2026/11/24' from the original's DateString, or NOW()'s date and time);
// - SHOW TABLE STATUS: MyISAM-style rows from the catalogue (Name, Engine, Version, Row_format, Rows, ...).
#include "db/Database.h"
#include "db/MysqlCrypt.h"
#include "db/MysqlDialect.h"
#include "verity/tools/OwnerOnlyFile.h"

#include <sqlite3.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string_view>

namespace verity::db {

namespace {

std::string_view argText(sqlite3_value* v)
{
    const auto* p = sqlite3_value_text(v);
    const int n = sqlite3_value_bytes(v);
    return p == nullptr ? std::string_view()
                        : std::string_view(reinterpret_cast<const char*>(p), static_cast<std::size_t>(n));
}

void fnEncode(sqlite3_context* ctx, int argc, sqlite3_value** argv)
{
    if (argc != 2 || sqlite3_value_type(argv[0]) == SQLITE_NULL) {
        sqlite3_result_null(ctx);
        return;
    }
    const std::string out = MysqlEncode(argText(argv[0]), argText(argv[1]));
    sqlite3_result_text(ctx, out.data(), static_cast<int>(out.size()), SQLITE_TRANSIENT);
}

void fnDecode(sqlite3_context* ctx, int argc, sqlite3_value** argv)
{
    if (argc != 2 || sqlite3_value_type(argv[0]) == SQLITE_NULL) {
        sqlite3_result_null(ctx);
        return;
    }
    const std::string out = MysqlDecode(argText(argv[0]), argText(argv[1]));
    sqlite3_result_text(ctx, out.data(), static_cast<int>(out.size()), SQLITE_TRANSIENT);
}

void fnNow(sqlite3_context* ctx, int /*argc*/, sqlite3_value** /*argv*/)
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[32];
    const std::size_t n = std::strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S", &local);
    sqlite3_result_text(ctx, text, static_cast<int>(n), SQLITE_TRANSIENT);
}

void fnLength(sqlite3_context* ctx, int argc, sqlite3_value** argv)
{
    if (argc != 1 || sqlite3_value_type(argv[0]) == SQLITE_NULL) {
        sqlite3_result_null(ctx);
        return;
    }
    sqlite3_result_int64(ctx, static_cast<sqlite3_int64>(argText(argv[0]).size()));
}

unsigned char foldLatin1(unsigned char c)
{
    if (c >= 'a' && c <= 'z') {
        return static_cast<unsigned char>(c - 32);
    }
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) {
        return static_cast<unsigned char>(c - 32);
    }
    return c;
}

int collateMysqlCi(void* /*arg*/, int n1, const void* p1, int n2, const void* p2)
{
    const auto* a = static_cast<const unsigned char*>(p1);
    const auto* b = static_cast<const unsigned char*>(p2);
    while (n1 > 0 && a[n1 - 1] == ' ') {
        --n1;
    }
    while (n2 > 0 && b[n2 - 1] == ' ') {
        --n2;
    }
    const int n = std::min(n1, n2);
    for (int i = 0; i < n; ++i) {
        const unsigned char x = foldLatin1(a[i]);
        const unsigned char y = foldLatin1(b[i]);
        if (x != y) {
            return x < y ? -1 : 1;
        }
    }
    return n1 == n2 ? 0 : (n1 < n2 ? -1 : 1);
}

std::string upperOf(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

FieldKind kindOfDecl(const char* decl, bool& isChar)
{
    isChar = false;
    if (decl == nullptr) {
        return FieldKind::Text;
    }
    const std::string d = upperOf(decl);
    if (d.find("INT") != std::string::npos) {
        return FieldKind::Integer;
    }
    if (d.find("DATE") != std::string::npos) {
        return FieldKind::Date;
    }
    if (d.find("REAL") != std::string::npos || d.find("FLOA") != std::string::npos ||
        d.find("DOUB") != std::string::npos || d.find("DECIMAL") != std::string::npos) {
        return FieldKind::Float;
    }
    isChar = d.rfind("CHAR", 0) == 0;
    return FieldKind::Text;
}

// A DATE column's value as 'YYYY-MM-DD', whatever delimiter it was written with; MySQL's zero date when unreadable.
std::string normaliseDate(std::string_view s)
{
    int y = 0;
    int m = 0;
    int d = 0;
    std::size_t i = 0;
    auto number = [&](int digits, int& out) {
        int n = 0;
        int count = 0;
        while (i < s.size() && count < digits && std::isdigit(static_cast<unsigned char>(s[i])) != 0) {
            n = n * 10 + (s[i] - '0');
            ++i;
            ++count;
        }
        out = n;
        return count > 0;
    };
    auto delimiter = [&] {
        if (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])) == 0) {
            ++i;
            return true;
        }
        return false;
    };
    if (!(number(4, y) && delimiter() && number(2, m) && delimiter() && number(2, d))) {
        return "0000-00-00";
    }
    char out[16];
    std::snprintf(out, sizeof out, "%04d-%02d-%02d", y, m, d);
    return out;
}

// The storage rules the schema's triggers apply (docs/server/SCHEMA.md), MySQL non-strict mode.

// MYSQL_CHAR(x, n): CHAR(n) keeps n bytes, and its padding spaces are not part of the value.
void fnMysqlChar(sqlite3_context* ctx, int /*argc*/, sqlite3_value** argv)
{
    if (sqlite3_value_type(argv[0]) == SQLITE_NULL) {
        sqlite3_result_null(ctx);
        return;
    }
    const auto n = static_cast<std::size_t>(std::max<sqlite3_int64>(0, sqlite3_value_int64(argv[1])));
    std::string_view v = argText(argv[0]);
    v = v.substr(0, std::min(v.size(), n));
    while (!v.empty() && v.back() == ' ') {
        v.remove_suffix(1);
    }
    sqlite3_result_text(ctx, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT);
}

// MYSQL_INT(x, lo, hi): a number is rounded, a text gives its leading number (0 if none), then the type's range
// clamps it.
void fnMysqlInt(sqlite3_context* ctx, int /*argc*/, sqlite3_value** argv)
{
    const int type = sqlite3_value_type(argv[0]);
    if (type == SQLITE_NULL) {
        sqlite3_result_null(ctx);
        return;
    }
    const sqlite3_int64 lo = sqlite3_value_int64(argv[1]);
    const sqlite3_int64 hi = sqlite3_value_int64(argv[2]);
    double value = 0;
    if (type == SQLITE_INTEGER) {
        const sqlite3_int64 i = sqlite3_value_int64(argv[0]);
        sqlite3_result_int64(ctx, std::clamp(i, lo, hi));
        return;
    }
    if (type == SQLITE_FLOAT) {
        value = sqlite3_value_double(argv[0]);
    } else {
        const std::string text(argText(argv[0]));
        value = std::strtod(text.c_str(), nullptr);
    }
    const double rounded = value < 0 ? std::ceil(value - 0.5) : std::floor(value + 0.5);
    const double clamped = std::clamp(rounded, static_cast<double>(lo), static_cast<double>(hi));
    sqlite3_result_int64(ctx, static_cast<sqlite3_int64>(clamped));
}

// MYSQL_DATE(x): any delimiter, stored as YYYY-MM-DD; NOW()'s time part is dropped; garbage is the zero date.
void fnMysqlDate(sqlite3_context* ctx, int /*argc*/, sqlite3_value** argv)
{
    if (sqlite3_value_type(argv[0]) == SQLITE_NULL) {
        sqlite3_result_null(ctx);
        return;
    }
    const std::string d = normaliseDate(argText(argv[0]));
    sqlite3_result_text(ctx, d.data(), static_cast<int>(d.size()), SQLITE_TRANSIENT);
}

void registerMysqlFunctions(sqlite3* db)
{
    const int flags = SQLITE_UTF8 | SQLITE_DETERMINISTIC;
    sqlite3_create_function(db, "ENCODE", 2, flags, nullptr, fnEncode, nullptr, nullptr);
    sqlite3_create_function(db, "DECODE", 2, flags, nullptr, fnDecode, nullptr, nullptr);
    sqlite3_create_function(db, "LENGTH", 1, flags, nullptr, fnLength, nullptr, nullptr);
    sqlite3_create_function(db, "NOW", 0, SQLITE_UTF8, nullptr, fnNow, nullptr, nullptr);
    sqlite3_create_function(db, "MYSQL_CHAR", 2, flags, nullptr, fnMysqlChar, nullptr, nullptr);
    sqlite3_create_function(db, "MYSQL_INT", 3, flags, nullptr, fnMysqlInt, nullptr, nullptr);
    sqlite3_create_function(db, "MYSQL_DATE", 1, flags, nullptr, fnMysqlDate, nullptr, nullptr);
    sqlite3_create_collation(db, "MYSQL_CI", SQLITE_UTF8, nullptr, collateMysqlCi);
}

class Statement {
public:
    Statement(sqlite3* db, const std::string& sql)
    {
        const char* tail = nullptr;
        if (sqlite3_prepare_v2(db, sql.c_str(), static_cast<int>(sql.size()), &stmt_, &tail) != SQLITE_OK) {
            const std::string message = sqlite3_errmsg(db);
            sqlite3_finalize(stmt_);
            stmt_ = nullptr;
            throw Error(message);
        }
    }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    Statement(Statement&&) = delete;
    Statement& operator=(Statement&&) = delete;
    ~Statement() { sqlite3_finalize(stmt_); }
    sqlite3_stmt* get() const { return stmt_; }

private:
    sqlite3_stmt* stmt_ = nullptr;
};

class SqliteConnection final : public Connection {
public:
    explicit SqliteConnection(std::string path) : path_(std::move(path)) {}
    SqliteConnection(const SqliteConnection&) = delete;
    SqliteConnection(SqliteConnection&&) = delete;
    SqliteConnection& operator=(const SqliteConnection&) = delete;
    SqliteConnection& operator=(SqliteConnection&&) = delete;
    ~SqliteConnection() override { close(); }

    void open() override
    {
        if (db_ != nullptr) {
            return;
        }
        // The database must exist (made by verity-dbtool): a missing file fails like an unreachable MySQL server.
        if (sqlite3_open_v2(path_.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
            const std::string message = db_ != nullptr ? sqlite3_errmsg(db_) : "out of memory";
            sqlite3_close(db_);
            db_ = nullptr;
            throw Error("cannot open " + path_ + ": " + message);
        }
        sqlite3_busy_timeout(db_, 5000);
        registerMysqlFunctions(db_);
    }

    void close() override
    {
        if (db_ != nullptr) {
            sqlite3_close_v2(db_);
            db_ = nullptr;
        }
    }

    bool isOpen() const override { return db_ != nullptr; }

    std::unique_ptr<ResultSet> query(const std::string& sql) override
    {
        requireOpen();
        const Translated t = TranslateMysql(sql);
        if (t.showTableStatus) {
            return tableStatus();
        }
        return run(t.sql);
    }

    long long exec(const std::string& sql) override
    {
        requireOpen();
        const Translated t = TranslateMysql(sql);
        if (t.showTableStatus) {
            return 0;
        }
        const Statement stmt(db_, t.sql);
        int rc = SQLITE_ROW;
        while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
        }
        if (rc != SQLITE_DONE) {
            throw Error(sqlite3_errmsg(db_));
        }
        return sqlite3_changes(db_);
    }

private:
    void requireOpen() const
    {
        if (db_ == nullptr) {
            throw Error("database not connected");
        }
    }

    std::unique_ptr<ResultSet> run(const std::string& sql)
    {
        const Statement stmt(db_, sql);
        auto result = std::make_unique<ResultSet>();
        const int columns = sqlite3_column_count(stmt.get());
        std::vector<bool> isChar(static_cast<std::size_t>(columns), false);
        std::vector<bool> declared(static_cast<std::size_t>(columns), false);
        for (int c = 0; c < columns; ++c) {
            const auto idx = static_cast<std::size_t>(c);
            result->names.emplace_back(sqlite3_column_name(stmt.get(), c));
            const char* decl = sqlite3_column_decltype(stmt.get(), c);
            bool ch = false;
            result->kinds.push_back(kindOfDecl(decl, ch));
            isChar[idx] = ch;
            declared[idx] = decl != nullptr;
        }
        int rc = SQLITE_ROW;
        bool first = true;
        while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
            std::vector<std::optional<std::string>> row;
            row.reserve(static_cast<std::size_t>(columns));
            for (int c = 0; c < columns; ++c) {
                const auto idx = static_cast<std::size_t>(c);
                const int type = sqlite3_column_type(stmt.get(), c);
                if (first && !declared[idx]) { // an expression (SUM, COUNT ...): typed by its value
                    result->kinds[idx] = type == SQLITE_INTEGER ? FieldKind::Integer
                                         : type == SQLITE_FLOAT ? FieldKind::Float
                                                                : FieldKind::Text;
                }
                if (type == SQLITE_NULL) {
                    row.emplace_back(std::nullopt);
                    continue;
                }
                const auto* p = sqlite3_column_text(stmt.get(), c);
                const int n = sqlite3_column_bytes(stmt.get(), c);
                std::string value(reinterpret_cast<const char*>(p), static_cast<std::size_t>(n));
                if (isChar[idx]) {
                    while (!value.empty() && value.back() == ' ') {
                        value.pop_back();
                    }
                }
                if (result->kinds[idx] == FieldKind::Date) {
                    value = normaliseDate(value);
                }
                row.emplace_back(std::move(value));
            }
            first = false;
            result->rows.push_back(std::move(row));
        }
        if (rc != SQLITE_DONE) {
            throw Error(sqlite3_errmsg(db_));
        }
        return result;
    }

    // MySQL 5.0's SHOW TABLE STATUS columns; the original reads Name (0), Row_format (3) and Rows (4).
    std::unique_ptr<ResultSet> tableStatus()
    {
        auto tables = run("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%' "
                          "ORDER BY name");
        auto result = std::make_unique<ResultSet>();
        result->names = {"Name",           "Engine",         "Version",         "Row_format",   "Rows",
                         "Avg_row_length", "Data_length",    "Max_data_length", "Index_length", "Data_free",
                         "Auto_increment", "Create_time",    "Update_time",     "Check_time",   "Collation",
                         "Checksum",       "Create_options", "Comment"};
        result->kinds.assign(result->names.size(), FieldKind::Text);
        result->kinds[2] = FieldKind::Integer;
        result->kinds[4] = FieldKind::Integer;
        for (const auto& t : tables->rows) {
            const std::string name = t[0].value_or("");
            bool fixed = true;
            auto columns = run("PRAGMA table_info(\"" + name + "\")");
            for (const auto& col : columns->rows) {
                const std::string type = upperOf(col[2].value_or(""));
                if (type.find("VARCHAR") != std::string::npos || type.find("TEXT") != std::string::npos ||
                    type.find("BLOB") != std::string::npos) {
                    fixed = false;
                }
            }
            auto count = run("SELECT COUNT(*) FROM \"" + name + "\"");
            std::vector<std::optional<std::string>> row(result->names.size());
            row[0] = name;
            row[1] = std::string("MyISAM");
            row[2] = std::string("10");
            row[3] = std::string(fixed ? "Fixed" : "Dynamic");
            row[4] = count->rows.at(0).at(0).value_or("0");
            row[14] = std::string("latin1_swedish_ci");
            row[17] = std::string("");
            result->rows.push_back(std::move(row));
        }
        return result;
    }

    std::string path_;
    sqlite3* db_ = nullptr;
};

// The schema into a database just opened, with the MySQL functions it may call; closes it.
void applySchema(sqlite3* db, const std::string& schemaSql);

} // namespace

std::unique_ptr<Connection> MakeSqliteConnection(const std::string& path)
{
    return std::make_unique<SqliteConnection>(path);
}

void CreateSqliteDatabase(const std::string& path, const std::string& schemaSql)
{
    sqlite3* db = nullptr;
    const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_EXRESCODE;
    {
        // Refuse an existing file: open read-only first; success means it is there.
        sqlite3* probe = nullptr;
        const bool exists = sqlite3_open_v2(path.c_str(), &probe, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK;
        sqlite3_close(probe);
        if (exists) {
            throw Error(path + " exists already");
        }
    }
    // The accounts and their password values go in it: owner-only from the start (CONFIG.md, [database]). SQLite
    // keeps an existing file's access rules, and gives its journal the database's own on POSIX.
    try {
        tools::CreateOwnerOnlyFile(path);
    } catch (const std::exception& e) {
        throw Error("cannot create " + path + ": " + e.what());
    }
    try {
        if (sqlite3_open_v2(path.c_str(), &db, flags, nullptr) != SQLITE_OK) {
            sqlite3_close(db);
            throw Error("cannot create " + path);
        }
        applySchema(db, schemaSql);
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        throw;
    }
}

void FillNewSqliteDatabase(const std::string& path, const std::string& schemaSql)
{
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size != 0) {
        throw Error(ec ? "cannot read " + path : path + " is not an empty file");
    }
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_EXRESCODE, nullptr) != SQLITE_OK) {
        sqlite3_close(db);
        throw Error("cannot open " + path);
    }
    applySchema(db, schemaSql);
}

namespace {

void applySchema(sqlite3* db, const std::string& schemaSql)
{
    registerMysqlFunctions(db);
    char* message = nullptr;
    const int rc = sqlite3_exec(db, schemaSql.c_str(), nullptr, nullptr, &message);
    const std::string text = message != nullptr ? message : "";
    sqlite3_free(message);
    sqlite3_close(db);
    if (rc != SQLITE_OK) {
        throw Error("schema: " + text);
    }
}

} // namespace

} // namespace verity::db
