// The port's database layer under DBTables.hpp (ADAPTATIONS.md A-BDE): the original's MySQL SQL text, run on SQLite
// (default) or on MariaDB/MySQL, giving whole result sets back to TQuery.
#pragma once

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace verity::db {

// What BDE made of a column: integer, floating point, date (TDateField) or text.
enum class FieldKind { Integer, Float, Date, Text };

struct ResultSet {
    std::vector<std::string> names;
    std::vector<FieldKind> kinds;
    std::vector<std::vector<std::optional<std::string>>> rows; // text form; nullopt is NULL
};

class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Config {
    std::string backend = "sqlite"; // "sqlite" or "mysql"
    std::string sqlitePath = "./data/endless_db.sqlite";
    std::string host = "127.0.0.1";
    int port = 3306;
    std::string user;
    std::string password;
    std::string database = "endless_db";
};

class Connection {
public:
    Connection() = default;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&&) = delete;
    Connection& operator=(Connection&&) = delete;
    virtual ~Connection() = default;

    virtual void open() = 0; // throws Error
    virtual void close() = 0;
    virtual bool isOpen() const = 0;
    // A statement that returns rows (SELECT, SHOW). Throws Error.
    virtual std::unique_ptr<ResultSet> query(const std::string& sql) = 0;
    // A statement that changes data; the number of rows changed. Throws Error.
    virtual long long exec(const std::string& sql) = 0;
};

// The settings TDatabase connects with (the application sets them from port.ini).
void SetConfig(Config config);
const Config& GetConfig();

std::unique_ptr<Connection> MakeConnection(const Config& config);
std::unique_ptr<Connection> MakeSqliteConnection(const std::string& path);
// Creates a new SQLite database at `path` (fails if the file exists), owner-only (tools::CreateOwnerOnlyFile), and runs
// `schemaSql` in it; the file is removed again when that fails.
void CreateSqliteDatabase(const std::string& path, const std::string& schemaSql);
// The same in an empty file the caller made (an owner-only one: tools::CreateOwnerOnlyFile), which keeps its access
// rules; refuses a file that is not empty.
void FillNewSqliteDatabase(const std::string& path, const std::string& schemaSql);
#if defined(VERITY_WITH_MYSQL)
std::unique_ptr<Connection> MakeMysqlConnection(const Config& config);
#endif

} // namespace verity::db
