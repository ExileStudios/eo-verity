#include "db/MysqlDialect.h"

#include <cctype>
#include <cstddef>
#include <string_view>

namespace verity::db {

namespace {

bool isIdentChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$';
}

std::string upper(std::string_view s)
{
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

// Rewrites every string literal; everything else is copied. Backtick identifiers are kept (SQLite accepts them).
std::string rewriteLiterals(const std::string& sql)
{
    std::string out;
    out.reserve(sql.size() + 8);
    std::size_t i = 0;
    while (i < sql.size()) {
        const char c = sql[i];
        if (c == '`') {
            const std::size_t end = sql.find('`', i + 1);
            const std::size_t stop = end == std::string::npos ? sql.size() : end + 1;
            out.append(sql, i, stop - i);
            i = stop;
            continue;
        }
        if (c != '\'' && c != '"') {
            out += c;
            ++i;
            continue;
        }
        const char quote = c;
        std::string value;
        ++i;
        while (i < sql.size()) {
            const char d = sql[i];
            if (d == '\\' && i + 1 < sql.size()) {
                const char e = sql[i + 1];
                switch (e) {
                case '0':
                    value += '\0';
                    break;
                case 'n':
                    value += '\n';
                    break;
                case 'r':
                    value += '\r';
                    break;
                case 't':
                    value += '\t';
                    break;
                case 'b':
                    value += '\b';
                    break;
                case 'Z':
                    value += '\x1A';
                    break;
                case '%':
                case '_':
                    value += '\\'; // kept with the backslash (LIKE patterns)
                    value += e;
                    break;
                default:
                    value += e; // \' \" \\ and any other character: the character itself
                    break;
                }
                i += 2;
                continue;
            }
            if (d == quote) {
                if (i + 1 < sql.size() && sql[i + 1] == quote) {
                    value += quote;
                    i += 2;
                    continue;
                }
                ++i;
                break;
            }
            value += d;
            ++i;
        }
        // A NUL byte (mysqldump's \0) cannot stand inside an SQLite literal: such a value is written as
        // ('a' || char(0) || 'b'), the same bytes.
        const bool hasNul = value.find('\0') != std::string::npos;
        out += hasNul ? "('" : "'";
        for (const char v : value) {
            if (v == '\'') {
                out += "''";
            } else if (v == '\0') {
                out += "' || char(0) || '";
            } else {
                out += v;
            }
        }
        out += hasNul ? "')" : "'";
    }
    return out;
}

// The position of `word` as a whole keyword outside literals, at or after `from`; npos if none. The text has
// standard literals already, so a quote starts a literal that ends at the next unpaired quote.
std::size_t findKeyword(const std::string& sql, std::string_view word, std::size_t from = 0)
{
    const std::string up = upper(sql);
    bool inLiteral = false;
    for (std::size_t i = from; i < up.size(); ++i) {
        if (up[i] == '\'') {
            inLiteral = !inLiteral;
            continue;
        }
        if (inLiteral) {
            continue;
        }
        if (up.compare(i, word.size(), word) == 0 && (i == 0 || !isIdentChar(up[i - 1])) &&
            (i + word.size() >= up.size() || !isIdentChar(up[i + word.size()]))) {
            return i;
        }
    }
    return std::string::npos;
}

std::size_t skipSpaces(const std::string& s, std::size_t i)
{
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i])) != 0) {
        ++i;
    }
    return i;
}

// GROUP BY col DESC -> GROUP BY col ... ORDER BY <keys>, col DESC.
std::string moveGroupDirection(std::string sql)
{
    const std::size_t group = findKeyword(sql, "GROUP");
    if (group == std::string::npos) {
        return sql;
    }
    std::size_t i = skipSpaces(sql, group + 5);
    if (upper(sql.substr(i, 2)) != "BY") {
        return sql;
    }
    i = skipSpaces(sql, i + 2);
    const std::size_t colStart = i;
    while (i < sql.size() && (isIdentChar(sql[i]) || sql[i] == '.' || sql[i] == '`')) {
        ++i;
    }
    const std::string column = sql.substr(colStart, i - colStart);
    const std::size_t dirStart = skipSpaces(sql, i);
    std::size_t dirEnd = dirStart;
    while (dirEnd < sql.size() && isIdentChar(sql[dirEnd])) {
        ++dirEnd;
    }
    const std::string direction = upper(sql.substr(dirStart, dirEnd - dirStart));
    if (column.empty() || (direction != "ASC" && direction != "DESC")) {
        return sql;
    }
    sql.erase(i, dirEnd - i); // drop " desc"
    const std::string key = column + " " + direction;
    const std::size_t order = findKeyword(sql, "ORDER", i);
    const std::size_t limit = findKeyword(sql, "LIMIT", i);
    if (order != std::string::npos) {
        std::size_t end = limit != std::string::npos ? limit : sql.size();
        while (end > order && std::isspace(static_cast<unsigned char>(sql[end - 1])) != 0) {
            --end;
        }
        sql.insert(end, ", " + key);
    } else if (limit != std::string::npos) {
        sql.insert(limit, "ORDER BY " + key + " ");
    } else {
        sql += " ORDER BY " + key;
    }
    return sql;
}

} // namespace

Translated TranslateMysql(const std::string& sql)
{
    Translated t;
    const std::size_t start = skipSpaces(sql, 0);
    if (upper(sql.substr(start, 4)) == "SHOW") {
        const std::size_t table = findKeyword(sql, "TABLE", start);
        const std::size_t status = findKeyword(sql, "STATUS", start);
        if (table != std::string::npos && status != std::string::npos) {
            t.showTableStatus = true;
            return t;
        }
    }
    t.sql = moveGroupDirection(rewriteLiterals(sql));
    return t;
}

} // namespace verity::db
