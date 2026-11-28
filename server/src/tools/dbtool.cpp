// verity-dbtool: the SQLite database of the port, and the way in from (and back to) the original MySQL database.
//
//   verity-dbtool init   <db.sqlite>                 a new, empty endless_db (server/sql/schema.sqlite.sql, and the
//                                                    password_hash column)
//   verity-dbtool import <dump.sql> <db.sqlite>      the rows of a mysqldump of endless_db (into a new database;
//                                                    password_hash when the dump has it)
//   verity-dbtool export <db.sqlite> <out.sql>       the rows as MySQL INSERT statements, mysqldump escaping
//                                                    (not the resume tokens: session state)
//   verity-dbtool verify <dump.sql> <db.sqlite>      row for row: every table of the dump equals the database
//
// [security] password_hash = argon2id (docs/server/CONFIG.md, SCHEMA.md); <target> is <db.sqlite>, or
// --config FILE for the database of a settings file (run from the server folder; FILE's [security] parameters are
// used, and VERITY_* overrides apply):
//   verity-dbtool upgrade-schema <target>                       adds endl_accounts.password_hash (once)
//   verity-dbtool migrate-passwords <target> --backup <file>    backs endl_accounts up to <file> (which must not
//                                                              exist), then hashes every legacy password
//   verity-dbtool restore-accounts <target> <file>              endl_accounts from such a backup again
// Only counts are printed, never a password or a hash.
//
// The dump is parsed, not run: only INSERT statements are taken (CREATE/DROP/LOCK and comments are skipped), and
// they go through the same MySQL dialect translation the server uses, into tables that apply MySQL's storage rules.
#include "app/Seh.h"
#include "app/Settings.h"
#include "db/Database.h"
#include "db/MysqlDialect.h"
#include "db/PasswordStore.h"
#include "resume/Resume.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

extern const char* const kVeritySqliteSchema; // generated from server/sql/schema.sqlite.sql

namespace {

using Row = std::vector<std::optional<std::string>>;

std::string readFile(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + path);
    }
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

// Splits SQL text into statements at ';' outside literals and comments (MySQL rules: backslash escapes in quotes,
// -- and # line comments, /* */ comments; /*! ... */ version comments are dropped too).
std::vector<std::string> splitStatements(const std::string& text)
{
    std::vector<std::string> out;
    std::string current;
    std::size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '\'' || c == '"' || c == '`') {
            const char quote = c;
            current += c;
            ++i;
            while (i < text.size()) {
                const char d = text[i];
                current += d;
                ++i;
                if (d == '\\' && quote != '`' && i < text.size()) {
                    current += text[i];
                    ++i;
                    continue;
                }
                if (d == quote) {
                    if (i < text.size() && text[i] == quote) {
                        current += text[i];
                        ++i;
                        continue;
                    }
                    break;
                }
            }
            continue;
        }
        if ((c == '-' && i + 1 < text.size() && text[i + 1] == '-') || c == '#') {
            while (i < text.size() && text[i] != '\n') {
                ++i;
            }
            continue;
        }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
            const std::size_t end = text.find("*/", i + 2);
            i = end == std::string::npos ? text.size() : end + 2;
            continue;
        }
        if (c == ';') {
            out.push_back(current);
            current.clear();
            ++i;
            continue;
        }
        current += c;
        ++i;
    }
    out.push_back(current);
    std::vector<std::string> nonEmpty;
    for (auto& s : out) {
        if (s.find_first_not_of(" \t\r\n") != std::string::npos) {
            nonEmpty.push_back(s);
        }
    }
    return nonEmpty;
}

bool startsWithWord(const std::string& s, const char* word)
{
    const std::size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) {
        return false;
    }
    std::size_t n = 0;
    while (word[n] != '\0') {
        if (a + n >= s.size() || std::toupper(static_cast<unsigned char>(s[a + n])) != word[n]) {
            return false;
        }
        ++n;
    }
    return true;
}

// The table an INSERT writes ("INSERT INTO `t` ..." or "INSERT INTO t ...").
std::string insertTable(const std::string& s)
{
    std::size_t i = s.find_first_not_of(" \t\r\n");
    i = s.find("INTO", i);
    if (i == std::string::npos) {
        i = s.find("into");
    }
    i = s.find_first_not_of(" \t\r\n", i + 4);
    std::string name;
    if (s[i] == '`') {
        const std::size_t end = s.find('`', i + 1);
        name = s.substr(i + 1, end - i - 1);
    } else {
        while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) != 0 || s[i] == '_' || s[i] == '.')) {
            name += s[i++];
        }
    }
    const std::size_t dot = name.rfind('.');
    return dot == std::string::npos ? name : name.substr(dot + 1);
}

// The columns an INSERT names ("INSERT INTO `t` (`a`,`b`) VALUES ..."); none for one without a column list, as
// mysqldump writes them.
std::vector<std::string> insertColumns(const std::string& s)
{
    std::size_t values = s.find("VALUES");
    if (values == std::string::npos) {
        values = s.find("values");
    }
    const std::size_t open = s.find('(');
    if (values == std::string::npos || open == std::string::npos || open > values) {
        return {};
    }
    std::vector<std::string> columns;
    std::string name;
    for (std::size_t i = open + 1; i < values && s[i] != ')'; ++i) {
        if (s[i] == ',') {
            columns.push_back(name);
            name.clear();
        } else if (s[i] != '`' && std::isspace(static_cast<unsigned char>(s[i])) == 0) {
            name += s[i];
        }
    }
    if (!name.empty()) {
        columns.push_back(name);
    }
    return columns;
}

// The value tuples of an INSERT ... VALUES (...),(...) with MySQL literals: NULL, numbers, 'strings', 0xHEX.
std::vector<Row> insertRows(const std::string& s)
{
    std::vector<Row> rows;
    std::size_t i = s.find("VALUES");
    if (i == std::string::npos) {
        i = s.find("values");
    }
    if (i == std::string::npos) {
        return rows;
    }
    i += 6;
    auto skip = [&] {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i])) != 0) {
            ++i;
        }
    };
    for (;;) {
        skip();
        if (i >= s.size() || s[i] != '(') {
            break;
        }
        ++i;
        Row row;
        for (;;) {
            skip();
            if (s[i] == '\'' || s[i] == '"') {
                const char quote = s[i++];
                std::string v;
                while (i < s.size()) {
                    const char d = s[i];
                    if (d == '\\' && i + 1 < s.size()) {
                        const char e = s[i + 1];
                        v += e == '0'   ? '\0'
                             : e == 'n' ? '\n'
                             : e == 'r' ? '\r'
                             : e == 't' ? '\t'
                             : e == 'Z' ? '\x1A'
                             : e == 'b' ? '\b'
                                        : e;
                        i += 2;
                        continue;
                    }
                    if (d == quote) {
                        if (i + 1 < s.size() && s[i + 1] == quote) {
                            v += quote;
                            i += 2;
                            continue;
                        }
                        ++i;
                        break;
                    }
                    v += d;
                    ++i;
                }
                row.emplace_back(v);
            } else if (s.compare(i, 4, "NULL") == 0) {
                row.emplace_back(std::nullopt);
                i += 4;
            } else if (s.compare(i, 2, "0x") == 0) {
                i += 2;
                std::string v;
                while (i + 1 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i])) != 0) {
                    v += static_cast<char>(std::stoi(s.substr(i, 2), nullptr, 16));
                    i += 2;
                }
                row.emplace_back(v);
            } else {
                std::string v;
                while (i < s.size() && s[i] != ',' && s[i] != ')') {
                    v += s[i++];
                }
                while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back())) != 0) {
                    v.pop_back();
                }
                row.emplace_back(v);
            }
            skip();
            if (s[i] == ',') {
                ++i;
                continue;
            }
            if (s[i] == ')') {
                ++i;
                break;
            }
            throw std::runtime_error("unreadable VALUES near: " + s.substr(i, 40));
        }
        rows.push_back(std::move(row));
        skip();
        if (i < s.size() && s[i] == ',') {
            ++i;
            continue;
        }
        break;
    }
    return rows;
}

// A file or database a command needs is not there: exit 5 for what a command reads from and 4 for the database it
// changes, with a message naming the path. Each is checked before anything is opened, as SQLite would make an empty
// database at a path that has none.
constexpr int kExitInputMissing = 5;
constexpr int kExitTargetMissing = 4;

class MissingInput : public std::runtime_error {
public:
    MissingInput(const std::string& what, int code) : std::runtime_error(what), code_(code) {}
    int code() const { return code_; }

private:
    int code_;
};

void needInput(const std::string& path, const char* what)
{
    if (!std::filesystem::is_regular_file(path)) {
        throw MissingInput(std::string(what) + " " + path + " does not exist", kExitInputMissing);
    }
}

void needTarget(const std::string& path)
{
    if (!std::filesystem::is_regular_file(path)) {
        throw MissingInput("the database " + path + " does not exist: make it with verity-dbtool init",
                           kExitTargetMissing);
    }
}

void init(const std::string& path)
{
    if (std::filesystem::exists(path)) {
        throw std::runtime_error(path + " exists already");
    }
    // The folder it goes in (data/ of a fresh server folder) is made first.
    const std::filesystem::path folder = std::filesystem::absolute(path).parent_path();
    std::error_code made;
    std::filesystem::create_directories(folder, made);
    if (made || !std::filesystem::is_directory(folder)) {
        throw std::runtime_error("cannot make the folder " + folder.string() + " for " + path + ": " +
                                 (made ? made.message() : "a file of that name is in the way"));
    }
    verity::db::CreateSqliteDatabase(path, kVeritySqliteSchema);
}

std::size_t columnCount(verity::db::Connection& c, const std::string& table)
{
    return c.query("PRAGMA table_info(" + table + ")")->rows.size();
}

// What came after the base schema, made in an imported database only when its dump has it, so a 1.0.0 dump is
// imported as before:
// - endl_accounts.password_hash, which init and upgrade-schema add (A-PWHASH) and an export writes: named in a column
//   list or, in a mysqldump without one, the one value past the base schema's (the column is the table's last);
// - endl_resume_tokens, the server's own (A-RESUME), with its schema: an export leaves it out, but an older export or
//   a mysqldump may have its rows.
void addLaterSchema(verity::db::Connection& c, const std::string& table, const std::vector<std::string>& columns,
                    const std::vector<Row>& rows)
{
    if (table == verity::resume::kTokensTable) {
        c.exec(verity::resume::kTokensSchema);
        return;
    }
    if (table != "endl_accounts" || verity::db::HasPasswordHashColumn(c)) {
        return;
    }
    const bool named = std::find(columns.begin(), columns.end(), "password_hash") != columns.end();
    const bool extra = columns.empty() && !rows.empty() && rows.front().size() == columnCount(c, table) + 1;
    if (named || extra) {
        verity::db::AddPasswordHashColumn(c);
    }
}

std::vector<std::string> tableNames(verity::db::Connection& c)
{
    std::vector<std::string> names;
    const auto r = c.query("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%' "
                           "ORDER BY name");
    for (const auto& row : r->rows) {
        names.push_back(row[0].value_or(""));
    }
    return names;
}

// The database a password command works on, and the Argon2id parameters to use.
struct Target {
    std::unique_ptr<verity::db::Connection> connection;
    verity::security::PasswordPolicy policy;
    std::vector<std::string> rest; // the arguments that are not part of the target
};

Target target(const std::vector<std::string>& args)
{
    Target t;
    std::string config;
    std::string backup;
    std::vector<std::string> positional;
    for (std::size_t i = 1; i < args.size(); ++i) {
        if ((args[i] == "--config" || args[i] == "--backup") && i + 1 < args.size()) {
            (args[i] == "--config" ? config : backup) = args[i + 1];
            ++i;
        } else {
            positional.push_back(args[i]);
        }
    }
    verity::db::Config database;
    if (!config.empty()) {
        const auto settings = verity::app::LoadSettings(config);
        verity::security::ValidatePolicy(settings.passwords);
        t.policy = settings.passwords;
        database = settings.database;
    } else {
        if (positional.empty()) {
            throw std::runtime_error("no database: give <db.sqlite> or --config FILE");
        }
        database.sqlitePath = positional.front();
        positional.erase(positional.begin());
    }
    if (database.backend == "sqlite") {
        needTarget(database.sqlitePath);
    }
    t.connection = verity::db::MakeConnection(database);
    t.connection->open();
    if (!backup.empty()) {
        t.rest.push_back("--backup");
        t.rest.push_back(backup);
    }
    t.rest.insert(t.rest.end(), positional.begin(), positional.end());
    return t;
}

int passwordCommand(const std::vector<std::string>& args)
{
    Target t = target(args);
    if (args[0] == "upgrade-schema" && t.rest.empty()) {
        std::printf(verity::db::AddPasswordHashColumn(*t.connection)
                        ? "endl_accounts.password_hash added\n"
                        : "endl_accounts.password_hash is there already: nothing to do\n");
        return 0;
    }
    if (args[0] == "migrate-passwords" && t.rest.size() == 2 && t.rest[0] == "--backup") {
        const std::string& file = t.rest[1];
        if (std::filesystem::exists(file)) {
            throw std::runtime_error("the backup file " + file + " exists already: give a new one");
        }
        if (!verity::db::HasPasswordHashColumn(*t.connection)) {
            throw std::runtime_error(
                "endl_accounts has no password_hash column: run verity-dbtool upgrade-schema first");
        }
        std::size_t saved = 0;
        {
            std::ofstream out(file, std::ios::binary);
            if (!out) {
                throw std::runtime_error("cannot write the backup file " + file);
            }
            saved = verity::db::BackupAccounts(*t.connection, out);
        }
        std::printf("backup: %zu accounts in %s\n", saved, file.c_str());
        const auto counts = verity::db::MigratePasswords(*t.connection, t.policy);
        std::printf("accounts %zu: hashed now %zu, hashed already %zu, without a password %zu\n", counts.accounts,
                    counts.hashed, counts.alreadyHashed, counts.noPassword);
        return 0;
    }
    if (args[0] == "restore-accounts" && t.rest.size() == 1) {
        needInput(t.rest[0], "the backup file");
        const std::size_t rows = verity::db::RestoreAccounts(*t.connection, readFile(t.rest[0]));
        std::printf("restored %zu accounts\n", rows);
        return 0;
    }
    return -1;
}

// Every command, as `verity-dbtool --help` lists them
const char* const kUsage =
    "usage: verity-dbtool init <db> | import <dump.sql> <db> | export <db> <out.sql> | "
    "verify <dump.sql> <db>\n"
    "       verity-dbtool upgrade-schema <target> | migrate-passwords <target> --backup <file> | "
    "restore-accounts <target> <file>\n"
    "       <target>: <db.sqlite> or --config FILE\n"
    "       verity-dbtool --version\n";

// --help or -h anywhere on the command line
bool asksForHelp(const std::vector<std::string>& args)
{
    for (const std::string& a : args) {
        if (a == "--help" || a == "-h") {
            return true;
        }
    }
    return false;
}

int run(const std::vector<std::string>& args)
{
    // --help is a request, not a usage error: the usage on stdout, exit 0, nothing read or made
    if (asksForHelp(args)) {
        std::fputs(kUsage, stdout);
        return 0;
    }
    if (args.size() == 1 && args[0] == "--version") {
        std::printf("verity-dbtool %s\n", VERITY_VERSION);
        return 0;
    }
    if (args.size() == 2 && args[0] == "init") {
        init(args[1]);
        // A new database is ready for either [security] password_hash: the example config sets argon2id, which needs
        // the password_hash column; legacy never reads it (CONFIG.md, Security). An import makes it only when its
        // dump has it (addLaterSchema).
        auto c = verity::db::MakeSqliteConnection(args[1]);
        c->open();
        verity::db::AddPasswordHashColumn(*c);
        std::printf("created %s\n", args[1].c_str());
        return 0;
    }
    if (args.size() == 3 && args[0] == "import") {
        needInput(args[1], "the dump");
        init(args[2]);
        auto c = verity::db::MakeSqliteConnection(args[2]);
        c->open();
        std::map<std::string, std::size_t> counts;
        c->exec("BEGIN");
        for (const auto& statement : splitStatements(readFile(args[1]))) {
            if (!startsWithWord(statement, "INSERT")) {
                continue;
            }
            const std::string table = insertTable(statement);
            const auto rows = insertRows(statement);
            addLaterSchema(*c, table, insertColumns(statement), rows);
            counts[table] += rows.size();
            c->exec(statement);
        }
        c->exec("COMMIT");
        for (const auto& [table, n] : counts) {
            std::printf("%-18s %zu rows\n", table.c_str(), n);
        }
        return 0;
    }
    if (args.size() == 3 && args[0] == "export") {
        needInput(args[1], "the database");
        auto c = verity::db::MakeSqliteConnection(args[1]);
        c->open();
        std::ofstream out(args[2], std::ios::binary);
        out << "-- verity-dbtool export of " << args[1] << "\n";
        for (const auto& table : tableNames(*c)) {
            if (table == verity::resume::kTokensTable) {
                continue; // session state, not data (CONFIG.md, Moving data)
            }
            const auto r = c->query("SELECT * FROM " + table + " ORDER BY rowid");
            for (const auto& row : r->rows) {
                out << "INSERT INTO `" << table << "` (";
                for (std::size_t i = 0; i < r->names.size(); ++i) {
                    out << (i > 0 ? "," : "") << '`' << r->names[i] << '`';
                }
                out << ") VALUES (";
                for (std::size_t i = 0; i < row.size(); ++i) {
                    out << (i > 0 ? "," : "") << verity::db::MysqlLiteral(row[i], r->kinds[i]);
                }
                out << ");\n";
            }
        }
        return 0;
    }
    if (args.size() == 3 && args[0] == "verify") {
        needInput(args[1], "the dump");
        needInput(args[2], "the database");
        std::map<std::string, std::vector<Row>> dump;
        for (const auto& statement : splitStatements(readFile(args[1]))) {
            if (startsWithWord(statement, "INSERT")) {
                auto rows = insertRows(statement);
                auto& list = dump[insertTable(statement)];
                list.insert(list.end(), rows.begin(), rows.end());
            }
        }
        auto c = verity::db::MakeSqliteConnection(args[2]);
        c->open();
        int problems = 0;
        for (const auto& [table, rows] : dump) {
            const auto r = c->query("SELECT * FROM " + table + " ORDER BY rowid");
            std::size_t same = 0;
            for (std::size_t i = 0; i < std::max(rows.size(), r->rows.size()); ++i) {
                if (i < rows.size() && i < r->rows.size() && rows[i] == r->rows[i]) {
                    ++same;
                    continue;
                }
                if (++problems <= 20) {
                    std::printf("%s row %zu differs\n", table.c_str(), i + 1);
                }
            }
            std::printf("%-18s dump %zu, database %zu, equal %zu\n", table.c_str(), rows.size(), r->rows.size(), same);
        }
        std::printf(problems == 0 ? "verify: OK\n" : "verify: %d rows differ\n", problems);
        return problems == 0 ? 0 : 1;
    }
    if (!args.empty() &&
        (args[0] == "upgrade-schema" || args[0] == "migrate-passwords" || args[0] == "restore-accounts")) {
        if (const int code = passwordCommand(args); code >= 0) {
            return code;
        }
    }
    std::fputs(kUsage, stderr);
    return 2;
}

} // namespace

int main(int argc, char** argv)
{
    verity::app::InstallCrashReporting(); // a crash logs and exits, never a dialog
    try {
        return run(std::vector<std::string>(argv + 1, argv + argc));
    } catch (const MissingInput& e) {
        std::fprintf(stderr, "verity-dbtool: %s\n", e.what());
        return e.code();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "verity-dbtool: %s\n", e.what());
        return 1;
    }
}
