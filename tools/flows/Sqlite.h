// The flows' SQLite: the server's databases they read back, the fixtures they build and the rows they change. A text
// value is its bytes, as they are stored; the MYSQL_CI collation the server's schema names (case-insensitive ASCII,
// trailing spaces ignored, as the server registers it) is there on every connection.
#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

struct sqlite3;

namespace verity::flows {

// One stored value: SQLite's NULL, an integer, a real, or text and blobs as their bytes.
struct Cell {
    enum class Type { Null, Integer, Real, Text, Blob } type = Type::Null;
    long long integer = 0;
    double real = 0;
    std::string bytes;

    bool operator==(const Cell&) const = default;
};
// A row by column name, and in the columns' order.
struct Row {
    std::vector<std::string> names;
    std::vector<Cell> cells;

    // The cell of `name`, or nullptr.
    const Cell* find(const std::string& name) const;
    bool operator==(const Row&) const = default;
};

// A value to bind: NULL, an integer or text (its bytes).
using Value = std::variant<std::monostate, long long, std::string>;

class Database {
public:
    enum class Mode { ReadOnly, ReadWrite, Create };
    // Throws FlowError (Flow.h) when it cannot be opened.
    Database(const std::filesystem::path& file, Mode mode);
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    // Every statement of `script` (sqlite3_exec); throws FlowError with SQLite's message.
    void Script(const std::string& script);
    // One statement with `params` bound in order; its rows.
    std::vector<Row> Rows(const std::string& sql, const std::vector<Value>& params = {});
    // The column names of `table`, in order (PRAGMA table_info).
    std::vector<std::string> Columns(const std::string& table);
    // MYSQL_INT(x, lo, hi), MYSQL_CHAR(x, n) and MYSQL_DATE(x), which the schema's triggers call (the server registers
    // its checks), each giving back x: for rows whose values are known to be in range (an oracle client's changes).
    void PassMysqlFunctionsThrough();

private:
    sqlite3* db_ = nullptr;
    std::string name_;
};

// The rows `sql` selects from the SQLite file `db`, opened read-only, with `params` bound as text in order.
std::vector<Row> Query(const std::filesystem::path& db, const std::string& sql,
                       const std::vector<std::string>& params = {});

} // namespace verity::flows
