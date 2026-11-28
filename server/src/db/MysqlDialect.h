// The MySQL 4/5 SQL text of the original, made ready for SQLite (SEMANTICS.md S-SQL). Only what the original's
// statements use is translated:
// - string literals: MySQL's backslash escapes (\' \" \\ \0 \n \r \t \b \Z) and "double-quoted" strings become
//   standard SQL literals with the same bytes ('' doubling);
// - GROUP BY col ASC|DESC (MySQL sorts the groups): the direction moves to the end of ORDER BY as a last key, or
//   becomes ORDER BY when there is none;
// - SHOW TABLE STATUS [FROM db] is recognised (the connection answers it from the catalogue).
// Functions (ENCODE, DECODE, NOW, LENGTH in bytes) and the comparison collation are registered on the connection.
#pragma once

#include <string>

namespace verity::db {

struct Translated {
    std::string sql;
    bool showTableStatus = false;
};

Translated TranslateMysql(const std::string& sql);

} // namespace verity::db
