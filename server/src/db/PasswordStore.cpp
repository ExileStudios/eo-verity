#include "db/PasswordStore.h"

#include <sstream>
#include <stdexcept>

namespace verity::db {

bool HasPasswordHashColumn(Connection& c)
{
    try {
        c.query("SELECT password_hash FROM endl_accounts LIMIT 1");
        return true;
    } catch (const Error&) {
        return false;
    }
}

bool AddPasswordHashColumn(Connection& c)
{
    if (HasPasswordHashColumn(c)) {
        return false;
    }
    c.exec("ALTER TABLE endl_accounts ADD COLUMN password_hash VARCHAR(128) DEFAULT NULL");
    return true;
}

std::string MysqlLiteral(const std::optional<std::string>& value, FieldKind kind)
{
    if (!value) {
        return "NULL";
    }
    if (kind == FieldKind::Integer || kind == FieldKind::Float) {
        return *value;
    }
    std::string out = "'";
    for (const char ch : *value) {
        switch (ch) {
        case '\0':
            out += "\\0";
            break;
        case '\'':
            out += "\\'";
            break;
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\x1A':
            out += "\\Z";
            break;
        default:
            out += ch;
        }
    }
    return out + "'";
}

std::size_t BackupAccounts(Connection& c, std::ostream& out)
{
    const auto r = c.query("SELECT * FROM endl_accounts ORDER BY ident");
    out << "-- verity-dbtool backup of endl_accounts (restore: verity-dbtool restore-accounts)\n";
    out << "DELETE FROM endl_accounts;\n";
    for (const auto& row : r->rows) {
        out << "INSERT INTO `endl_accounts` (";
        for (std::size_t i = 0; i < r->names.size(); ++i) {
            out << (i > 0 ? "," : "") << '`' << r->names[i] << '`';
        }
        out << ") VALUES (";
        for (std::size_t i = 0; i < row.size(); ++i) {
            out << (i > 0 ? "," : "") << MysqlLiteral(row[i], r->kinds[i]);
        }
        out << ");\n";
    }
    out.flush();
    if (!out) {
        throw std::runtime_error("the backup could not be written");
    }
    return r->rows.size();
}

std::size_t RestoreAccounts(Connection& c, const std::string& script)
{
    std::istringstream lines(script);
    std::string line;
    std::size_t rows = 0;
    bool started = false;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.rfind("--", 0) == 0) {
            continue;
        }
        if (line.back() != ';') {
            throw std::runtime_error("not a backup made by verity-dbtool: a line does not end a statement");
        }
        line.pop_back();
        if (!started) {
            if (line != "DELETE FROM endl_accounts") {
                throw std::runtime_error("not a backup made by verity-dbtool: it does not start with the DELETE");
            }
            started = true;
        } else if (line.rfind("INSERT INTO `endl_accounts` (", 0) != 0) {
            throw std::runtime_error("not a backup made by verity-dbtool: a statement is not an endl_accounts INSERT");
        } else {
            ++rows;
        }
        c.exec(line);
    }
    if (!started) {
        throw std::runtime_error("not a backup made by verity-dbtool: it is empty");
    }
    return rows;
}

MigrationCounts MigratePasswords(Connection& c, const security::PasswordPolicy& policy)
{
    if (!HasPasswordHashColumn(c)) {
        throw std::runtime_error("endl_accounts has no password_hash column: run verity-dbtool upgrade-schema first");
    }
    const auto r = c.query("SELECT ident, DECODE(password,'eoeokeyendl') AS password, password_hash FROM endl_accounts "
                           "ORDER BY ident");
    MigrationCounts counts;
    for (const auto& row : r->rows) {
        ++counts.accounts;
        const std::string legacy = row[1].value_or("");
        if (!row[2].value_or("").empty()) {
            ++counts.alreadyHashed;
            continue;
        }
        if (legacy.empty()) {
            ++counts.noPassword;
            continue;
        }
        const std::string hash = security::Hash(security::LegacyMirror(legacy), policy);
        c.exec("UPDATE endl_accounts SET password = '', password_hash = '" + hash +
               "' WHERE ident = " + row[0].value_or("0"));
        ++counts.hashed;
    }
    return counts;
}

} // namespace verity::db
