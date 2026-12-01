#include "DbtoolFlow.h"

#include "AccountFlow.h"
#include "EoClient.h"
#include "Flow.h"
#include "ImportSource.h"
#include "Play.h"
#include "Server.h"
#include "Sqlite.h"

#include "verity/tools/Json.h"
#include "verity/tools/Process.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <map>
#include <optional>
#include <random>
#include <regex>
#include <set>
#include <utility>

namespace verity::flows::dbtool {

namespace fs = std::filesystem;
using tools::Environment;

namespace {

// REOSERV rows for step 7, the same SQL into SQLite and MariaDB: UTF-8 text with and without a Windows-1252 form, a
// carried password (RustCrypto argon2 0.6.0, "alice" + "Secret#1"), a guild, lists, a permanent ban, quest progress
// with no world map, and a table the original has no place for. (The UTF-8 is spelt in bytes: "Zo\xC3\xAB" is Zoë.)
constexpr const char* kReoservRows =
    "\nINSERT INTO `accounts` (`id`, `name`, `password_hash`, `email`, `real_name`, `location`, `computer`, `hdid`,\n"
    "  `created_at`) VALUES\n"
    " (1, 'alice', "
    "'$argon2id$v=19$m=19456,t=2,p=1$cmVvc2VydmZpeHR1cmUwMQ$/I8S3CBmv2t/b2I14kkCPjGJhsjnJh2yHj0G0hBeLeo',\n"
    "  'alice@example.invalid', 'Zo\xC3\xAB Smith', 'Na\xC3\xAFve \xE2\x82\xAC \xE6\x97\xA5', 'PC-1', 111, "
    "'2025-03-04 05:06:07'),\n"
    " (2, 'bob', 'not-a-hash', 'bob@example.invalid', 'Bob', 'Here', 'PC-2', 222, '2025-03-05 05:06:07');\n"
    "INSERT INTO `guilds` (`id`, `tag`, `name`, `description`, `bank`, `created_at`) VALUES\n"
    " (1, 'ABC', 'G\xC3\xADld', 'about \xC3\xA9', 500, '2025-01-02 00:00:00');\n"
    "INSERT INTO `guild_ranks` (`guild_id`, `index`, `rank`) VALUES (1, 0, 'Leader'), (1, 1, 'Recruiter'), (1, 8, "
    "'New');\n"
    "INSERT INTO `characters` (`id`, `account_id`, `name`, `title`, `home`, `level`, `experience`, `karma`, "
    "`guild_id`,\n"
    "  `guild_rank`, `guild_rank_string`, `boots`, `weapon`) VALUES\n"
    " (1, 1, 'hero', 'Se\xC3\xB1or', 'aeven', 10, 5000, 1500, 1, 1, 'Leader', 11, 19),\n"
    " (2, 2, 'sidekick', NULL, NULL, 1, 0, 1000, NULL, NULL, NULL, 0, 0);\n"
    "INSERT INTO `character_inventory` (`character_id`, `item_id`, `quantity`) VALUES (1, 1, 500), (1, 20, 2);\n"
    "INSERT INTO `character_bank` (`character_id`, `item_id`, `quantity`) VALUES (1, 30, 4);\n"
    "INSERT INTO `character_spells` (`character_id`, `spell_id`, `level`) VALUES (1, 1, 0), (1, 2, 3);\n"
    "INSERT INTO `character_quest_progress` (`character_id`, `quest_id`, `state`, `npc_kills`, `player_kills`, "
    "`done_at`,\n"
    "  `completions`) VALUES (1, 7, 0, '{}', 0, NULL, 0);\n"
    "INSERT INTO `bans` (`account_id`, `ip`, `duration`, `created_at`) VALUES (2, '10.0.0.2', NULL, '2026-01-01 "
    "00:00:00');\n"
    "INSERT INTO `board_posts` (`board_id`, `character_id`, `subject`, `body`) VALUES (1, 1, 'hello', 'world');\n";

// The guide's mysqldump options (EOSERV_IMPORT.md 8.2), run here as MariaDB's mariadb-dump; --default-character-set
// is the one choice.
const std::vector<std::string>& DumpOptions()
{
    static const std::vector<std::string> dumpOptions = {"--single-transaction", "--hex-blob", "--no-tablespaces"};
    return dumpOptions;
}

// The guide's export of one table (EOSERV_IMPORT.md 1.1), from the rows Invoke-Sqlcmd would give: here, from JSON.
// Export-Csv writes numbers in the current culture, so the machine's is made one with another minus sign first, and the
// guide's first line, the invariant culture, must undo it.
constexpr const char* kExportCsv = R"(param([string]$json, [string]$csv)
$local = [cultureinfo]::new('en-US'); $local.NumberFormat.NegativeSign = '~'
[System.Threading.Thread]::CurrentThread.CurrentCulture = $local
[System.Threading.Thread]::CurrentThread.CurrentCulture = [cultureinfo]::InvariantCulture
$rows = Get-Content -Raw -Encoding utf8 $json | ConvertFrom-Json
$rows | Export-Csv -Path $csv -NoTypeInformation -Encoding utf8BOM -UseQuotes AsNeeded
if (-not (Test-Path $csv)) { New-Item -ItemType File $csv | Out-Null }
)";

std::string Strip(std::string_view text)
{
    const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; };
    while (!text.empty() && blank(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && blank(text.back())) {
        text.remove_suffix(1);
    }
    return std::string(text);
}

std::vector<std::string> Lines(const std::string& text)
{
    std::vector<std::string> lines;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t end = text.find('\n', at);
        lines.push_back(text.substr(at, end == std::string::npos ? std::string::npos : end - at));
        at = end == std::string::npos ? text.size() : end + 1;
    }
    return lines;
}

bool Has(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

bool EndsWith(std::string_view text, std::string_view end)
{
    return text.size() >= end.size() && text.substr(text.size() - end.size()) == end;
}

std::string Tail(const std::string& text, std::size_t n)
{
    return text.size() <= n ? text : text.substr(text.size() - n);
}

// `items` joined with `between`.
std::string Joined(const std::vector<std::string>& items, std::string_view between)
{
    std::string out;
    for (const std::string& item : items) {
        out += (out.empty() ? "" : std::string(between)) + item;
    }
    return out;
}

// The last `n` lines of `text`, joined with " | ".
std::string LastLines(const std::string& text, std::size_t n)
{
    const std::vector<std::string> lines = Lines(Strip(text));
    return Joined({lines.end() - static_cast<std::ptrdiff_t>(std::min(n, lines.size())), lines.end()}, " | ");
}

// The first three "differs" lines of a verify-import's output, joined with " | ".
std::string Differs(const std::string& out)
{
    std::vector<std::string> found;
    for (const std::string& line : Lines(out)) {
        if (line.rfind("differs", 0) == 0 && found.size() < 3) {
            found.push_back(line);
        }
    }
    return Joined(found, " | ");
}

std::string Exit(int code)
{
    return "exit " + std::to_string(code);
}

std::string Compact(const Json& value)
{
    return tools::WriteJson(value);
}

long long CodeOf(const Json& reply)
{
    const Json* code = reply.find("code");
    return code != nullptr ? code->number : -1;
}

std::string RandomHex(std::size_t bytes)
{
    std::random_device device;
    std::string out;
    for (std::size_t i = 0; i < bytes; ++i) {
        char two[3];
        std::snprintf(two, sizeof two, "%02x", device() & 0xFFU);
        out += two;
    }
    return out;
}

// A row's cells as the flow compares them: text and blobs alike as their bytes.
std::vector<Cell> Bytes(const Row& row)
{
    std::vector<Cell> cells = row.cells;
    for (Cell& cell : cells) {
        if (cell.type == Cell::Type::Blob) {
            cell.type = Cell::Type::Text;
        }
    }
    return cells;
}

std::vector<std::string> Columns(const fs::path& db, const std::string& table = "endl_accounts")
{
    if (!fs::exists(db)) {
        return {};
    }
    Database database(db, Database::Mode::ReadOnly);
    return database.Columns(table);
}

std::vector<std::vector<Cell>> Accounts(const fs::path& db)
{
    std::vector<std::vector<Cell>> rows;
    for (const Row& row : Query(db, "SELECT * FROM endl_accounts ORDER BY rowid")) {
        rows.push_back(Bytes(row));
    }
    return rows;
}

std::vector<std::vector<Cell>> Tokens(const fs::path& db)
{
    Database database(db, Database::Mode::ReadOnly);
    std::vector<std::vector<Cell>> rows;
    if (database.Rows("SELECT 1 FROM sqlite_master WHERE name = 'endl_resume_tokens'").empty()) {
        return rows;
    }
    for (const Row& row : database.Rows("SELECT * FROM endl_resume_tokens ORDER BY rowid")) {
        rows.push_back(Bytes(row));
    }
    return rows;
}

long long Count(const fs::path& db, const std::string& table)
{
    return Query(db, "SELECT COUNT(*) FROM " + table).front().cells[0].integer;
}

// The dump without its first line, which names the database it came from.
std::string Body(const fs::path& dump)
{
    const std::string text = tools::ReadFile(dump);
    const std::size_t end = text.find('\n');
    return end == std::string::npos ? std::string() : text.substr(end + 1);
}

std::string CellText(const Cell& cell)
{
    switch (cell.type) {
    case Cell::Type::Null:
        return "NULL";
    case Cell::Type::Integer:
        return std::to_string(cell.integer);
    default:
        return cell.bytes;
    }
}

// The token rows as 1.0.0's export wrote them, or as mysqldump does (no column list).
std::string TokenInserts(const std::vector<std::vector<Cell>>& rows, bool withColumns)
{
    const std::string names =
        withColumns ? "(`token_hash`,`ident_account`,`ident_character`,`issued`,`expires`) " : std::string();
    std::string out;
    for (const std::vector<Cell>& row : rows) {
        out += "INSERT INTO `endl_resume_tokens` " + names + "VALUES ('" + CellText(row[0]) + "'," + CellText(row[1]) +
               "," + CellText(row[2]) + "," + CellText(row[3]) + "," + CellText(row[4]) + ");\n";
    }
    return out;
}

// A JSON report, or an empty object when the output is not one.
Json ReportOf(const ToolRun& ran)
{
    try {
        return tools::ParseJson(ran.out, tools::JsonReading::Lenient());
    } catch (const tools::JsonError&) {
        return Json::Object();
    }
}

// What two reads of the same rows must agree on: the source's kind, the counts, the passwords and every issue.
struct Comparable {
    Json kind;
    Json counts;
    Json passwords;
    std::vector<std::string> issues; // (code, table, key, field, detail) as JSON arrays, sorted
};

Json MemberOf(const Json& value, const std::string& name)
{
    const Json* member = value.find(name);
    return member != nullptr ? *member : Json::Null();
}

Comparable ComparableOf(const Json& report)
{
    Comparable c;
    c.kind = MemberOf(MemberOf(report, "source"), "kind");
    c.counts = MemberOf(report, "counts");
    c.passwords = MemberOf(report, "passwords");
    const Json* issues = report.find("issues");
    if (issues != nullptr) {
        for (const Json& issue : issues->items) {
            Json key = Json::Array();
            for (const char* name : {"code", "table", "key", "field", "detail"}) {
                key.push(MemberOf(issue, name));
            }
            c.issues.push_back(Compact(key));
        }
    }
    std::sort(c.issues.begin(), c.issues.end());
    return c;
}

bool Same(const Comparable& a, const Comparable& b)
{
    return SameResult(a.kind, b.kind) && SameResult(a.counts, b.counts) && SameResult(a.passwords, b.passwords) &&
           a.issues == b.issues;
}

bool Empty(const Json& report)
{
    return report.kind != Json::Kind::Object || report.members.empty();
}

// What a dump's report has that its SQLite source's lacks (+) and the other way round (-), or "same".
std::string Difference(const Json& read, const Json& direct)
{
    if (Empty(read) || Empty(direct)) {
        return "no report";
    }
    const Comparable a = ComparableOf(read);
    const Comparable b = ComparableOf(direct);
    std::vector<std::string> out;
    const std::pair<const char*, std::pair<const Json*, const Json*>> parts[] = {
        {"kind", {&a.kind, &b.kind}}, {"counts", {&a.counts, &b.counts}}, {"passwords", {&a.passwords, &b.passwords}}};
    for (const auto& [name, values] : parts) {
        if (!SameResult(*values.first, *values.second)) {
            out.push_back(std::string(name) + " " + Compact(*values.first) + " vs " + Compact(*values.second));
        }
    }
    for (const std::string& issue : a.issues) {
        if (std::find(b.issues.begin(), b.issues.end(), issue) == b.issues.end()) {
            out.push_back("+" + issue);
        }
    }
    for (const std::string& issue : b.issues) {
        if (std::find(a.issues.begin(), a.issues.end(), issue) == a.issues.end()) {
            out.push_back("-" + issue);
        }
    }
    return out.empty() ? "same" : Joined(out, "; ");
}

// The original's pub/dbb001.ebf (Msgboardcontrol.cpp SaveBoards, BuildBoardData) for boards 1 to 8, each post its
// author, subject and body.
using Post = std::vector<std::string>;
std::string Ebf(const std::map<int, std::vector<Post>>& boards)
{
    auto number = [](std::size_t value, std::size_t width) {
        std::string digits;
        do {
            digits += static_cast<char>(value % 253 + 1);
            value /= 253;
        } while (value != 0);
        return digits + std::string(width - digits.size(), '\xFE');
    };
    std::string lengths;
    std::string contents;
    for (int board = 1; board <= 8; ++board) {
        const auto found = boards.find(board);
        const std::vector<Post> posts = found != boards.end() ? found->second : std::vector<Post>{};
        std::string data = number(posts.size(), 2) + "\xFF";
        for (const Post& post : posts) {
            for (const std::string& part : post) {
                data += number(part.size(), 2) + "\xFF";
            }
        }
        for (const Post& post : posts) {
            for (const std::string& part : post) {
                data += part;
            }
        }
        lengths += number(data.size(), 4);
        contents += data;
    }
    return lengths + contents;
}

// A cell as the JSON value a row's value is written as: null, a number or a string.
Json JsonOf(const Cell& cell)
{
    switch (cell.type) {
    case Cell::Type::Null:
        return Json::Null();
    case Cell::Type::Integer:
        return Json::Integer(cell.integer);
    case Cell::Type::Real:
        return Json::Real(cell.real);
    default:
        return Json::String(cell.bytes);
    }
}

class Flow {
public:
    Flow(fs::path exe, fs::path dbtool, fs::path root)
        : exe_(std::move(exe)), dbtool_(std::move(dbtool)), root_(std::move(root)), data_(root_ / "data"),
          repo_(fs::current_path())
    {
    }

    int Run();

private:
    ToolRun Tool(const std::vector<std::string>& args, const ToolOptions& options = {}) const
    {
        std::vector<std::string> command{Utf8(dbtool_)};
        command.insert(command.end(), args.begin(), args.end());
        return RunTool(command, options);
    }
    static std::string P(const fs::path& path) { return Utf8(path); }

    void MakeAccounts(const fs::path& db, const std::vector<std::pair<std::string, std::string>>& schemes);
    void RoundTrip(const std::string& label, const fs::path& source, const fs::path& dump, const fs::path& target,
                   bool wantHash, const fs::path& exported);
    void ResumeTokens();
    void ImportEoserv();
    void MysqlFlow();
    void DumpFlow();
    void CsvFlow();
    fs::path Fixtures() const { return importsource::FixturesFolder(repo_); }
    void WriteSalt(const fs::path& salt) const { tools::WriteFile(salt, std::string(importsource::kSalt) + "\n"); }

    fs::path exe_;
    fs::path dbtool_;
    fs::path root_;
    fs::path data_;
    fs::path repo_;
    Checks check_;
};

void Flow::MakeAccounts(const fs::path& db, const std::vector<std::pair<std::string, std::string>>& schemes)
{
    for (const auto& [scheme, name] : schemes) {
        account::Started started = account::Start(exe_, root_, Utf8(db.filename()), scheme);
        Finally(
            [&] {
                Session s = Session::WebSocket("127.0.0.1", started.ws);
                s.Init();
                const Json made = account::Create(s, name, "secret1");
                std::string what = scheme;
                what.append(": the server creates account ").append(name).append(" (").append(Compact(made));
                what.append(")");
                check_(CodeOf(MemberOf(made, "create")) == ACCOUNT_CREATED, what);
                s.Close();
            },
            [&] { started.server->Stop(); });
    }
}

void Flow::RoundTrip(const std::string& label, const fs::path& source, const fs::path& dump, const fs::path& target,
                     bool wantHash, const fs::path& exported)
{
    ToolRun tool = Tool({"import", P(dump), P(target)});
    check_(tool.code == 0, label + ": the dump imports into a new database (" + Exit(tool.code) + ": " +
                               (Strip(tool.err).empty() ? Strip(tool.out) : Strip(tool.err)) + ")");
    if (tool.code != 0) {
        return;
    }
    tool = Tool({"verify", P(dump), P(target)});
    check_(tool.code == 0 && Has(tool.out, "verify: OK"),
           label + ": verify finds every row of the dump in the database (" + LastLines(tool.out, 1) + ")");
    const std::vector<std::string> columns = Columns(target);
    const bool hasHash = std::find(columns.begin(), columns.end(), "password_hash") != columns.end();
    check_(hasHash == wantHash && columns == Columns(source),
           label + ": the imported endl_accounts has the source's columns (" + Joined(columns, ", ") + ")");
    const auto rows = Accounts(target);
    check_(rows == Accounts(source),
           label + ": the accounts equal the source's row for row (" + std::to_string(rows.size()) + " rows)");
    fs::path again = target;
    again.replace_extension(".again.sql");
    Finally(
        [&] {
            Tool({"export", P(target), P(again)});
            check_(Body(again) == Body(exported), label + ": the imported database exports to the source's dump");
        },
        [&] { Remove(again); });
}

void Flow::ResumeTokens()
{
    const fs::path src = data_ / "dbtool_flow_tok.sqlite";
    const fs::path dump = data_ / "dbtool_flow_tok.sql";
    const fs::path dst = data_ / "dbtool_flow_tokin.sqlite";
    std::vector<fs::path> made{src, dump, dst};
    for (const char* n : {"old.sql", "old.sqlite", "plain.sql", "plain.sqlite"}) {
        made.push_back(data_ / (std::string("dbtool_flow_tok") + n));
    }
    for (const fs::path& path : made) {
        Remove(path);
    }
    Finally(
        [&] {
            Tool({"init", P(src)});
            std::vector<std::vector<Cell>> live;
            account::Started started = play::Start(exe_, root_, Utf8(src.filename()));
            Finally(
                [&] {
                    play::Player player = play::MakePlayer(started.ws, "dbtok");
                    play::Drop(player); // the server gives the token its window
                    live = Tokens(src);
                    check_(live.size() == 1 && live[0][4].type != Cell::Type::Null,
                           "tokens: a player who dropped leaves one live token (" + std::to_string(live.size()) +
                               " row(s))");
                    Tool({"export", P(src), P(dump)}); // while the token is live
                },
                [&] { started.server->Stop(); });
            check_(!Has(tools::ReadFile(dump), "endl_resume_tokens"),
                   "tokens: the export leaves endl_resume_tokens out");
            RoundTrip("tokens: the dump of a live token", src, dump, dst, true, dump);
            struct Form {
                fs::path dump;
                fs::path db;
                bool withColumns;
                const char* label;
            };
            for (const Form& form :
                 {Form{made[3], made[4], true, "1.0.0's export"}, Form{made[5], made[6], false, "mysqldump"}}) {
                const std::string label = form.label;
                tools::WriteFile(form.dump, tools::ReadFile(dump) + TokenInserts(live, form.withColumns));
                ToolRun tool = Tool({"import", P(form.dump), P(form.db)});
                check_(tool.code == 0, "tokens: a dump with token rows, as " + label + " writes it, imports (" +
                                           Exit(tool.code) + ": " +
                                           (Strip(tool.err).empty() ? Strip(tool.out) : Strip(tool.err)) + ")");
                if (tool.code != 0) {
                    continue;
                }
                tool = Tool({"verify", P(form.dump), P(form.db)});
                check_(tool.code == 0 && Tokens(form.db) == live,
                       "tokens: " + label + ": the table is made and holds the rows, verify OK (" +
                           LastLines(tool.out, 1) + ")");
                fs::path again = form.db;
                again.replace_extension(".again.sql");
                Tool({"export", P(form.db), P(again)});
                check_(Body(again) == Body(dump), "tokens: " + label + ": an export of it leaves the tokens out again");
                Remove(again);
            }
        },
        [&] {
            for (const fs::path& path : made) {
                Remove(path);
            }
        });
}

void Flow::ImportEoserv()
{
    const fs::path source = data_ / "dbtool_flow_eoserv.sdb";
    const fs::path salt = data_ / "dbtool_flow_salt.txt";
    const fs::path target = data_ / "dbtool_flow_imported.sqlite";
    const fs::path backup = data_ / "dbtool_flow_import_backup.sqlite";
    const fs::path report = data_ / "dbtool_flow_import_report.json";
    const fs::path empty = data_ / "dbtool_flow_not_eoserv.sdb";
    const fs::path missing = data_ / "dbtool_flow_missing.sqlite";
    std::vector<fs::path> made{source, salt, target, backup, report, empty, missing};
    for (const fs::path& path : made) {
        Remove(path);
    }
    Finally(
        [&] {
            importsource::Build(repo_, source);
            WriteSalt(salt);
            const std::vector<std::string> common{"--from", "sqlite:" + P(source), "--salt-file", P(salt), "--backup",
                                                  P(backup)};
            auto run = [&](const std::vector<std::string>& args) {
                std::vector<std::string> all{"import-eoserv"};
                all.insert(all.end(), common.begin(), common.end());
                all.insert(all.end(), args.begin(), args.end());
                return Tool(all);
            };
            auto loginAs = [&](const std::vector<std::pair<std::string, std::string>>& tries, bool untilGone) {
                std::vector<Json> replies;
                account::Started started = account::Start(exe_, root_, Utf8(target.filename()), "argon2id");
                Finally(
                    [&] {
                        Session s = Session::Tcp("127.0.0.1", started.tcp);
                        s.Init();
                        for (const auto& [name, password] : tries) {
                            replies.push_back(account::Login(s, name, password, untilGone));
                        }
                        s.Close();
                    },
                    [&] { started.server->Stop(); });
                return replies;
            };

            ToolRun tool = Tool({"setup", "--sqlite", P(target)});
            const std::vector<std::string> setupColumns = Columns(target);
            check_(tool.code == 0 &&
                       std::find(setupColumns.begin(), setupColumns.end(), "password_hash") != setupColumns.end(),
                   "import: setup makes the target (" + Exit(tool.code) + ")");
            std::string before = tools::ReadFile(target);
            const struct {
                std::vector<std::string> args;
                int want;
                const char* label;
            } cases[] = {
                {{"--to", P(target), "--check"}, 3, "--check finds the fixture's losses"},
                {{"--to", P(target), "--dry-run"}, 3, "--dry-run finds them too"},
                {{"--to", P(target)}, 3, "an import with losses and no --accept-loss"},
                {{"--to", P(target), "--dry-run", "--accept-loss"}, 0, "a dry run that accepts them"},
            };
            for (const auto& c : cases) {
                tool = run(c.args);
                check_(tool.code == c.want, std::string("import: ") + c.label + ": " + Exit(tool.code) + " (want " +
                                                std::to_string(c.want) + ")");
            }
            check_(tools::ReadFile(target) == before && !fs::exists(backup),
                   "import: none of them changed the target's bytes or made a backup");
            tool = run({"--to", P(target), "--check", "--dry-run"});
            check_(tool.code == 2, "import: --check with --dry-run is a usage error: " + Exit(tool.code));
            tool = run({"--to", P(missing)});
            check_(tool.code == 4 && Has(tool.out, "verity-dbtool setup"),
                   "import: a missing target is exit 4 and names setup (" + Exit(tool.code) + ")");
            {
                Database created(empty, Database::Mode::Create);
            }
            tool = Tool({"import-eoserv", "--from", "sqlite:" + P(empty), "--salt-file", P(salt), "--to", P(target)});
            check_(tool.code == 5, "import: a database that is not EOSERV's is exit 5 (" + Exit(tool.code) + ")");

            tool = run({"--to", P(target), "--accept-loss", "--report", "json", "--report-file", P(report)});
            const Json result = tool.code == 0 ? ReportOf(tool) : Json::Object();
            const Json* outcome = result.find("result");
            const std::vector<std::string> errLines = Lines(Strip(tool.err));
            check_(tool.code == 0 && outcome != nullptr && outcome->text == "accepted" && fs::exists(report),
                   "import: the import with --accept-loss writes and reports (" + Exit(tool.code) + ": " +
                       (errLines.empty() ? std::string() : errLines.back()) + ")");
            const long long backed = Count(backup, "endl_accounts");
            check_(backed == 0, "import: the backup is the target as it was before the write (" +
                                    std::to_string(backed) + " accounts)");
            const std::string text = fs::exists(report) ? tools::ReadFile(report) : std::string();
            check_(!Has(text, importsource::kSalt) && !Has(text, "@example.invalid") && !Has(text, "$argon2id$"),
                   "import: the report names no salt, e-mail address or hash");
            const std::string after = tools::ReadFile(target);
            fs::remove(backup);
            tool = run({"--to", P(target), "--accept-loss"});
            check_(tool.code == 0 && Has(tool.out, "nothing to do") && tools::ReadFile(target) == after &&
                       !fs::exists(backup),
                   "import: a second run changes nothing (" + Exit(tool.code) + ")");
            // 10.3: the source mapped again equals the target, from the SQLite file and from a mysqldump of it
            const fs::path dump = data_ / "dbtool_flow_eoserv_dump.sql";
            made.push_back(dump);
            made.push_back(data_ / "dbtool_flow_eoserv_dump.dump-source.sdb");
            importsource::Dump(repo_, dump);
            auto verifyImport = [&](const std::string& given, const std::vector<std::string>& more) {
                std::vector<std::string> all{"verify-import", "--from", given,    "--salt-file",
                                             P(salt),         "--to",   P(target)};
                all.insert(all.end(), more.begin(), more.end());
                return Tool(all);
            };
            for (const std::string& given : {"sqlite:" + P(source), "dump:" + P(dump)}) {
                tool = verifyImport(given, {});
                check_(tool.code == 0 && Has(tool.out, "verified: the target holds the source's rows") &&
                           EndsWith(Strip(tool.out), "exit 0") && tools::ReadFile(target) == after,
                       "verify-import: the " + given.substr(0, given.find(':')) +
                           " source equals the target, row and field, and nothing is written (" + Exit(tool.code) +
                           ": " + Differs(tool.out) + ")");
            }

            auto carried = [&] { return Count(target, "endl_import_passwords"); };
            const long long passwords = carried();
            const std::vector<Json> first = loginAs({{"alice", "secret1"}, {"alice", "Secret#1"}}, false);
            check_(CodeOf(first[0]) == LOGIN_WRONG_PASSWORD && CodeOf(first[1]) == LOGIN_OK,
                   "import: the carried password logs in as typed, not in the original's form (" + Compact(first[0]) +
                       ", " + Compact(first[1]) + ")");
            const auto rows = Accounts(target);
            const std::string hashed = rows.empty() ? std::string() : rows[0].back().bytes;
            check_(hashed.rfind("$argon2id$", 0) == 0, "import: that login stored the account's hash");
            const Json again = loginAs({{"alice", "secret1"}}, true).front();
            check_(carried() == passwords - 1, "import: the next start-up deleted the carried row (" +
                                                   std::to_string(carried()) + " left of " + std::to_string(passwords) +
                                                   ")");
            check_(CodeOf(again) == LOGIN_OK || CodeOf(again) == account::LOGIN_LOGGED_IN,
                   "import: from then on the original's form logs in (" + Compact(again) + ")");
            tool = verifyImport("sqlite:" + P(source), {});
            check_(tool.code == 1 && Has(tool.out, " password_hash: the source gives NULL") &&
                       Has(tool.out, "a login, for one, sets password_hash"),
                   "verify-import: after a login it names the changed account (" + Exit(tool.code) + ")");

            ToolOptions typed;
            typed.input = "newpass1\n";
            tool = Tool({"set-password", P(target), "bob", "newpass1"}, typed);
            check_(tool.code == 2 && Has(tool.err, "never an argument"),
                   "set-password: a password given as an argument is refused (" + Exit(tool.code) + ")");
            typed.input = "NewPass1\n";
            tool = Tool({"set-password", P(target), "bob"}, typed);
            check_(tool.code == 0 && carried() == passwords - 2,
                   "set-password: the password from stdin is set and the carried one dropped (" + Exit(tool.code) +
                       ")");

            tool = Tool({"ban-account", P(target), "bob"});
            check_(tool.code == 0, "ban-account: bob is banned (" + Exit(tool.code) + ": " + Strip(tool.err) + ")");
            const Json refused = loginAs({{"bob", "NewPass1"}}, false).front();
            check_(CodeOf(refused) == play::LOGIN_BANNED,
                   "ban-account: the login refuses the banned account (" + Compact(refused) + ")");
            tool = Tool({"unban-account", P(target), "bob"});
            check_(tool.code == 0, "unban-account: the ban is lifted (" + Exit(tool.code) + ")");
            tool = Tool({"ban-account", P(target), "nobody"});
            check_(tool.code == 1 && Has(tool.err, "no account nobody"),
                   "ban-account: an unknown account is named (" + Exit(tool.code) + ")");

            // 14.2 --merge: a second server's account after the target's, its password carried; a name the target
            // has already is refused with nothing written
            const fs::path second = data_ / "dbtool_flow_eoserv_second.sdb";
            made.push_back(second);
            importsource::Build(repo_, second);
            {
                Database db(second, Database::Mode::ReadWrite);
                db.Script("DELETE FROM accounts WHERE username <> 'alice'; DELETE FROM characters WHERE account <> "
                          "'alice'; DELETE FROM guilds; DELETE FROM bans; UPDATE characters SET name = 'z' || name, "
                          "account = 'zed', guild = NULL, guild_rank = NULL, guild_rank_string = NULL, partner = "
                          "NULL, fiance = NULL");
                db.Rows("UPDATE accounts SET username = 'zed', password = ?",
                        {Value(importsource::EoservValue("zed", "Secret#1"))});
            }
            before = tools::ReadFile(target);
            const std::vector<std::string> fromSecond{"import-eoserv", "--from",  "sqlite:" + P(second),
                                                      "--salt-file",   P(salt),   "--to",
                                                      P(target),       "--merge", "--accept-loss"};
            std::vector<std::string> both = fromSecond;
            both.insert(both.end() - 1, "--replace");
            tool = Tool(both);
            check_(tool.code == 2 && tools::ReadFile(target) == before,
                   "merge: --merge with --replace is a usage error (" + Exit(tool.code) + ")");
            std::vector<std::string> merging = fromSecond;
            merging.insert(merging.end(), {"--backup", P(backup)});
            tool = Tool(merging);
            // (the target's text columns compare under the server's MYSQL_CI collation, so the rows are read here)
            std::map<std::string, long long> idents;
            for (const Row& row : Query(target, "SELECT ident, account FROM endl_accounts")) {
                idents[row.cells[1].bytes] = row.cells[0].integer;
            }
            std::set<long long> owners;
            for (const Row& row : Query(target, "SELECT name, ident_account FROM endl_characters")) {
                if (row.cells[0].bytes == "zhero" || row.cells[0].bytes == "zsidekick") {
                    owners.insert(row.cells[1].integer);
                }
            }
            std::optional<long long> zed;
            if (const auto found = idents.find("zed"); found != idents.end()) {
                zed = found->second;
                idents.erase(found);
            }
            long long highest = 0;
            for (const auto& [name, ident] : idents) {
                highest = std::max(highest, ident);
            }
            std::vector<std::string> ownerList;
            ownerList.reserve(owners.size());
            for (const long long owner : owners) {
                ownerList.push_back(std::to_string(owner));
            }
            check_(tool.code == 0 && Has(tool.out, "merged after the target's rows") && zed && *zed > highest &&
                       owners == std::set<long long>{zed.value_or(-1)},
                   "merge: the second server's account comes after the target's, with its characters (" +
                       Exit(tool.code) + ": " + (zed ? std::to_string(*zed) : "none") + ", " + std::to_string(highest) +
                       ", " + Joined(ownerList, ", ") + ")");
            Remove(backup);
            tool = verifyImport("sqlite:" + P(second), {"--merge"});
            check_(tool.code == 0 && Has(tool.out, "verified: the target holds the source's rows") &&
                       Has(tool.out, "not compared  "),
                   "verify-import --merge: the merged rows are the second server's, under the recorded idents (" +
                       Exit(tool.code) + ": " + LastLines(tool.out, 3) + ")");
            tool = verifyImport("sqlite:" + P(second), {});
            check_(tool.code == 1, "verify-import: without --merge a merged target differs (" + Exit(tool.code) + ")");
            const Json merged = loginAs({{"zed", "Secret#1"}}, false).front();
            check_(CodeOf(merged) == LOGIN_OK,
                   "merge: the merged account logs in with its own password (" + Compact(merged) + ")");
            before = tools::ReadFile(target);
            tool = run({"--to", P(target), "--merge", "--accept-loss"});
            check_(tool.code == 4 && Has(tool.out, "duplicate_name") && tools::ReadFile(target) == before &&
                       !fs::exists(backup),
                   "merge: the first server again clashes on its names and nothing is written (" + Exit(tool.code) +
                       ")");
        },
        [&] {
            for (const fs::path& path : made) {
                Remove(path);
            }
        });
}

std::string Env(const char* name, const std::string& fallback = {})
{
    const Environment env = tools::CurrentEnvironment();
    const auto found = env.find(name);
    return found != env.end() ? found->second : fallback;
}

void Flow::MysqlFlow()
{
    const std::string serverAt = Env("VERITY_TEST_MYSQL");
    if (serverAt.empty()) {
        Checks::Line("SKIPPED: the dbtool flow's MariaDB half: needs VERITY_TEST_MYSQL=host:port");
        return;
    }
    const std::size_t colon = serverAt.rfind(':');
    const std::string host = colon == std::string::npos ? std::string() : serverAt.substr(0, colon);
    const std::string port = colon == std::string::npos ? serverAt : serverAt.substr(colon + 1);
    const std::string unique = RandomHex(4);
    const std::string database = "verity_flow_" + unique;
    const std::string user = "verity_f" + unique;
    const std::string adminPassword = Env("VERITY_TEST_MYSQL_PASSWORD");
    const std::string adminUser = Env("VERITY_TEST_MYSQL_USER", "root");
    const std::string container = Env("VERITY_TEST_MYSQL_CONTAINER");
    const fs::path source = data_ / "dbtool_flow_my_eoserv.sdb";
    const fs::path salt = data_ / "dbtool_flow_my_salt.txt";
    const fs::path ini = data_ / "dbtool_flow_my.ini";
    const fs::path secret = data_ / "dbtool_flow_my_password";
    const fs::path backups = data_ / "dbtool_flow_my_backups";
    const std::vector<fs::path> made{source, salt, ini, secret, backups};
    for (const fs::path& path : made) {
        Remove(path);
    }
    // the tool with this process's environment less its VERITY_* variables, then `env`
    auto tool = [&](const std::vector<std::string>& args, const std::map<std::string, std::string>& env) {
        Environment full;
        for (const auto& [name, value] : tools::CurrentEnvironment()) {
            if (tools::Lower(name).rfind("verity_", 0) != 0) {
                full[name] = value;
            }
        }
        for (const auto& [name, value] : env) {
            full[name] = value;
        }
        ToolOptions options;
        options.environment = &full;
        return Tool(args, options);
    };
    const std::map<std::string, std::string> adminEnv{{"VERITY_SETUP_ADMIN_PASSWORD", adminPassword}};
    const std::map<std::string, std::string> userEnv{{"VERITY_DB_PASSWORD_FILE", P(secret)}};
    const std::vector<std::string> setup{"setup",      "--mysql", "--host", host, "--port",       port,
                                         "--database", database,  "--user", user, "--admin-user", adminUser};
    auto with = [](std::vector<std::string> args, const std::vector<std::string>& more) {
        args.insert(args.end(), more.begin(), more.end());
        return args;
    };
    auto mariadb = [&](const std::string& sql, const std::string& db) {
        std::vector<std::string> command{"docker",  "exec",    "-e", "MYSQL_PWD=" + adminPassword,
                                         container, "mariadb", "-u", adminUser};
        if (!db.empty()) {
            command.push_back(db);
        }
        command.insert(command.end(), {"-e", sql});
        ToolOptions options;
        options.timeout = Seconds(60);
        return RunTool(command, options);
    };
    Finally(
        [&] {
            importsource::Build(repo_, source);
            WriteSalt(salt);
            ToolRun ran = tool(with(setup, {"--check"}), adminEnv);
            check_(ran.code == 4, "mysql: setup --check on a new server is exit 4, not ready (" + Exit(ran.code) + ")");
            ran = tool(setup, adminEnv);
            check_(ran.code == 2 && Has(ran.err, "--new-password-file"),
                   "mysql: a new user with no password given is a usage error (" + Exit(ran.code) + ")");
            ran = tool(with(setup, {"--new-password-file", P(secret), "--write-config", P(ini)}), adminEnv);
            check_(ran.code == 0 && fs::exists(secret) && Has(ran.out, "created"),
                   "mysql: setup makes the database, the tables and the user (" + Exit(ran.code) + ": " +
                       (Strip(ran.err).empty() ? Strip(ran.out) : Strip(ran.err)) + ")");
            const std::string text = fs::exists(ini) ? tools::ReadFile(ini) : std::string();
            const std::string password = fs::exists(secret) ? Strip(tools::ReadFile(secret)) : std::string();
            check_(Has(text, "backend = mysql") && Has(text, "mysql_user = " + user) &&
                       Has(text, "password_hash = argon2id") && !Has(text, password),
                   "mysql: --write-config writes the [database] and [security] keys, never the password");
            const std::string kept = fs::exists(secret) ? tools::ReadFile(secret) : std::string();
            ran = tool(with(setup, {"--new-password-file", P(secret)}), adminEnv);
            check_(ran.code == 0 && tools::ReadFile(secret) == kept,
                   "mysql: for a user that is there, --new-password-file is left as it is (" + Exit(ran.code) + ")");
            ran = tool(setup, adminEnv);
            check_(ran.code == 0 && Has(ran.out, "there"),
                   "mysql: a second setup changes nothing (" + Exit(ran.code) + ": " + Strip(ran.out) + ")");
            ran = tool(with(setup, {"--check"}), adminEnv);
            check_(ran.code == 0 && Has(ran.out, "ready"),
                   "mysql: setup --check finds it ready (" + Exit(ran.code) + ")");

            const std::vector<std::string> common{
                "import-eoserv", "--from", "sqlite:" + P(source), "--salt-file", P(salt), "--config", P(ini)};
            ran = tool(with(common, {"--dry-run"}), userEnv);
            check_(ran.code == 3, "mysql: the dry run finds the fixture's losses (" + Exit(ran.code) + ")");
            ran = tool(with(common, {"--resume", "--accept-loss", "--backup", P(backups / "none.sql")}), userEnv);
            check_(ran.code == 0 && Has(ran.out, "imported"),
                   "mysql: --resume with no interrupted load imports as usual (" + Exit(ran.code) + ": " +
                       (Strip(ran.err).empty() ? Strip(ran.out) : Strip(ran.err)) + ")");
            const fs::path backup = backups / "none.sql";
            check_(fs::exists(backup) && !Has(tools::ReadFile(backup), "INSERT INTO `endl_accounts`"),
                   "mysql: the backup is written first, from the empty target");
            bool staging = false;
            std::error_code ignored;
            for (const auto& entry : fs::directory_iterator(backups, ignored)) {
                staging = staging || EndsWith(Utf8(entry.path().filename()), ".staging.sqlite");
            }
            check_(!staging, "mysql: the staging file is gone once the load is done");
            ran = tool(with(common, {"--accept-loss", "--backup", P(backups / "again.sql")}), userEnv);
            check_(ran.code == 0 && Has(ran.out, "nothing to do") && !fs::exists(backups / "again.sql"),
                   "mysql: a second run changes nothing (" + Exit(ran.code) + ")");
            ran = tool(with(common, {"--accept-loss", "--to", P(data_ / "x.sqlite")}), userEnv);
            check_(ran.code == 2, "mysql: --to with --config is a usage error (" + Exit(ran.code) + ")");
            std::vector<std::string> verify{"verify-import"};
            verify.insert(verify.end(), common.begin() + 1, common.end());
            ran = tool(verify, userEnv);
            check_(ran.code == 0 && Has(ran.out, "verified: the target holds the source's rows"),
                   "mysql: verify-import finds the source's rows in MariaDB, field by field (" + Exit(ran.code) + ": " +
                       Differs(ran.out) + ")");

            // the server, as the user setup made (no CREATE right): the carried password logs in as typed
            std::set<int> taken;
            const int tcp = FreePort(taken);
            const int ws = FreePort(taken);
            Server server(exe_, root_,
                          {{"VERITY_NETWORK_TCP_BIND", "127.0.0.1"},
                           {"VERITY_NETWORK_WS_BIND", "127.0.0.1"},
                           {"VERITY_NETWORK_TCP_PORT", std::to_string(tcp)},
                           {"VERITY_NETWORK_WS_PORT", std::to_string(ws)},
                           {"VERITY_DATABASE_BACKEND", "mysql"},
                           {"VERITY_DATABASE_MYSQL_HOST", host},
                           {"VERITY_DATABASE_MYSQL_PORT", port},
                           {"VERITY_DATABASE_MYSQL_DATABASE", database},
                           {"VERITY_DATABASE_MYSQL_USER", user},
                           {"VERITY_DB_PASSWORD_FILE", P(secret)},
                           {"VERITY_SECURITY_PASSWORD_HASH", "argon2id"}});
            Finally(
                [&] {
                    const bool up = server.WaitForListening();
                    std::string log;
                    if (!up) {
                        const auto& lines = server.log();
                        for (std::size_t i = lines.size() > 10 ? lines.size() - 10 : 0; i < lines.size(); ++i) {
                            log += "\n" + lines[i];
                        }
                    }
                    check_(up, "mysql: verity-server starts on the database as setup's user" +
                                   (up ? std::string() : ":" + log));
                    if (up) {
                        Session s = Session::Tcp("127.0.0.1", tcp);
                        s.Init();
                        const Json typed = account::Login(s, "alice", "Secret#1");
                        s.Close();
                        check_(CodeOf(typed) == LOGIN_OK,
                               "mysql: the carried password logs in as typed (" + Compact(typed) + ")");
                    }
                },
                [&] { server.Stop(); });

            if (container.empty()) {
                Checks::Line("SKIPPED: the dbtool flow's interrupted MariaDB load: needs VERITY_TEST_MYSQL_CONTAINER "
                             "(the container's name, for its mariadb client)");
                return;
            }
            // what a crash during the characters leaves: the run not done, the later rows not there
            ran = mariadb("UPDATE endl_import_runs SET phase = 'characters', last_ident = 1, finished = NULL; "
                          "DELETE FROM endl_characters WHERE ident > 1; DELETE FROM endl_banlist; "
                          "DELETE FROM endl_import_passwords;",
                          database);
            check_(ran.code == 0, "mysql: the target is set as an interrupted load leaves it (" + Strip(ran.err) + ")");
            ran = tool(with(common, {"--accept-loss", "--backup", P(backups / "waiting.sql")}), userEnv);
            check_(ran.code == 6 && Has(ran.out, "--resume"),
                   "mysql: an interrupted load is exit 6 and names --resume (" + Exit(ran.code) + ")");
            ran = tool(with(common, {"--accept-loss", "--resume", "--backup", P(backups / "resumed.sql")}), userEnv);
            check_(ran.code == 0 && Has(ran.out, "interrupted load is finished"),
                   "mysql: --resume finishes it (" + Exit(ran.code) + ": " +
                       (Strip(ran.err).empty() ? Strip(ran.out) : Strip(ran.err)) + ")");
            ran = tool(with(common, {"--accept-loss", "--backup", P(backups / "after.sql")}), userEnv);
            check_(ran.code == 0 && Has(ran.out, "nothing to do"),
                   "mysql: after it, the target holds the import (" + Exit(ran.code) + ")");
        },
        [&] {
            for (const fs::path& path : made) {
                Remove(path);
            }
            if (!container.empty()) {
                try {
                    mariadb("DROP DATABASE IF EXISTS `" + database + "`; DROP USER IF EXISTS '" + user + "'@'%';", {});
                } catch (const std::exception&) {
                    Checks::Line("note: drop the database " + database + " and the user " + user + " by hand");
                }
            } else {
                Checks::Line("note: drop the database " + database + " and the user " + user +
                             " by hand (no container named)");
            }
        });
}

void Flow::DumpFlow()
{
    const std::string container = Env("VERITY_TEST_MYSQL_CONTAINER");
    if (Env("VERITY_TEST_MYSQL").empty() || container.empty()) {
        Checks::Line("SKIPPED: the dbtool flow's mysqldump sources: needs VERITY_TEST_MYSQL and "
                     "VERITY_TEST_MYSQL_CONTAINER");
        return;
    }
    const std::string admin = Env("VERITY_TEST_MYSQL_USER", "root");
    const std::string pwd = Env("VERITY_TEST_MYSQL_PASSWORD");
    const std::string unique = RandomHex(4);
    const std::string eoservDb = "verity_dump_e" + unique;
    const std::string reoservDb = "verity_dump_r" + unique;
    std::map<std::string, fs::path> files;
    for (const char* name : {"eoserv.sdb", "eoserv.sql", "eoserv-latin1.sql", "reoserv.sdb", "reoserv.sql",
                             "headerless.sql", "salt.txt", "target.sqlite", "backup.sqlite"}) {
        files[name] = data_ / (std::string("dbtool_flow_dump_") + name);
    }
    for (const auto& [name, path] : files) {
        Remove(path);
    }
    auto mariadb = [&](const std::string& sql, const std::string& database) {
        std::vector<std::string> command{"docker",  "exec",    "-i", "-e", "MYSQL_PWD=" + pwd,
                                         container, "mariadb", "-u", admin};
        if (!database.empty()) {
            command.push_back(database);
        }
        ToolOptions options;
        options.input = sql;
        options.timeout = Seconds(120);
        return RunTool(command, options);
    };
    auto mysqldump = [&](const std::string& database, const std::string& charset, const fs::path& out) {
        std::vector<std::string> command{"docker",
                                         "exec",
                                         "-e",
                                         "MYSQL_PWD=" + pwd,
                                         container,
                                         "mariadb-dump",
                                         "-u",
                                         admin,
                                         "--default-character-set=" + charset};
        command.insert(command.end(), DumpOptions().begin(), DumpOptions().end());
        command.push_back(database);
        ToolOptions options;
        options.timeout = Seconds(120);
        const ToolRun ran = RunTool(command, options);
        tools::WriteFile(out, ran.out);
        return ran.code == 0 && Has(ran.out, "INSERT INTO");
    };
    auto checkRun = [&](std::vector<std::string> args) {
        args.insert(args.begin(), "import-eoserv");
        args.insert(args.end(), {"--check", "--report", "json"});
        ToolOptions options;
        options.timeout = Seconds(300);
        return Tool(args, options);
    };
    const std::string options = Joined(DumpOptions(), " ");
    Finally(
        [&] {
            ToolRun ran = Tool({"setup", "--sqlite", P(files["target.sqlite"])});
            check_(ran.code == 0 && EndsWith(Strip(ran.out), "exit 0"),
                   "dump: setup makes the target, and says exit 0 last (" + Tail(Strip(ran.out), 40) + ")");
            // EOSERV 0.7.0 in latin1 tables, as EOSERV's install.sql makes them, with the synthetic rows
            importsource::Build(repo_, files["eoserv.sdb"]);
            WriteSalt(files["salt.txt"]);
            std::vector<std::string> inserts{"SET NAMES utf8mb4;"};
            {
                Database db(files["eoserv.sdb"], Database::Mode::ReadWrite);
                // Only rows a MySQL EOSERV can hold, in both sources: MySQL makes every PRIMARY KEY column NOT NULL,
                // so a ban's missing ip, hdid or username is 0 or '' (which the import reads as "none", the same as
                // NULL), and `expires` is a signed 32-bit INTEGER.
                db.Script("UPDATE bans SET ip = 0 WHERE ip IS NULL; UPDATE bans SET hdid = 0 WHERE hdid IS NULL;"
                          "UPDATE bans SET username = '' WHERE username IS NULL;"
                          "UPDATE bans SET expires = 2147483647 WHERE expires > 2147483647;");
                for (const Row& table : db.Rows("SELECT name FROM sqlite_master WHERE type = 'table' ORDER BY rowid")) {
                    const std::string name = table.cells[0].bytes;
                    const std::vector<std::string> columns = db.Columns(name);
                    std::vector<std::string> quoted;
                    quoted.reserve(columns.size());
                    for (const std::string& column : columns) {
                        quoted.push_back("`" + column + "`");
                    }
                    for (const Row& row : db.Rows("SELECT * FROM `" + name + "`")) {
                        std::vector<std::string> values;
                        values.reserve(row.cells.size());
                        for (const Cell& cell : row.cells) {
                            values.push_back(importsource::Literal(cell));
                        }
                        inserts.push_back("INSERT INTO `" + name + "` (" + Joined(quoted, ", ") + ") VALUES (" +
                                          Joined(values, ", ") + ");");
                    }
                }
            }
            bool made = mariadb("CREATE DATABASE `" + eoservDb + "` CHARACTER SET latin1;", {}).code == 0;
            made = made && mariadb(tools::ReadFile(Fixtures() / "eoserv-install.sql"), eoservDb).code == 0;
            ToolRun loaded = mariadb(Joined(inserts, "\n"), eoservDb);
            check_(made && loaded.code == 0,
                   "dump: EOSERV's install.sql and the synthetic rows load into MariaDB (" + Strip(loaded.err) + ")");
            const std::vector<std::string> salt{"--salt-file", P(files["salt.txt"]), "--to", P(files["target.sqlite"])};
            auto withSalt = [&](std::vector<std::string> args) {
                args.insert(args.end(), salt.begin(), salt.end());
                return args;
            };
            Json direct = ReportOf(checkRun(withSalt({"--from", "sqlite:" + P(files["eoserv.sdb"])})));
            for (const auto& [charset, out] : {std::pair{std::string("utf8mb4"), files["eoserv.sql"]},
                                               std::pair{std::string("latin1"), files["eoserv-latin1.sql"]}}) {
                std::string what = "dump: mariadb-dump --default-character-set=";
                what.append(charset).append(" ").append(options).append(" dumps the EOSERV database");
                check_(mysqldump(eoservDb, charset, out), what);
                const Json read = ReportOf(checkRun(withSalt({"--from", "dump:" + P(out)})));
                check_(!Empty(direct) && Same(ComparableOf(read), ComparableOf(direct)),
                       "dump: the EOSERV " + charset + " dump reads as the same rows as its SQLite source (" +
                           Difference(read, direct) + ")");
            }

            // REOSERV: its MySQL migrations in utf8mb4 tables, against its SQLite migrations, with the same rows
            const std::string unique0003 = tools::ReadFile(Fixtures() / "reoserv-0003-unique-character-name.sql");
            {
                Database db(files["reoserv.sdb"], Database::Mode::Create);
                db.Script(tools::ReadFile(Fixtures() / "reoserv-0001-bootstrap.sqlite.sql") + unique0003 +
                          kReoservRows);
            }
            const ToolRun created = mariadb("CREATE DATABASE `" + reoservDb + "` CHARACTER SET utf8mb4;", {});
            loaded = mariadb("SET NAMES utf8mb4;\n" + tools::ReadFile(Fixtures() / "reoserv-0001-bootstrap.mysql.sql") +
                                 unique0003 + kReoservRows,
                             reoservDb);
            check_(created.code == 0 && loaded.code == 0,
                   "dump: REOSERV's MySQL migrations and the rows load into MariaDB (" + Strip(loaded.err) + ")");
            check_(mysqldump(reoservDb, "utf8mb4", files["reoserv.sql"]),
                   "dump: mariadb-dump --default-character-set=utf8mb4 " + options + " dumps the REOSERV database");
            const std::vector<std::string> target{"--to", P(files["target.sqlite"])};
            auto withTarget = [&](std::vector<std::string> args) {
                args.insert(args.end(), target.begin(), target.end());
                return args;
            };
            direct = ReportOf(checkRun(withTarget({"--from", "sqlite:" + P(files["reoserv.sdb"])})));
            const Json read = ReportOf(checkRun(withTarget({"--from", "dump:" + P(files["reoserv.sql"])})));
            check_(!Empty(direct) && Same(ComparableOf(read), ComparableOf(direct)) &&
                       MemberOf(MemberOf(direct, "source"), "kind").text == "reoserv",
                   "dump: the REOSERV dump reads as the same rows as its SQLite source (" + Difference(read, direct) +
                       ")");
            // the same dump without its SET NAMES header is refused before anything is written
            std::string headerless;
            for (const std::string& line : Lines(tools::ReadFile(files["reoserv.sql"]))) {
                if (!Has(line, "SET NAMES")) {
                    headerless += line + "\n";
                }
            }
            tools::WriteFile(files["headerless.sql"], headerless);
            const std::string before = tools::ReadFile(files["target.sqlite"]);
            ran = checkRun(withTarget({"--from", "dump:" + P(files["headerless.sql"])}));
            check_(ran.code == 2 && Has(ran.err, "has no character-set header (SET NAMES)") &&
                       Has(ran.err, "mysqldump --single-transaction --default-character-set=utf8mb4") &&
                       tools::ReadFile(files["target.sqlite"]) == before,
                   "dump: without its SET NAMES header it is exit 2 and says how to remake it (" + Exit(ran.code) +
                       ")");
            // and imports: Windows-1252 text, the carried password, every loss accepted, its boards into a new folder
            const fs::path boards = data_ / "dbtool_flow_dump_new" / "pub" / "dbb001.ebf";
            Remove(boards.parent_path().parent_path());
            fs::create_directories(boards.parent_path());
            ToolOptions slow;
            slow.timeout = Seconds(300);
            ran = Tool(
                withTarget({"import-eoserv", "--from", "dump:" + P(files["reoserv.sql"]), "--backup",
                            P(files["backup.sqlite"]), "--accept-loss", "--report", "json", "--boards-to", P(boards)}),
                slow);
            // (the order of --to among the options does not matter to the tool)
            const std::string written = fs::exists(boards) ? tools::ReadFile(boards) : std::string();
            Remove(boards.parent_path().parent_path());
            check_(written == Ebf({{1, {{"hero", "hello", "world"}}}}),
                   "dump: --boards-to writes REOSERV's board post as the original's pub/dbb001.ebf (" + Hex(written) +
                       ")");
            const Json report = ReportOf(ran);
            std::vector<const Json*> losses;
            if (const Json* issues = report.find("issues")) {
                for (const Json& issue : issues->items) {
                    if (MemberOf(issue, "severity").text == "loss") {
                        losses.push_back(&issue);
                    }
                }
            }
            const bool allAccepted = std::all_of(losses.begin(), losses.end(), [](const Json* issue) {
                const Json accepted = MemberOf(*issue, "accepted");
                return accepted.kind == Json::Kind::Bool && accepted.boolean &&
                       issue->find("accepted_entry") == nullptr;
            });
            check_(ran.code == 0 && MemberOf(report, "result").text == "accepted" && !losses.empty() && allAccepted,
                   "dump: --accept-loss imports it, result accepted, each loss accepted (" + Exit(ran.code) + ")");
            for (const std::string& given : {"dump:" + P(files["reoserv.sql"]), "sqlite:" + P(files["reoserv.sdb"])}) {
                ran = Tool(withTarget({"verify-import", "--from", given}), slow);
                check_(ran.code == 0 && Has(ran.out, "verified:"),
                       "dump: verify-import from the REOSERV " + given.substr(0, given.find(':')) +
                           " finds every row it gives (" + Exit(ran.code) + ": " + Differs(ran.out) + ")");
            }
            const auto names = Query(files["target.sqlite"],
                                     "SELECT CAST(realname AS BLOB), CAST(location AS BLOB) FROM endl_accounts "
                                     "WHERE ident = 1");
            const std::string realname = names.empty() ? std::string() : names[0].cells[0].bytes;
            const std::string location = names.empty() ? std::string() : names[0].cells[1].bytes;
            std::vector<std::string> carried;
            for (const Row& row : Query(files["target.sqlite"], "SELECT scheme, salt FROM endl_import_passwords")) {
                carried.push_back(row.cells[0].bytes + " " + row.cells[1].bytes);
            }
            check_(realname == "zo\xEB smith" && location == "na\xEFve \x80 ?",
                   "dump: UTF-8 text is the client's Windows-1252 (" + Hex(realname) + ", " + Hex(location) + ")");
            check_(carried == std::vector<std::string>{"reoserv-argon2id alice"},
                   "dump: alice's password is carried (" + Joined(carried, ", ") + ")");
        },
        [&] {
            for (const auto& [name, path] : files) {
                Remove(path);
            }
            try {
                mariadb("DROP DATABASE IF EXISTS `" + eoservDb + "`; DROP DATABASE IF EXISTS `" + reoservDb + "`;", {});
            } catch (const std::exception&) {
                Checks::Line("note: drop the databases " + eoservDb + " and " + reoservDb + " by hand");
            }
        });
}

void Flow::CsvFlow()
{
    const fs::path source = data_ / "dbtool_flow_csv_etheos.sdb";
    const fs::path folder = data_ / "dbtool_flow_csv";
    const fs::path exported = data_ / "dbtool_flow_csv_pwsh";
    const fs::path salt = data_ / "dbtool_flow_csv_salt.txt";
    const fs::path target = data_ / "dbtool_flow_csv_target.sqlite";
    const fs::path script = data_ / "dbtool_flow_export_csv.ps1";
    const fs::path empty = data_ / "dbtool_flow_csv_empty.sqlite"; // a target with no rows, for --check
    const fs::path backup = data_ / "dbtool_flow_csv_backup.sqlite";
    const fs::path probe = data_ / "dbtool_flow_csv_probe.json";
    const std::vector<fs::path> made{source, salt, target, empty, script, backup, probe, folder, exported};
    for (const fs::path& path : made) {
        Remove(path);
    }
    Finally(
        [&] {
            importsource::Build(repo_, source, "etheos-0.7.1");
            importsource::CsvFolder(repo_, folder, "etheos-0.7.1");
            WriteSalt(salt);
            for (const fs::path& path : {target, empty}) {
                const ToolRun tool = Tool({"setup", "--sqlite", P(path)});
                check_(tool.code == 0, "csv: setup makes " + Utf8(path.filename()) + " (" + Exit(tool.code) + ")");
            }
            auto report = [&](const std::string& given) {
                return ReportOf(Tool({"import-eoserv", "--from", given, "--salt-file", P(salt), "--to", P(empty),
                                      "--check", "--report", "json"}));
            };
            const Json direct = report("sqlite:" + P(source));
            Json read = report("csv:" + P(folder));
            check_(MemberOf(MemberOf(read, "source"), "engine").text == "csv" && Difference(read, direct) == "same" &&
                       MemberOf(MemberOf(direct, "source"), "kind").text == "etheos",
                   "csv: the folder's --check report is the SQLite file's (" + Difference(read, direct) + ")");
            ToolRun tool = Tool({"import-eoserv", "--from", "csv:" + P(folder), "--salt-file", P(salt), "--to",
                                 P(target), "--accept-loss", "--backup", P(backup)});
            check_(tool.code == 0, "csv: the folder imports (" + Exit(tool.code) + ": " + Tail(tool.out, 200) + ")");
            tool = Tool({"verify-import", "--from", "sqlite:" + P(source), "--salt-file", P(salt), "--to", P(target)});
            check_(tool.code == 0 && Has(tool.out, "verified"),
                   "csv: verify-import from the SQLite file finds the folder's import (" + Exit(tool.code) + ")");
            tool = Tool({"import-eoserv", "--from", "csv:" + P(data_ / "dbtool_flow_csv_none"), "--salt-file", P(salt),
                         "--to", P(target), "--check"});
            check_(tool.code == 5, "csv: a folder that is not there is exit 5 (" + Exit(tool.code) + ")");

            const std::optional<fs::path> pwsh = tools::FindProgram("pwsh", tools::CurrentEnvironment());
            if (!pwsh) {
                Checks::Line("SKIPPED: csv: the Export-Csv folder needs PowerShell 7 (pwsh)");
                return;
            }
            tools::WriteFile(script, kExportCsv);
            fs::create_directories(exported);
            std::vector<std::string> tables;
            {
                Database db(source, Database::Mode::ReadOnly);
                for (const Row& row : db.Rows("SELECT name FROM sqlite_master WHERE type = 'table'")) {
                    tables.push_back(row.cells[0].bytes);
                }
                for (const std::string& table : tables) {
                    Json rows = Json::Array();
                    for (const Row& row : db.Rows("SELECT * FROM `" + table + "`")) {
                        Json object = Json::Object();
                        for (std::size_t i = 0; i < row.cells.size(); ++i) {
                            object.set(row.names[i], JsonOf(row.cells[i]));
                        }
                        rows.push(std::move(object));
                    }
                    tools::WriteFile(exported / PathOf(table + ".json"), tools::WriteJson(rows));
                }
            }
            auto exportCsv = [&](const fs::path& json, const fs::path& csv) {
                ToolOptions options;
                options.timeout = Seconds(120);
                return RunTool({Utf8(*pwsh), "-NoProfile", "-NonInteractive", "-File", P(script), P(json), P(csv)},
                               options);
            };
            for (const std::string& table : tables) {
                const fs::path json = exported / PathOf(table + ".json");
                const ToolRun ran = exportCsv(json, exported / PathOf(table + ".csv"));
                Remove(json);
                check_(ran.code == 0,
                       "csv: Export-Csv writes " + table + " (" + Exit(ran.code) + ": " + Tail(ran.err, 200) + ")");
            }
            read = report("csv:" + P(exported));
            check_(Difference(read, direct) == "same",
                   "csv: Export-Csv's folder reads as the SQLite file's rows (" + Difference(read, direct) + ")");
            // a negative number (etheos's columns are INTEGER, CHAR and VARCHAR only) keeps its ASCII minus
            tools::WriteFile(probe, R"([{"x": -5, "y": 1234567}])");
            const fs::path probed = exported / "probe.csv";
            const ToolRun ran = exportCsv(probe, probed);
            std::string written = fs::exists(probed) ? tools::ReadFile(probed) : std::string();
            std::string lf;
            for (std::size_t i = 0; i < written.size(); ++i) {
                if (!(written[i] == '\r' && i + 1 < written.size() && written[i + 1] == '\n')) {
                    lf += written[i];
                }
            }
            check_(ran.code == 0 && lf == "\xEF\xBB\xBFx,y\n-5,1234567\n",
                   "csv: under the invariant culture a number is written as SQL Server gives it (" + Hex(written) +
                       ")");
        },
        [&] {
            for (const fs::path& path : made) {
                Remove(path);
            }
        });
}

int Flow::Run()
{
    const fs::path src = data_ / "dbtool_flow_src.sqlite";
    const fs::path dump = data_ / "dbtool_flow_src.sql";
    const fs::path dst = data_ / "dbtool_flow_dst.sqlite";
    const fs::path plainDump = data_ / "dbtool_flow_plain.sql";
    const fs::path plain = data_ / "dbtool_flow_plain.sqlite";
    const fs::path old = data_ / "dbtool_flow_old.sqlite";
    const fs::path oldDump = data_ / "dbtool_flow_old.sql";
    const fs::path oldIn = data_ / "dbtool_flow_oldin.sqlite";
    const std::vector<fs::path> made{src, dump, dst, plainDump, plain, old, oldDump, oldIn};
    for (const fs::path& path : made) {
        Remove(path);
    }
    if (!fs::is_directory(Fixtures())) {
        throw FlowError("no tests/fixtures/import/db here: run from the repository's root");
    }
    Finally(
        [&] {
            const ToolRun tool = Tool({"init", P(src)});
            if (tool.code != 0) {
                throw FlowError("dbtool init: " + tool.err);
            }
            MakeAccounts(src, {{"legacy", "dbleg"}, {"argon2id", "dbhash"}});
            std::vector<std::string> shown;
            std::vector<Cell> hashes;
            for (const std::vector<Cell>& row : Accounts(src)) {
                hashes.push_back(row.back());
                shown.push_back(row.back().type == Cell::Type::Null ? "none" : row.back().bytes.substr(0, 10));
            }
            const std::vector<std::string> columns = Columns(src);
            check_(!columns.empty() && columns.back() == "password_hash" && hashes.size() >= 2 &&
                       hashes[0].type == Cell::Type::Null && hashes[1].bytes.rfind("$argon2id", 0) == 0,
                   "the source holds a legacy row with no hash and an argon2id one (" + Joined(shown, ", ") + ")");
            Tool({"export", P(src), P(dump)});
            check_(Has(tools::ReadFile(dump), "`password_hash`"), "the export names password_hash");
            RoundTrip("init's database", src, dump, dst, true, dump);

            // mysqldump's own form: INSERT INTO `t` VALUES (...), no column list
            tools::WriteFile(plainDump, std::regex_replace(tools::ReadFile(dump),
                                                           std::regex("(INSERT INTO `[^`]+`) \\([^)]*\\)"), "$1"));
            RoundTrip("without column lists", src, plainDump, plain, true, dump);

            // a 1.0.0 database: no password_hash column
            Tool({"init", P(old)});
            {
                Database db(old, Database::Mode::ReadWrite);
                db.Script("ALTER TABLE endl_accounts DROP COLUMN password_hash");
            }
            MakeAccounts(old, {{"legacy", "dbold"}});
            Tool({"export", P(old), P(oldDump)});
            check_(!Has(tools::ReadFile(oldDump), "password_hash"), "a 1.0.0 database's dump has no password_hash");
            RoundTrip("a 1.0.0 dump", old, oldDump, oldIn, false, oldDump);
            ResumeTokens();
            ImportEoserv();
            MysqlFlow();
            DumpFlow();
            CsvFlow();
        },
        [&] {
            for (const fs::path& path : made) {
                Remove(path);
            }
        });
    const std::size_t failed = check_.failures().size();
    Checks::Line("dbtool flow: " + (failed == 0 ? std::string("OK") : std::to_string(failed) + " check(s) failed"));
    return failed == 0 ? 0 : 1;
}

std::string Usage()
{
    return "usage: verity-flow dbtool --exe EXE --dbtool DBTOOL --root ROOT   (run from the repository's root)\n";
}

} // namespace

int DbtoolFlow(const std::vector<std::string>& args)
{
    const Arguments a(args, {"--exe", "--dbtool", "--root"}, {});
    if (a.help) {
        Checks::Line(Usage().substr(0, Usage().size() - 1));
        return 0;
    }
    Flow flow(a.RequiredPath("--exe"), a.RequiredPath("--dbtool"), a.RequiredPath("--root"));
    return flow.Run();
}

} // namespace verity::flows::dbtool
