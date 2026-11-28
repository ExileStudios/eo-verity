// A-SQLTEXT: client text the units paste between quotes in their SQL.
#include "verity_sql.h"

#include <vcl.h>

#include <string>

namespace verity::port {

AnsiString SqlText(const AnsiString& text)
{
    // MySQL's own escapes (mysql_real_escape_string's for these three), which both backends read back as the
    // bytes given: MariaDB runs with sql_mode '' (db/Mysql.cpp), so a backslash escapes; the SQLite dialect
    // decodes the same escapes (db/MysqlDialect.cpp rewriteLiterals). Every other byte is kept as it is.
    std::string out;
    out.reserve(static_cast<std::size_t>(text.Length()));
    for (int i = 1; i <= text.Length(); i++) {
        const char c = text[i];
        if (c == '\\') {
            out += "\\\\";
        } else if (c == '\'') {
            out += "\\'";
        } else if (c == '\0') {
            out += "\\0";
        } else {
            out += c;
        }
    }
    return AnsiString(out.data(), static_cast<unsigned int>(out.size()));
}

} // namespace verity::port
