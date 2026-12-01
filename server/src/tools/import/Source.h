// What an import reads (docs/server/EOSERV_IMPORT.md 1.1, 2.1, 3.1): the source database's tables, as text values,
// from a SQLite file opened read-only, from a mysqldump that is parsed and never run, or from a folder of CSV files
// (etheos on SQL Server); and the settings of the source server's folder that the import needs (the password salt).
#pragma once

#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace verity::import {

using Value = std::optional<std::string>; // nullopt is NULL
using Row = std::vector<Value>;

struct Table {
    std::vector<std::string> columns;
    std::vector<Row> rows;

    bool has(const std::string& column) const;
    // The index of `column`; throws std::out_of_range when the table has none.
    std::size_t index(const std::string& column) const;
};

struct Source {
    std::string engine; // "sqlite", "dump" or "csv"
    std::string path;
    std::map<std::string, Table> tables; // by lower-case name
    // How the text bytes are encoded: "cp1252" (the client's code page, taken as it is) or "utf-8" (a dump made over
    // a utf8 or utf8mb4 connection: decoded, then encoded to Windows-1252).
    std::string textEncoding = "cp1252";
    // A dump's connection character set from mysqldump's SET NAMES header, in lower case; "" when it has none (the
    // import refuses such a dump, EOSERV_IMPORT.md 8.2).
    std::string dumpCharset;

    const Table* table(const std::string& name) const;
};

class SourceError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// "sqlite:PATH", "dump:PATH" or "csv:DIR". Throws SourceError when the file cannot be read as that kind.
Source ReadSource(const std::string& from);
Source ReadSqliteSource(const std::string& path);
Source ReadDumpSource(const std::string& path);

// A folder of CSV files, one per table, as SQL Server's tools export an etheos database (EOSERV_IMPORT.md 1.1): each
// TABLE.csv (any case) starts with a header row naming its columns, and its fields follow RFC 4180 (a field in double
// quotes may hold commas, line breaks and doubled quotes). An empty field without quotes is NULL; "" is the empty
// string. An empty file is an empty table whose columns are not known (Export-Csv writes nothing for a table with
// no rows). A file that starts with the UTF-8 byte order mark is UTF-8; one without it is Windows-1252, the code page
// of SQL Server's default collation, which etheos's VARCHAR columns are kept in. A file without the mark whose other
// bytes read as UTF-8 is refused (its text cannot be told apart), as are files that do not agree, a row whose field
// count is not the header's, and a quote out of place. Other files in the folder are not read.
Source ReadCsvSource(const std::string& folder);

// The records of CSV text (RFC 4180, CRLF or LF line ends), each a row of fields; `where` names the text in errors.
std::vector<Row> CsvRecords(const std::string& text, const std::string& where);

// SQL text split into statements at ';' outside literals and comments (MySQL rules: backslash escapes in quotes, --
// and # line comments, /* */ comments, /*! */ version comments dropped too).
std::vector<std::string> SplitStatements(const std::string& text);
bool StartsWithWord(const std::string& statement, const char* word);
// The table an INSERT writes, its column list (empty when it has none), and its VALUES tuples.
std::string InsertTable(const std::string& statement);
std::vector<std::string> InsertColumns(const std::string& statement);
// An empty unquoted value ("(1,,2)") is an error for a source dump; verity-dbtool import and verify, reading the
// dumps verity-dbtool export writes, take it as "" (EmptyValues::Kept), as their own parser did.
enum class EmptyValues { Refused, Kept };
std::vector<Row> InsertRows(const std::string& statement, EmptyValues empty = EmptyValues::Refused);
// The columns of a CREATE TABLE, in order.
std::vector<std::string> CreateColumns(const std::string& statement);

} // namespace verity::import
