#include "Schema.h"

#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <cstddef>
#include <stdexcept>
#include <utility>

namespace verity::schema {

using tools::IsBlank;
using tools::IsDigit;
using tools::IsIdentifierChar;

namespace {

bool At(std::string_view text, std::size_t pos, std::string_view literal)
{
    return text.substr(pos, literal.size()) == literal;
}

// The end of the run of word characters starting at `pos` (`pos` itself when there is none).
std::size_t WordEnd(std::string_view text, std::size_t pos)
{
    while (pos < text.size() && IsIdentifierChar(static_cast<unsigned char>(text[pos]))) {
        ++pos;
    }
    return pos;
}

// A number's digits without their leading zeros ("0" for zero).
std::string WithoutLeadingZeros(std::string_view digits)
{
    const std::size_t first = digits.find_first_not_of('0');
    return first == std::string_view::npos ? std::string("0") : std::string(digits.substr(first));
}

// The names in backquotes in `text`, in order: each `name` made of word characters.
std::vector<std::string> QuotedNames(std::string_view text)
{
    std::vector<std::string> names;
    std::size_t pos = 0;
    while (pos < text.size()) {
        if (text[pos] == '`') {
            const std::size_t end = WordEnd(text, pos + 1);
            if (end > pos + 1 && end < text.size() && text[end] == '`') {
                names.emplace_back(text.substr(pos + 1, end - pos - 1));
                pos = end + 1;
                continue;
            }
        }
        ++pos;
    }
    return names;
}

// The first "default NULL" or "default '...'" of a column's attributes.
std::optional<std::string> DefaultOf(std::string_view rest)
{
    constexpr std::string_view kDefault = "default ";
    for (std::size_t pos = rest.find(kDefault); pos != std::string_view::npos; pos = rest.find(kDefault, pos + 1)) {
        const std::size_t value = pos + kDefault.size();
        if (At(rest, value, "NULL")) {
            return std::string("NULL");
        }
        if (value < rest.size() && rest[value] == '\'') {
            const std::size_t close = rest.find('\'', value + 1);
            if (close != std::string_view::npos) {
                return std::string(rest.substr(value, close - value + 1));
            }
        }
    }
    return std::nullopt;
}

// A column line: `name` type[(n)][ unsigned] attributes.
std::optional<Column> ColumnOf(std::string_view line)
{
    if (line.empty() || line[0] != '`') {
        return std::nullopt;
    }
    const std::size_t nameEnd = WordEnd(line, 1);
    if (nameEnd == 1 || !At(line, nameEnd, "` ")) {
        return std::nullopt;
    }
    const std::size_t typeStart = nameEnd + 2;
    const std::size_t typeEnd = WordEnd(line, typeStart);
    if (typeEnd == typeStart) {
        return std::nullopt;
    }
    Column c;
    c.name = std::string(line.substr(1, nameEnd - 1));
    c.type = tools::Lower(std::string(line.substr(typeStart, typeEnd - typeStart)));
    std::size_t pos = typeEnd;
    if (pos < line.size() && line[pos] == '(') {
        std::size_t digitsEnd = pos + 1;
        while (digitsEnd < line.size() && IsDigit(static_cast<unsigned char>(line[digitsEnd]))) {
            ++digitsEnd;
        }
        if (digitsEnd > pos + 1 && digitsEnd < line.size() && line[digitsEnd] == ')') {
            c.size = WithoutLeadingZeros(line.substr(pos + 1, digitsEnd - pos - 1));
            pos = digitsEnd + 1;
        }
    }
    if (At(line, pos, " unsigned")) {
        c.isUnsigned = true;
        pos += 9;
    }
    const std::string_view rest = line.substr(pos);
    c.defaultValue = DefaultOf(rest);
    c.notNull = rest.find("NOT NULL") != std::string_view::npos;
    c.autoIncrement = rest.find("auto_increment") != std::string_view::npos;
    return c;
}

// A key line: PRIMARY KEY (`a`, `b`): its columns.
std::optional<std::vector<std::string>> PrimaryKeyOf(std::string_view line)
{
    constexpr std::string_view kPrimary = "PRIMARY KEY";
    if (!At(line, 0, kPrimary)) {
        return std::nullopt;
    }
    std::size_t pos = kPrimary.size();
    const std::size_t blanks = pos;
    while (pos < line.size() && IsBlank(static_cast<unsigned char>(line[pos]))) {
        ++pos;
    }
    if (pos == blanks || pos >= line.size() || line[pos] != '(') {
        return std::nullopt;
    }
    const std::size_t close = line.rfind(')');
    if (close == std::string_view::npos || close <= pos) {
        return std::nullopt;
    }
    return QuotedNames(line.substr(pos + 1, close - pos - 1));
}

Table TableOf(std::string name, std::string_view body)
{
    Table table{std::move(name), {}, {}};
    std::size_t start = 0;
    while (true) {
        const std::size_t end = body.find('\n', start);
        std::string line = tools::StripBlanks(body.substr(start, end == std::string_view::npos ? end : end - start));
        line.erase(line.find_last_not_of(',') + 1);
        if (auto column = ColumnOf(line)) {
            table.columns.push_back(std::move(*column));
        } else if (auto key = PrimaryKeyOf(line)) {
            table.primaryKey = std::move(*key);
        }
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return table;
}

// One CREATE TABLE `schema`.`name` (...\n) ENGINE statement at `pos`: the table, and where the statement ends.
std::optional<std::pair<Table, std::size_t>> CreateTableAt(std::string_view text, std::size_t pos)
{
    constexpr std::string_view kCreate = "CREATE TABLE";
    constexpr std::string_view kEnd = "\n) ENGINE";
    if (!At(text, pos, kCreate)) {
        return std::nullopt;
    }
    pos += kCreate.size();
    const std::size_t blanks = pos;
    while (pos < text.size() && IsBlank(static_cast<unsigned char>(text[pos]))) {
        ++pos;
    }
    if (pos == blanks || pos >= text.size() || text[pos] != '`') {
        return std::nullopt;
    }
    const std::size_t schemaEnd = text.find('`', pos + 1);
    if (schemaEnd == std::string_view::npos || schemaEnd == pos + 1 || !At(text, schemaEnd, "`.`")) {
        return std::nullopt;
    }
    const std::size_t nameStart = schemaEnd + 3;
    const std::size_t nameEnd = WordEnd(text, nameStart);
    if (nameEnd == nameStart || !At(text, nameEnd, "` (")) {
        return std::nullopt;
    }
    const std::size_t bodyStart = nameEnd + 3;
    const std::size_t bodyEnd = text.find(kEnd, bodyStart);
    if (bodyEnd == std::string_view::npos) {
        return std::nullopt;
    }
    return std::pair{
        TableOf(std::string(text.substr(nameStart, nameEnd - nameStart)), text.substr(bodyStart, bodyEnd - bodyStart)),
        bodyEnd + kEnd.size()};
}

bool IsInteger(const std::string& type)
{
    return type == "int" || type == "tinyint" || type == "smallint";
}

// The range MySQL clamps an integer type to.
std::pair<std::string_view, std::string_view> RangeOf(const std::string& type, bool isUnsigned)
{
    if (type == "tinyint") {
        return isUnsigned ? std::pair{"0", "255"} : std::pair{"-128", "127"};
    }
    if (type == "smallint") {
        return isUnsigned ? std::pair{"0", "65535"} : std::pair{"-32768", "32767"};
    }
    return isUnsigned ? std::pair{"0", "4294967295"} : std::pair{"-2147483648", "2147483647"};
}

std::string SizeText(const Column& c)
{
    return c.size ? *c.size : std::string("None");
}

std::string SqliteColumn(const Column& c, bool singleAutoKey)
{
    std::string decl;
    if (IsInteger(c.type)) {
        // SQLite: the type's words before the size
        decl = std::string(c.isUnsigned ? "UNSIGNED " : "") + tools::Upper(c.type) + "(" + SizeText(c) + ")";
        if (c.autoIncrement && singleAutoKey) {
            return "  " + c.name + " INTEGER PRIMARY KEY AUTOINCREMENT";
        }
    } else if (c.type == "char") {
        decl = "CHAR(" + SizeText(c) + ") COLLATE MYSQL_CI";
    } else if (c.type == "date") {
        decl = "DATE";
    } else {
        throw std::runtime_error("unhandled MySQL type " + c.type + " for " + c.name);
    }
    std::string line = "  " + c.name + " " + decl;
    if (c.notNull) {
        line += " NOT NULL";
    }
    if (c.defaultValue && *c.defaultValue != "NULL") {
        line += " DEFAULT " + *c.defaultValue;
    }
    return line;
}

// The storage rule of a column: the function its trigger stores it through.
std::optional<std::string> Normaliser(const Column& c)
{
    if (c.type == "char") {
        return "MYSQL_CHAR(" + c.name + ", " + SizeText(c) + ")";
    }
    if (IsInteger(c.type)) {
        const auto [low, high] = RangeOf(c.type, c.isUnsigned);
        return "MYSQL_INT(" + c.name + ", " + std::string(low) + ", " + std::string(high) + ")";
    }
    if (c.type == "date") {
        return "MYSQL_DATE(" + c.name + ")";
    }
    return std::nullopt;
}

std::string Join(const std::vector<std::string>& parts, std::string_view separator)
{
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += separator;
        }
        out += parts[i];
    }
    return out;
}

std::string MysqlColumn(const Column& c)
{
    const bool sized = c.size && *c.size != "0";
    std::string line = "  `" + c.name + "` " + (sized ? c.type + "(" + *c.size + ")" : c.type);
    if (c.isUnsigned) {
        line += " unsigned";
    }
    if (c.notNull) {
        line += " NOT NULL";
    }
    if (c.defaultValue) {
        line += " default " + *c.defaultValue;
    }
    if (c.autoIncrement) {
        line += " auto_increment";
    }
    return line;
}

constexpr std::string_view kGenerated =
    "-- Generated by verity-gen-schema (tools/schema) from the author's db_install.sql; do not edit.\n";

} // namespace

std::vector<Table> Parse(std::string_view script)
{
    std::vector<Table> tables;
    std::size_t pos = 0;
    while (pos < script.size()) {
        if (auto found = CreateTableAt(script, pos)) {
            tables.push_back(std::move(found->first));
            pos = found->second;
        } else {
            ++pos;
        }
    }
    return tables;
}

std::string SqliteSchema(const std::vector<Table>& tables)
{
    std::vector<std::string> out{std::string(kGenerated.substr(0, kGenerated.size() - 1)),
                                 "-- The tables of endless_db with MySQL 4/5's storage rules (docs/server/SCHEMA.md).",
                                 ""};
    for (const Table& t : tables) {
        const Column* autoColumn = nullptr;
        std::size_t autoColumns = 0;
        for (const Column& c : t.columns) {
            if (c.autoIncrement) {
                autoColumn = autoColumns == 0 ? &c : autoColumn;
                ++autoColumns;
            }
        }
        const bool singleAutoKey = autoColumns == 1 && !t.primaryKey.empty() && t.primaryKey[0] == autoColumn->name;
        std::vector<std::string> lines;
        lines.reserve(t.columns.size() + 1);
        for (const Column& c : t.columns) {
            lines.push_back(SqliteColumn(c, singleAutoKey));
        }
        if (!singleAutoKey && !t.primaryKey.empty()) {
            lines.push_back("  PRIMARY KEY (" + Join(t.primaryKey, ", ") + ")");
        } else if (singleAutoKey && t.primaryKey.size() > 1) {
            lines.push_back("  UNIQUE (" + Join(t.primaryKey, ", ") + ")");
        }
        out.push_back("CREATE TABLE " + t.name + " (\n" + Join(lines, ",\n") + "\n);");
        std::vector<std::string> sets;
        for (const Column& c : t.columns) {
            if (c.autoIncrement && singleAutoKey) {
                continue;
            }
            if (auto rule = Normaliser(c)) {
                sets.push_back(c.name + " = " + *rule);
            }
        }
        for (const std::string_view event : {"INSERT", "UPDATE"}) {
            const std::string lower = event == "INSERT" ? "insert" : "update";
            out.push_back("CREATE TRIGGER " + t.name + "_mysql_" + lower + " AFTER " + std::string(event) + " ON " +
                          t.name + " BEGIN\n  UPDATE " + t.name + " SET " + Join(sets, ", ") +
                          " WHERE rowid = NEW.rowid;\nEND;");
        }
        out.emplace_back();
    }
    return Join(out, "\n");
}

std::string MysqlSchema(const std::vector<Table>& tables)
{
    std::vector<std::string> out{
        std::string(kGenerated.substr(0, kGenerated.size() - 1)),
        "-- The tables of endless_db for MariaDB/MySQL, as the original created them (docs/server/SCHEMA.md).", ""};
    for (const Table& t : tables) {
        std::vector<std::string> lines;
        lines.reserve(t.columns.size() + 1);
        for (const Column& c : t.columns) {
            lines.push_back(MysqlColumn(c));
        }
        if (!t.primaryKey.empty()) {
            std::vector<std::string> quoted;
            quoted.reserve(t.primaryKey.size());
            for (const std::string& p : t.primaryKey) {
                quoted.push_back("`" + p + "`");
            }
            lines.push_back("  PRIMARY KEY (" + Join(quoted, ", ") + ")");
        }
        out.push_back("CREATE TABLE IF NOT EXISTS `" + t.name + "` (\n" + Join(lines, ",\n") +
                      "\n) ENGINE=MyISAM DEFAULT CHARSET=latin1;");
        out.emplace_back();
    }
    return Join(out, "\n");
}

} // namespace verity::schema
