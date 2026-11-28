#include "DbtoolFlow.h"

#include "AccountFlow.h"
#include "EoClient.h"
#include "Flow.h"
#include "Play.h"
#include "Server.h"
#include "Sqlite.h"

#include "verity/tools/Json.h"
#include "verity/tools/Process.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <regex>
#include <utility>

namespace verity::flows::dbtool {

namespace fs = std::filesystem;

namespace {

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

Json MemberOf(const Json& value, const std::string& name)
{
    const Json* member = value.find(name);
    return member != nullptr ? *member : Json::Null();
}

class Flow {
public:
    Flow(fs::path exe, fs::path dbtool, fs::path root)
        : exe_(std::move(exe)), dbtool_(std::move(dbtool)), root_(std::move(root)), data_(root_ / "data")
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

    fs::path exe_;
    fs::path dbtool_;
    fs::path root_;
    fs::path data_;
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
                check_(CodeOf(MemberOf(made, "create")) == ACCOUNT_CREATED,
                       scheme + ": the server creates account " + name + " (" + Compact(made) + ")");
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
    return "usage: verity-flow dbtool --exe EXE --dbtool DBTOOL --root ROOT\n";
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
