#include "ImportSource.h"

#include "Flow.h"
#include "SeededRandom.h"

#include "verity/tools/Fingerprint.h"
#include "verity/tools/Json.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <regex>
#include <set>
#include <system_error>
#include <utility>

namespace verity::flows::importsource {

namespace fs = std::filesystem;

namespace {

// Each account's password as its player types it. EOSERV keeps every character and the case.
const std::vector<std::pair<std::string, std::string>>& Passwords()
{
    static const std::vector<std::pair<std::string, std::string>> passwords = {
        {"alice", "Secret#1"}, {"bob", "hunter22"}, {"carol", "Pa55word"}, {"dave", "dave1234"}, {"erin", "x(y)z=w"}};
    return passwords;
}

// What etheos stores for a bcrypt account (password_version 2): bcrypt(salt + username + password) at cost 4, made
// once with Ubuntu 24.04's libxcrypt (perl's crypt()).
constexpr std::string_view kEtheosBcryptErin = "$2b$04$EtheosFixtureSaltErin.6rq7Brtu1IJJ3PRBzepxlAY3rcbNS6O";

// A row: its columns in the order they were set (a column set again keeps its place).
class Record {
public:
    Record& Set(const std::string& name, Value value)
    {
        for (auto& [key, old] : values_) {
            if (key == name) {
                old = std::move(value);
                return *this;
            }
        }
        values_.emplace_back(name, std::move(value));
        return *this;
    }
    const std::vector<std::pair<std::string, Value>>& values() const { return values_; }

private:
    std::vector<std::pair<std::string, Value>> values_;
};

using Table = std::pair<std::string, std::vector<Record>>;

Value Text(std::string s)
{
    return Value(std::move(s));
}

Value Number(long long n)
{
    return Value(n);
}

const Value kNull{};

std::string Title(std::string name)
{
    if (!name.empty() && name[0] >= 'a' && name[0] <= 'z') {
        name[0] = static_cast<char>(name[0] - 'a' + 'A');
    }
    return name;
}

bool Known(std::string_view schema)
{
    return std::find(kSchemas.begin(), kSchemas.end(), schema) != kSchemas.end();
}

std::string SchemaSql(const fs::path& repo, std::string_view schema)
{
    if (schema == "etheos-0.7.1") {
        return tools::ReadFile(FixturesFolder(repo) / "etheos-install.sql");
    }
    if (!Known(schema)) {
        std::string names;
        for (const std::string_view s : kSchemas) {
            names += (names.empty() ? "" : ", ") + std::string(s);
        }
        throw FlowError("unknown schema " + std::string(schema) + " (one of " + names + ")");
    }
    return tools::ReadFile(FixturesFolder(repo) / "eoserv-install.sql");
}

// The columns and tables an upgrade script adds, read from the script itself.
std::pair<std::vector<std::string>, std::vector<std::string>> UpgradeAdds(const fs::path& repo, const char* name)
{
    const std::string text = tools::ReadFile(FixturesFolder(repo) / name);
    auto all = [&](const std::regex& pattern) {
        std::vector<std::string> found;
        for (auto it = std::sregex_iterator(text.begin(), text.end(), pattern); it != std::sregex_iterator(); ++it) {
            found.push_back((*it)[1].str());
        }
        return found;
    };
    return {all(std::regex("ADD COLUMN `(\\w+)`")), all(std::regex("CREATE TABLE `(\\w+)`"))};
}

// An older EOSERV is 0.7.0 less its upgrades' columns and tables.
void Downgrade(const fs::path& repo, Database& db, std::string_view schema)
{
    std::vector<const char*> steps;
    if (schema == "eoserv-0.5.3") {
        steps = {"eoserv-upgrade-0.6.2_to_0.7.0.sql"};
    } else if (schema == "eoserv-0.5.2") {
        steps = {"eoserv-upgrade-0.6.2_to_0.7.0.sql", "eoserv-upgrade-0.5.2_to_0.5.3.sql"};
    }
    for (const char* step : steps) {
        const auto [columns, tables] = UpgradeAdds(repo, step);
        for (const std::string& column : columns) {
            db.Script("ALTER TABLE characters DROP COLUMN `" + column + "`");
        }
        for (const std::string& table : tables) {
            db.Script("DROP TABLE `" + table + "`");
        }
    }
}

// The synthetic rows, by table, for `schema` (columns the schema lacks are left out when written). The order of the
// draws is part of the fixture: each value is drawn where it is set.
std::vector<Table> Rows(std::string_view schema)
{
    SeededRandom r(kSeed);
    const bool etheos = schema.rfind("etheos", 0) == 0;
    std::vector<Record> accounts;
    long long n = 0;
    for (const auto& [name, password] : Passwords()) {
        const long long created = 1700000000 + n * 86400;
        Record row;
        row.Set("username", Text(name))
            .Set("password", Text(EoservValue(name, password)))
            .Set("fullname", Text("Player " + Title(name)))
            .Set("location", Text("Somewhere"))
            .Set("email", Text(name + "@example.invalid"))
            .Set("computer", Text("PC-" + std::to_string(r.Below(1000))))
            .Set("hdid", Number(1000 + n * 111))
            .Set("regip", Text("10.0." + std::to_string(n) + ".1"))
            .Set("lastip", n % 2 == 0 ? Text("10.0." + std::to_string(n) + ".2") : kNull)
            .Set("created", Number(created))
            .Set("lastused", Number(created + 3600));
        if (etheos) {
            row.Set("password_version", Number(1));
        }
        accounts.push_back(std::move(row));
        ++n;
    }
    if (etheos) {
        // a bcrypt account (password_version 2), carried as it is
        accounts.back().Set("password_version", Number(2)).Set("password", Text(std::string(kEtheosBcryptErin)));
    }

    auto character = [&](const std::string& name, const std::string& account) {
        Record c;
        c.Set("name", Text(name)).Set("account", Text(account)).Set("title", kNull).Set("home", Text("Aeven"));
        c.Set("class", Number(1)).Set("gender", Number(r.Below(2))).Set("race", Number(r.Below(4)));
        c.Set("hairstyle", Number(r.Between(1, 21))).Set("haircolor", Number(r.Below(10)));
        c.Set("map", Number(5)).Set("x", Number(r.Between(5, 30))).Set("y", Number(r.Between(5, 30)));
        c.Set("direction", Number(r.Below(4))).Set("level", Number(r.Between(1, 60)));
        c.Set("exp", Number(r.Below(100000))).Set("hp", Number(50)).Set("tp", Number(40));
        for (const char* stat : {"str", "int", "wis", "agi", "con", "cha"}) {
            c.Set(stat, Number(r.Below(20)));
        }
        c.Set("statpoints", Number(0)).Set("skillpoints", Number(0));
        c.Set("karma", Number(1000 + r.Between(-200, 200)));
        c.Set("inventory", Text("1,250;")).Set("bank", Text("")).Set("spells", Text("1,1;"));
        std::string paperdoll;
        for (int i = 0; i < 15; ++i) {
            paperdoll += (i > 0 ? "," : "") + std::to_string(r.Between(0, 300));
        }
        c.Set("paperdoll", Text(paperdoll + ","));
        c.Set("goldbank", Number(r.Below(5000))).Set("usage", Number(r.Below(10000)));
        return c;
    };
    std::string longBank;
    for (int i = 0; i < 60; ++i) {
        longBank += std::to_string(1000 + i) + "," + std::to_string(100000 + i) + ";";
    }
    std::vector<Record> characters;
    characters.push_back(character("hero", "alice")
                             .Set("guild", Text("ABC"))
                             .Set("guild_rank", Number(0))
                             .Set("guild_rank_string", Text("Leader"))
                             .Set("title", Text("Founder")));
    characters.push_back(character("sidekick", "alice")
                             .Set("guild", Text("ABC"))
                             .Set("guild_rank", Number(4))
                             .Set("guild_rank_string", Text("Member"))
                             .Set("bank", Text(longBank)));
    characters.push_back(character("rich", "bob").Set("inventory", Text("1,5000000;7,2;")));
    characters.push_back(character("veteran", "bob").Set("level", Number(300)).Set("karma", Number(2500)));
    characters.push_back(character("wanderer", "carol")
                             .Set("home", Text("Nowhere"))
                             .Set("partner", Text("hero"))
                             .Set("fiance", Text("sidekick"))
                             .Set("hidden", Number(1)));
    for (const char* name : {"one", "two", "three", "four"}) {
        characters.push_back(character(name, "dave"));
    }
    characters.push_back(character("ghost", "nobody"));
    if (schema != "eoserv-0.5.2") {
        characters[0].Set("quest", Text("1,begin,{};")).Set("vars", Text("x=1"));
    }
    std::vector<Record> guilds(1);
    guilds[0]
        .Set("tag", Text("ABC"))
        .Set("name", Text("The Guild"))
        .Set("description", Text("Made for the tests"))
        .Set("created", Number(1700000000))
        .Set("ranks", Text("Leader,Second,Third,Fourth,Fifth,Sixth,Seventh,Eighth,Ninth,"))
        .Set("bank", Number(250));
    const auto ip = static_cast<long long>((10ULL << 24U) | (20ULL << 16U) | (30ULL << 8U) | 40ULL);
    auto ban = [](Value banIp, Value hdid, Value username, long long expires) {
        Record b;
        b.Set("ip", std::move(banIp)).Set("hdid", std::move(hdid)).Set("username", std::move(username));
        b.Set("setter", Text("hero")).Set("expires", Number(expires));
        return b;
    };
    std::vector<Record> bans{
        ban(kNull, kNull, Text("erin"), 0),           // the account ban
        ban(Number(ip), Number(999), kNull, 0),       // a ban row with its hdid
        ban(kNull, Number(1000 + 2 * 111), kNull, 0), // hdid only: carol's
        ban(kNull, kNull, Text("bob"), 4000000000),   // timed, years ahead
        ban(kNull, kNull, Text("carol"), 1600000000), // run out long ago
    };
    std::vector<Table> out{{"accounts", std::move(accounts)},
                           {"characters", std::move(characters)},
                           {"guilds", std::move(guilds)},
                           {"bans", std::move(bans)}};
    if (schema == "eoserv-0.7.0" || schema == "etheos-0.7.1") {
        Record report;
        report.Set("reporter", Text("bob"))
            .Set("reported", Text("rich"))
            .Set("reason", Text("a test"))
            .Set("time", Number(1700000500))
            .Set("chat_log", Text("hello"));
        out.emplace_back("reports", std::vector<Record>{report});
    }
    return out;
}

// A cell as plain text: a number's digits, a real's shortest form, text as its bytes.
std::string Plain(const Cell& cell)
{
    switch (cell.type) {
    case Cell::Type::Integer:
        return std::to_string(cell.integer);
    case Cell::Type::Real:
        return tools::WriteJson(tools::JsonValue::Real(cell.real));
    default:
        return cell.bytes;
    }
}

std::string Replaced(std::string text, std::string_view from, std::string_view to)
{
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

// RFC 4180, as Export-Csv -UseQuotes AsNeeded writes it; NULL is an empty field without quotes.
std::string CsvField(const Cell& cell)
{
    if (cell.type == Cell::Type::Null) {
        return {};
    }
    std::string text = Plain(cell);
    if (text.empty() || text.find_first_of(",\"\r\n") != std::string::npos) {
        return "\"" + Replaced(text, "\"", "\"\"") + "\"";
    }
    return text;
}

std::vector<std::string> Tables(Database& db)
{
    std::vector<std::string> names;
    for (const Row& row : db.Rows("SELECT name FROM sqlite_master WHERE type = 'table' ORDER BY rowid")) {
        names.push_back(row.cells[0].bytes);
    }
    return names;
}

} // namespace

std::string EoservValue(std::string_view username, std::string_view password, std::string_view salt)
{
    return tools::Sha256Hex(std::string(salt) + std::string(username) + std::string(password));
}

fs::path FixturesFolder(const fs::path& repo)
{
    return repo / "tests" / "fixtures" / "import" / "db";
}

void Build(const fs::path& repo, const fs::path& path, std::string_view schema)
{
    const std::string sql = SchemaSql(repo, schema);
    Remove(path);
    Database db(path, Database::Mode::Create);
    db.Script(sql);
    Downgrade(repo, db, schema);
    db.Script("BEGIN");
    for (const auto& [table, records] : Rows(schema)) {
        const std::vector<std::string> have = db.Columns(table);
        for (const Record& record : records) {
            std::string names;
            std::string marks;
            std::vector<Value> values;
            for (const auto& [name, value] : record.values()) {
                if (std::find(have.begin(), have.end(), name) != have.end()) {
                    names += (names.empty() ? "`" : ", `") + name + "`";
                    marks += marks.empty() ? "?" : ", ?";
                    values.push_back(value);
                }
            }
            std::string insert = "INSERT INTO `";
            insert.append(table).append("` (").append(names).append(") VALUES (").append(marks).append(")");
            db.Rows(insert, values);
        }
    }
    db.Script("COMMIT");
}

std::string Literal(const Cell& cell)
{
    if (cell.type == Cell::Type::Null) {
        return "NULL";
    }
    if (cell.type == Cell::Type::Integer) {
        return std::to_string(cell.integer);
    }
    std::string text = Replaced(Plain(cell), "\\", "\\\\");
    text = Replaced(text, "'", "\\'");
    text = Replaced(text, "\n", "\\n");
    text = Replaced(text, "\r", "\\r");
    return "'" + text + "'";
}

void Dump(const fs::path& repo, const fs::path& path, std::string_view schema)
{
    fs::path source = path;
    source.replace_extension(".dump-source.sdb");
    Build(repo, source, schema);
    std::vector<std::string> lines{"-- a mysqldump-style dump made by verity-flow import-source (synthetic rows)",
                                   "/*!40101 SET NAMES utf8mb4 */;", ""};
    {
        Database db(source, Database::Mode::ReadOnly);
        for (const std::string& table : Tables(db)) {
            const std::string create =
                db.Rows("SELECT sql FROM sqlite_master WHERE name = ?", {Value(table)}).front().cells[0].bytes;
            lines.push_back("DROP TABLE IF EXISTS `" + table + "`;");
            lines.push_back(Replaced(create, "CREATE TABLE IF NOT EXISTS", "CREATE TABLE") +
                            " ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;");
            std::string values;
            for (const Row& row : db.Rows("SELECT * FROM `" + table + "`")) {
                std::string tuple;
                for (const Cell& cell : row.cells) {
                    tuple += (tuple.empty() ? "" : ",") + Literal(cell);
                }
                values += (values.empty() ? "(" : ",(") + tuple + ")";
            }
            if (!values.empty()) {
                std::string insert = "INSERT INTO `";
                insert.append(table).append("` VALUES ").append(values).append(";");
                lines.push_back(insert);
            }
            lines.emplace_back();
        }
    }
    Remove(source);
    std::string text;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        text += (i > 0 ? "\n" : "") + lines[i];
    }
    tools::WriteFile(path, text);
}

void CsvFolder(const fs::path& repo, const fs::path& folder, std::string_view schema)
{
    fs::create_directories(folder);
    std::error_code ignored;
    for (const auto& entry : fs::directory_iterator(folder, ignored)) {
        if (entry.path().extension() == ".csv") {
            Remove(entry.path());
        }
    }
    const fs::path source = folder / "csv-source.sdb";
    Build(repo, source, schema);
    {
        Database db(source, Database::Mode::ReadOnly);
        for (const std::string& table : Tables(db)) {
            const std::vector<Row> rows = db.Rows("SELECT * FROM `" + table + "`");
            std::string text;
            if (!rows.empty()) {
                std::string header;
                for (const std::string& name : rows.front().names) {
                    Cell cell;
                    cell.type = Cell::Type::Text;
                    cell.bytes = name;
                    header += (header.empty() ? "" : ",") + CsvField(cell);
                }
                text = header + "\r\n";
                for (const Row& row : rows) {
                    std::string line;
                    for (std::size_t i = 0; i < row.cells.size(); ++i) {
                        line += (i > 0 ? "," : "") + CsvField(row.cells[i]);
                    }
                    text += line + "\r\n";
                }
            }
            tools::WriteFile(folder / PathOf(table + ".csv"), "\xEF\xBB\xBF" + text);
        }
    }
    Remove(source);
}

int ImportSourceCommand(const std::vector<std::string>& args)
{
    std::optional<std::string> out;
    std::vector<std::string> schemas;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        auto value = [&]() -> std::string {
            const std::size_t eq = arg.find('=');
            if (eq != std::string::npos) {
                return arg.substr(eq + 1);
            }
            if (i + 1 == args.size()) {
                throw std::invalid_argument(arg + " needs a value");
            }
            return args[++i];
        };
        if (arg == "--help" || arg == "-h") {
            std::fputs("usage: verity-flow import-source --out DIR [--schema NAME ...]\n", stdout);
            return 0;
        }
        if (arg == "--out" || arg.rfind("--out=", 0) == 0) {
            out = value();
        } else if (arg == "--schema" || arg.rfind("--schema=", 0) == 0) {
            const std::string schema = value();
            if (!Known(schema)) {
                throw std::invalid_argument("--schema: invalid choice: '" + schema + "'");
            }
            schemas.push_back(schema);
        } else {
            throw std::invalid_argument("unknown argument " + arg);
        }
    }
    if (!out) {
        throw std::invalid_argument("the following arguments are required: --out");
    }
    const fs::path repo = fs::current_path();
    if (!fs::is_directory(FixturesFolder(repo))) {
        throw FlowError("no tests/fixtures/import/db here: run from the repository's root");
    }
    const fs::path folder = PathOf(*out);
    fs::create_directories(folder);
    tools::WriteFile(folder / "salt.txt", std::string(kSalt) + "\n");
    if (schemas.empty()) {
        schemas.assign(kSchemas.begin(), kSchemas.end());
    }
    for (const std::string& schema : schemas) {
        const fs::path sdb = folder / PathOf(schema + ".sdb");
        const fs::path sql = folder / PathOf(schema + ".sql");
        Build(repo, sdb, schema);
        Dump(repo, sql, schema);
        const std::string line =
            schema + ": " + Utf8(fs::path(sdb).make_preferred()) + ", " + Utf8(fs::path(sql).make_preferred()) + "\n";
        std::fwrite(line.data(), 1, line.size(), stdout);
    }
    std::fflush(stdout);
    return 0;
}

} // namespace verity::flows::importsource
