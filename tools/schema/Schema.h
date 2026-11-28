// The schemas of the port's database, from the author's MySQL install script (db_install.sql): the script is parsed,
// never run (docs/server/SCHEMA.md).
//
// Each MySQL table becomes an SQLite table that stores and compares its values as MySQL 4/5 did (MyISAM, latin1,
// non-strict mode, as the original's):
// - CHAR(n): COLLATE MYSQL_CI (case-insensitive latin1, trailing spaces ignored); on write cut to n bytes and trailing
//   spaces stripped (MySQL pads CHAR and strips the padding on read);
// - INT/TINYINT/SMALLINT [UNSIGNED]: on write converted as MySQL converts (the leading number of a text) and clamped to
//   the type's range;
// - DATE: on write normalised to 'YYYY-MM-DD' from any delimiter, or '0000-00-00';
// - auto_increment: INTEGER PRIMARY KEY AUTOINCREMENT (an id is never used twice, as MyISAM's counter).
// The write rules run in one AFTER INSERT and one AFTER UPDATE trigger per table, through the functions the server's
// SQLite connection registers (MYSQL_CHAR, MYSQL_INT, MYSQL_DATE).
//
// The MariaDB/MySQL schema ([database] backend = mysql) is the same tables rebuilt from the parsed columns (MyISAM,
// latin1, CREATE TABLE IF NOT EXISTS), so the script is never run there either.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace verity::schema {

struct Column {
    std::string name;
    std::string type;                // lower case: int, tinyint, smallint, char, date, ...
    std::optional<std::string> size; // the number in "(n)", without leading zeros
    bool isUnsigned = false;
    bool notNull = false;
    bool autoIncrement = false;
    std::optional<std::string> defaultValue; // NULL, or a quoted literal as written
};

struct Table {
    std::string name;
    std::vector<Column> columns;
    std::vector<std::string> primaryKey; // the last PRIMARY KEY line's columns
};

// The tables of an install script: text with LF line ends (its bytes as they are; names are ASCII identifiers).
std::vector<Table> Parse(std::string_view script);

// The SQLite schema (server/sql/schema.sqlite.sql); throws std::runtime_error for a column type it has no rule for.
std::string SqliteSchema(const std::vector<Table>& tables);

// The MariaDB/MySQL schema (server/sql/schema.mysql.sql).
std::string MysqlSchema(const std::vector<Table>& tables);

} // namespace verity::schema
