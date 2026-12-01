#include "tools/Setup.h"

#include "db/ImportTables.h"
#include "db/PasswordStore.h"
#include "resume/Resume.h"
#include "tools/import/Command.h"
#include "tools/import/Report.h"
#include "tools/import/Source.h"
#include "verity/tools/OwnerOnlyFile.h"

#include "verity/tools/Text.h"
#include <sodium.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <ostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace verity::tools {

namespace fs = std::filesystem; // the exit codes are this namespace's own (verity/tools/ReportEnvelope.h)

const char* const kNoDecodeMessage =
    "this server has no DECODE(): it is MySQL 8 or later. docs/server/CONFIG.md, \"Which backend\": \"Use MariaDB, or "
    "MySQL 5.x. MySQL 8 removed ENCODE()/DECODE(), which the account code uses.\"";

namespace {

const char* const kSqliteUsage = "usage: verity-dbtool setup --sqlite PATH [--check]\n";
const char* const kMysqlUsage =
    "usage: verity-dbtool setup --mysql --user NAME [--host HOST] [--port PORT] [--database NAME]\n"
    "                           [--user-host HOST] [--admin-user NAME] [--new-password-file FILE]\n"
    "                           [--check] [--write-config FILE]\n"
    "       the admin's password: VERITY_SETUP_ADMIN_PASSWORD or VERITY_SETUP_ADMIN_PASSWORD_FILE\n"
    "       the user's password: VERITY_DB_PASSWORD or VERITY_DB_PASSWORD_FILE, else a new one in\n"
    "       --new-password-file\n";

// The four rights the server's own statements need, and nothing else (9.1).
const char* const kGrants = "SELECT, INSERT, UPDATE, DELETE";

std::string literal(const std::string& s)
{
    return db::MysqlLiteral(s, db::FieldKind::Text);
}

// The host part of an account: a name, an address or a pattern ('%', '10.0.%'), never a quote.
bool isUserHost(const std::string& host)
{
    if (host.empty() || host.size() > 60) {
        return false;
    }
    for (const char c : host) {
        if (std::isalnum(static_cast<unsigned char>(c)) == 0 && c != '.' && c != '%' && c != '_' && c != '-' &&
            c != ':') {
            return false;
        }
    }
    return true;
}

// The tables a database for verity-server and the import holds: the original's seven (from schema.mysql.sql), the
// resume tokens and the two import tables.
std::vector<std::string> requiredTables(const std::string& schema)
{
    std::vector<std::string> names;
    for (const auto& statement : import::SplitStatements(schema)) {
        if (!import::StartsWithWord(statement, "CREATE")) {
            continue;
        }
        const std::size_t open = statement.find('`');
        const std::size_t close = open == std::string::npos ? open : statement.find('`', open + 1);
        if (close != std::string::npos) {
            names.push_back(statement.substr(open + 1, close - open - 1));
        }
    }
    names.emplace_back(resume::kTokensTable);
    names.emplace_back(db::kImportPasswordsTable);
    names.emplace_back(db::kImportRunsTable);
    return names;
}

std::set<std::string> tablesIn(db::Connection& c, const std::string& database)
{
    std::set<std::string> names;
    const auto r =
        c.query("SELECT TABLE_NAME FROM information_schema.TABLES WHERE TABLE_SCHEMA = " + literal(database));
    for (const auto& row : r->rows) {
        names.insert(tools::Lower(row[0].value_or("")));
    }
    return names;
}

bool hasColumn(db::Connection& c, const std::string& database, const char* table, const char* column)
{
    const auto r = c.query("SELECT COUNT(*) FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = " + literal(database) +
                           " AND TABLE_NAME = " + literal(table) + " AND COLUMN_NAME = " + literal(column));
    return !r->rows.empty() && r->rows[0][0].value_or("0") != "0";
}

bool userExists(db::Connection& c, const std::string& user, const std::string& host)
{
    const auto r =
        c.query("SELECT COUNT(*) FROM mysql.user WHERE User = " + literal(user) + " AND Host = " + literal(host));
    return !r->rows.empty() && r->rows[0][0].value_or("0") != "0";
}

// What SHOW GRANTS lists for the user, as one text per line.
std::vector<std::string> grantsOf(db::Connection& c, const std::string& account)
{
    std::vector<std::string> lines;
    const auto r = c.query("SHOW GRANTS FOR " + account);
    for (const auto& row : r->rows) {
        if (!row.empty()) {
            lines.push_back(row[0].value_or(""));
        }
    }
    return lines;
}

// The rights a grant line gives, upper case and in the order written ("GRANT SELECT, INSERT ON `db`.* TO ...").
std::vector<std::string> rightsOf(const std::string& line)
{
    std::vector<std::string> rights;
    const std::string upper = tools::Upper(line);
    const std::size_t from = upper.rfind("GRANT ", 0) == 0 ? 6 : std::string::npos;
    const std::size_t on = upper.find(" ON ");
    if (from == std::string::npos || on == std::string::npos) {
        return rights;
    }
    std::istringstream parts(upper.substr(from, on - from));
    std::string right;
    while (std::getline(parts, right, ',')) {
        rights.push_back(tools::Trim(right));
    }
    return rights;
}

// Whether the grants give the four rights on `database`, and which lines give more than that (any right on another
// database, or another right on this one); USAGE (the right to connect) is not more.
struct GrantCheck {
    bool hasDml = false;
    std::vector<std::string> beyond;
};

GrantCheck checkGrants(const std::vector<std::string>& lines, const std::string& database)
{
    GrantCheck check;
    const std::string target = "`" + tools::Lower(database) + "`.*";
    for (const auto& line : lines) {
        const std::vector<std::string> rights = rightsOf(line);
        if (rights.size() == 1 && rights[0] == "USAGE") {
            continue;
        }
        const bool here = tools::Lower(line).find(" on " + target + " ") != std::string::npos;
        std::set<std::string> dml;
        bool other = !here;
        for (const auto& right : rights) {
            if (right == "SELECT" || right == "INSERT" || right == "UPDATE" || right == "DELETE") {
                dml.insert(right);
            } else {
                other = true;
            }
        }
        check.hasDml = check.hasDml || (here && dml.size() == 4);
        if (other) {
            // the account's password hash is in the IDENTIFIED BY part of an old server's line: never printed
            const std::size_t identified = line.find(" IDENTIFIED");
            check.beyond.push_back(identified == std::string::npos ? line : line.substr(0, identified));
        }
    }
    return check;
}

std::string newPassword()
{
    if (sodium_init() < 0) {
        throw std::runtime_error("libsodium did not start");
    }
    std::array<unsigned char, 24> bytes{};
    randombytes_buf(bytes.data(), bytes.size());
    static const char* const hex = "0123456789abcdef";
    std::string out;
    for (const unsigned char b : bytes) {
        out += hex[b >> 4U];
        out += hex[b & 0x0FU];
    }
    return out;
}

// Writes `secret` into a new file that only the current user may read (mode 0600; on Windows an owner-only DACL);
// refuses a file that is there.
void writeNewSecret(const std::string& path, const std::string& secret)
{
    if (fs::exists(path)) {
        throw std::runtime_error(path + " exists already: give a new --new-password-file");
    }
    fs::create_directories(fs::absolute(path).parent_path());
    WriteOwnerOnlyFile(path, secret + "\n", true);
}

int setupSqlite(const std::string& path, bool checkOnly, const import::Context& context)
{
    try {
        if (!fs::exists(path)) {
            if (checkOnly) {
                *context.out << path << ": not there (setup would make it)\n";
                return kExitTargetNotReady;
            }
            const fs::path folder = fs::absolute(path).parent_path();
            fs::create_directories(folder);
            db::CreateSqliteDatabase(path, context.sqliteSchema);
            auto c = db::MakeSqliteConnection(path);
            c->open();
            db::AddPasswordHashColumn(*c);
            db::CreateImportTables(*c);
            *context.out << "created " << path << "\n";
            return kExitDone;
        }
        auto c = db::MakeSqliteConnection(path);
        c->open();
        const bool hash = db::HasPasswordHashColumn(*c);
        const bool imports = db::HasImportPasswordsTable(*c) && db::HasImportRunsTable(*c);
        *context.out << path << ": there already; password_hash column " << (hash ? "yes" : "missing")
                     << ", import tables " << (imports ? "yes" : "missing (import-eoserv makes them)")
                     << "; nothing changed\n";
        return hash ? kExitDone : kExitTargetNotReady;
    } catch (const std::exception& e) {
        *context.err << "verity-dbtool setup: " << e.what() << "\n";
        return kExitRuntime;
    }
}

struct MysqlOptions {
    db::Config server; // host, port, database
    std::string user;
    std::string userHost = "%";
    std::string adminUser = "root";
    std::string newPasswordFile;
    std::string writeConfig;
    bool checkOnly = false;
};

int writeConfig(const MysqlOptions& o, const import::Context& context)
{
    const std::vector<std::pair<std::string, std::string>> keys = {
        {"database.backend", "mysql"},
        {"database.mysql_host", o.server.host},
        {"database.mysql_port", std::to_string(o.server.port)},
        {"database.mysql_database", o.server.database},
        {"database.mysql_user", o.user},
        {"security.password_hash", "argon2id"}};
    std::string text;
    if (fs::exists(o.writeConfig)) {
        text = tools::ReadFile(o.writeConfig);
    }
    std::vector<std::string> conflicts;
    const std::string updated = AddMissingSettings(text, keys, conflicts);
    for (const auto& conflict : conflicts) {
        *context.err << "warning: " << o.writeConfig << ": " << conflict << "\n";
    }
    if (updated == text) {
        *context.out << o.writeConfig << ": every key is there; nothing changed\n";
        return kExitDone;
    }
    if (!fs::exists(o.writeConfig)) {
        fs::create_directories(fs::absolute(o.writeConfig).parent_path());
    }
    // NOLINTNEXTLINE(bugprone-signed-bitwise): MSVC's std::ios::openmode is a plain int; the flags are positive
    std::ofstream out(o.writeConfig, std::ios::binary | std::ios::trunc);
    out << updated;
    if (!out) {
        throw std::runtime_error("cannot write " + o.writeConfig);
    }
    *context.out << o.writeConfig << ": the missing [database] and [security] keys added (never the password)\n";
    return kExitDone;
}

int setupMysql(const MysqlOptions& o, const import::Context& context)
{
    auto fail = [&](int code, const std::string& why) {
        *context.err << "verity-dbtool setup: " << why << "\n";
        return code;
    };
    std::optional<std::string> adminPassword;
    std::optional<std::string> userPassword;
    try {
        adminPassword = import::Secret(context, "VERITY_SETUP_ADMIN_PASSWORD");
        userPassword = import::Secret(context, "VERITY_DB_PASSWORD");
    } catch (const std::exception& e) {
        return fail(kExitUsage, e.what());
    }
    if (!adminPassword) {
        return fail(kExitUsage, std::string("the admin's password is needed in VERITY_SETUP_ADMIN_PASSWORD or "
                                            "VERITY_SETUP_ADMIN_PASSWORD_FILE (never an argument)\n") +
                                    kMysqlUsage);
    }
    const std::string account = literal(o.user) + "@" + literal(o.userHost);
    const std::string database = "`" + o.server.database + "`";
    try {
        db::Config admin = o.server;
        admin.user = o.adminUser;
        admin.password = *adminPassword;
        admin.database.clear();
        auto server = context.connection(admin);
        server->open();
        if (!HasDecode(*server)) {
            return fail(kExitTargetNotReady, kNoDecodeMessage);
        }
        const std::vector<std::string> required = requiredTables(context.mysqlSchema);
        const auto there = tablesIn(*server, o.server.database);
        const bool databaseThere = [&] {
            const auto r = server->query("SELECT DEFAULT_CHARACTER_SET_NAME FROM information_schema.SCHEMATA WHERE "
                                         "SCHEMA_NAME = " +
                                         literal(o.server.database));
            if (!r->rows.empty() && tools::Lower(r->rows[0][0].value_or("")) != "latin1") {
                *context.err << "warning: the database " << o.server.database << " is there with the character set "
                             << r->rows[0][0].value_or("") << ", not latin1: the original's tables name latin1 "
                             << "themselves, the import tables take the database's\n";
            }
            return !r->rows.empty();
        }();
        std::vector<std::string> missing;
        for (const auto& table : required) {
            if (there.count(tools::Lower(table)) == 0) {
                missing.push_back(table);
            }
        }
        const bool hashColumn = databaseThere && there.count("endl_accounts") != 0 &&
                                hasColumn(*server, o.server.database, "endl_accounts", "password_hash");
        const bool userThere = userExists(*server, o.user, o.userHost);
        const GrantCheck grants = userThere ? checkGrants(grantsOf(*server, account), o.server.database) : GrantCheck{};

        if (o.checkOnly) {
            *context.out << "server   " << o.server.host << ":" << o.server.port << ": DECODE() works\n"
                         << "database " << o.server.database << ": " << (databaseThere ? "there" : "missing") << "\n"
                         << "tables   "
                         << (missing.empty() ? std::string("all ") + std::to_string(required.size())
                                             : std::to_string(missing.size()) + " missing")
                         << "; password_hash column " << (hashColumn ? "yes" : "missing") << "\n"
                         << "user     " << o.user << "@" << o.userHost << ": "
                         << (!userThere      ? "missing"
                             : grants.hasDml ? std::string(kGrants) + " on " + o.server.database
                                             : std::string("there, without ") + kGrants + " on " + o.server.database)
                         << "\n";
            for (const auto& line : grants.beyond) {
                *context.err << "warning: the user holds more than the server needs: " << line << "\n";
            }
            const bool ready = databaseThere && missing.empty() && hashColumn && userThere && grants.hasDml;
            *context.out << (ready ? "ready; nothing changed\n" : "not ready (setup would make what is missing)\n");
            return ready ? kExitDone : kExitTargetNotReady;
        }
        if (!userThere && !userPassword && o.newPasswordFile.empty()) {
            return fail(kExitUsage, "the user " + o.user +
                                        " is new: give its password in VERITY_DB_PASSWORD or "
                                        "VERITY_DB_PASSWORD_FILE, or --new-password-file FILE for a generated one\n" +
                                        kMysqlUsage);
        }
        if (!userThere && !userPassword && fs::exists(o.newPasswordFile)) {
            return fail(kExitUsage, o.newPasswordFile + " exists already: give a new --new-password-file (setup "
                                                        "never overwrites a secret)");
        }

        server->exec("CREATE DATABASE IF NOT EXISTS " + database + " CHARACTER SET latin1 COLLATE latin1_swedish_ci");
        {
            db::Config inside = admin;
            inside.database = o.server.database;
            auto c = context.connection(inside);
            c->open();
            // only what is missing, so a database the server already uses is never touched
            const auto before = tablesIn(*c, o.server.database);
            for (const auto& statement : import::SplitStatements(context.mysqlSchema)) {
                if (import::StartsWithWord(statement, "CREATE")) {
                    c->exec(tools::Trim(statement));
                }
            }
            db::AddPasswordHashColumn(*c);
            if (before.count(resume::kTokensTable) == 0) {
                c->exec(resume::kTokensSchema);
            }
            db::CreateImportTables(*c);
        }
        std::string created;
        if (!userThere) {
            std::string password = userPassword.value_or("");
            if (!userPassword) {
                password = newPassword();
            }
            // The user first, then its password's file: a user the server refuses leaves no secret behind, and a
            // file that cannot be written leaves no user whose password nobody has.
            server->exec("CREATE USER " + account + " IDENTIFIED BY " + literal(password));
            if (!userPassword) {
                try {
                    writeNewSecret(o.newPasswordFile, password);
                } catch (const std::exception&) {
                    server->exec("DROP USER IF EXISTS " + account);
                    throw;
                }
                created = " (its password is in " + o.newPasswordFile + ")";
            }
        } else if (userPassword) {
            // the password the server will be given is tried, so a mismatch is found here, not at the server's start
            db::Config asUser = o.server;
            asUser.user = o.user;
            asUser.password = *userPassword;
            bool logsIn = true;
            try {
                context.connection(asUser)->open();
            } catch (const db::Error&) {
                logsIn = false;
            }
            if (!logsIn) {
                *context.err << "warning: the user " << o.user << "@" << o.userHost
                             << " is there already and keeps its password, and the one in VERITY_DB_PASSWORD does not "
                                "log in as it: the server would be refused\n";
            }
        }
        server->exec(std::string("GRANT ") + kGrants + " ON " + database + ".* TO " + account);
        const GrantCheck after = checkGrants(grantsOf(*server, account), o.server.database);
        for (const auto& line : after.beyond) {
            *context.err << "warning: the user holds more than the server needs: " << line << "\n";
        }
        *context.out << "database " << o.server.database << " (latin1): " << (databaseThere ? "there" : "created")
                     << "; tables: "
                     << (missing.empty() ? std::string("all there") : std::to_string(missing.size()) + " created")
                     << "\nuser " << o.user << "@" << o.userHost << ": " << (userThere ? "there" : "created") << created
                     << "; " << kGrants << " on " << o.server.database << ".*\n";
        if (!o.writeConfig.empty()) {
            return writeConfig(o, context);
        }
        return kExitDone;
    } catch (const std::exception& e) {
        return fail(kExitRuntime, e.what());
    }
}

} // namespace

bool HasDecode(db::Connection& c)
{
    try {
        const auto r = c.query("SELECT DECODE(ENCODE('a','k'),'k')");
        return !r->rows.empty() && !r->rows[0].empty() && r->rows[0][0].value_or("") == "a";
    } catch (const db::Error&) {
        return false;
    }
}

bool IsPlainIdentifier(const std::string& name)
{
    if (name.empty() || name.size() > 32) {
        return false;
    }
    for (const char c : name) {
        if (std::isalnum(static_cast<unsigned char>(c)) == 0 && c != '_') {
            return false;
        }
    }
    return true;
}

std::string AddMissingSettings(const std::string& text, const std::vector<std::pair<std::string, std::string>>& keys,
                               std::vector<std::string>& conflicts)
{
    std::vector<std::string> lines;
    {
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            lines.push_back(line);
        }
    }
    // each section's last line that belongs to it (its header or a key), and the keys it has
    std::map<std::string, std::size_t> sectionEnd;
    std::map<std::string, std::string> values; // "section.key" -> value
    std::string section;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string t = tools::Trim(lines[i]);
        if (t.empty() || t[0] == ';' || t[0] == '#') {
            continue;
        }
        if (t.front() == '[' && t.back() == ']') {
            section = tools::Lower(tools::Trim(t.substr(1, t.size() - 2)));
            sectionEnd[section] = i;
            continue;
        }
        const std::size_t eq = t.find('=');
        if (eq != std::string::npos && !section.empty()) {
            values[section + "." + tools::Lower(tools::Trim(t.substr(0, eq)))] = tools::Trim(t.substr(eq + 1));
            sectionEnd[section] = i;
        }
    }
    std::map<std::string, std::vector<std::string>> added; // section -> "key = value" lines
    std::vector<std::string> order;
    for (const auto& [name, value] : keys) {
        const auto it = values.find(name);
        if (it != values.end()) {
            if (it->second != value) {
                std::string conflict = name;
                conflict.append(" is ").append(it->second).append(" (setup would write ").append(value);
                conflict.append("): left as it is");
                conflicts.push_back(std::move(conflict));
            }
            continue;
        }
        const std::size_t dot = name.find('.');
        const std::string s = name.substr(0, dot);
        if (added.count(s) == 0) {
            order.push_back(s);
        }
        added[s].push_back(name.substr(dot + 1) + " = " + value);
    }
    if (added.empty()) {
        return text;
    }
    // into the sections that are there, from the last line upwards so the earlier positions hold
    std::vector<std::pair<std::size_t, std::string>> inserts;
    for (const auto& s : order) {
        if (sectionEnd.count(s) != 0) {
            inserts.emplace_back(sectionEnd[s], s);
        }
    }
    std::sort(inserts.begin(), inserts.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [at, s] : inserts) {
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(at + 1), added[s].begin(), added[s].end());
    }
    for (const auto& s : order) {
        if (sectionEnd.count(s) == 0) {
            if (!lines.empty() && !tools::Trim(lines.back()).empty()) {
                lines.emplace_back("");
            }
            lines.push_back("[" + s + "]");
            lines.insert(lines.end(), added[s].begin(), added[s].end());
        }
    }
    std::string out;
    for (const auto& line : lines) {
        out += line + "\n";
    }
    return out;
}

int Setup(const std::vector<std::string>& args, const import::Context& context)
{
    if (import::AsksForHelp(args)) {
        *context.out << kSqliteUsage << kMysqlUsage;
        return kExitDone;
    }
    std::string sqlitePath;
    bool mysql = false;
    MysqlOptions o;
    o.server.backend = "mysql";
    o.server.database = "endless_db";
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        const bool hasValue = i + 1 < args.size();
        if (a == "--check") {
            o.checkOnly = true;
        } else if (a == "--mysql") {
            mysql = true;
        } else if (a == "--sqlite" && hasValue) {
            sqlitePath = args[++i];
        } else if (a == "--host" && hasValue) {
            o.server.host = args[++i];
        } else if (a == "--port" && hasValue) {
            try {
                std::size_t used = 0;
                o.server.port = std::stoi(args[i + 1], &used);
                if (used != args[i + 1].size() || o.server.port < 1 || o.server.port > 65535) {
                    throw std::invalid_argument("port");
                }
            } catch (const std::exception&) {
                *context.err << "verity-dbtool setup: --port takes 1 to 65535\n" << kMysqlUsage;
                return kExitUsage;
            }
            ++i;
        } else if (a == "--database" && hasValue) {
            o.server.database = args[++i];
        } else if (a == "--user" && hasValue) {
            o.user = args[++i];
        } else if (a == "--user-host" && hasValue) {
            o.userHost = args[++i];
        } else if (a == "--admin-user" && hasValue) {
            o.adminUser = args[++i];
        } else if (a == "--new-password-file" && hasValue) {
            o.newPasswordFile = args[++i];
        } else if (a == "--write-config" && hasValue) {
            o.writeConfig = args[++i];
        } else {
            *context.err << "verity-dbtool setup: unknown argument " << a << "\n" << kSqliteUsage << kMysqlUsage;
            return kExitUsage;
        }
    }
    if (mysql == !sqlitePath.empty()) {
        *context.err << "verity-dbtool setup: give --sqlite PATH or --mysql (one of them)\n"
                     << kSqliteUsage << kMysqlUsage;
        return kExitUsage;
    }
    if (!mysql) {
        return setupSqlite(sqlitePath, o.checkOnly, context);
    }
    // every name that goes into SQL as an identifier, checked before any SQL is built (9.1)
    for (const auto& [what, name] : {std::pair<const char*, std::string>{"--database", o.server.database},
                                     {"--user", o.user},
                                     {"--admin-user", o.adminUser}}) {
        if (!IsPlainIdentifier(name)) {
            *context.err << "verity-dbtool setup: " << what << " must be 1 to 32 of A-Z, a-z, 0-9 and _"
                         << (name.empty() ? " (it is needed)" : "") << "\n"
                         << kMysqlUsage;
            return kExitUsage;
        }
    }
    if (!isUserHost(o.userHost)) {
        *context.err << "verity-dbtool setup: --user-host must be a host name, an address or a pattern with %\n"
                     << kMysqlUsage;
        return kExitUsage;
    }
    return setupMysql(o, context);
}

} // namespace verity::tools
