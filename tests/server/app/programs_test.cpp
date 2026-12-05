// The two programs' own start-up work, run as processes on temporary folders: no server folder, game data, network or
// port.
//
// 1. verity-dbtool (CHANGELOG 1.1.0 and 1.0.1): init makes the database's folder and the password_hash column; a dump
//    with a legacy account (no hash) and an argon2id one imports, verifies and exports to a dump that imports to the
//    same rows, in our form and in mysqldump's (no column lists); a dump with resume-token rows imports them, and an
//    export leaves endl_resume_tokens out; every command, run to success and to failure, ends with "exit N".
// 2. verity-server (CHANGELOG 1.0.1): a server folder without logs/ gets one before the settings are read. The run
//    turns both listeners off, which the settings refuse (exit code 2, "nothing to listen on"), so the server stops
//    before it opens a port; a file named logs stops it with its own message.
//
// The live flows (verity-flow dbtool and folder, in verity-check --root) do the same with accounts and a token a
// running server made, and a server that starts and listens.
#include "Flow.h"
#include "Sqlite.h"

#include "verity/tools/Process.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace {

namespace fs = std::filesystem;
using verity::flows::Cell;
using verity::flows::Database;
using verity::flows::PathOf;
using verity::flows::Row;
using verity::flows::ToolRun;
using verity::flows::Utf8;

const fs::path& DbtoolProgram()
{
    static const fs::path path = PathOf(VERITY_DBTOOL_PROGRAM);
    return path;
}

const fs::path& ServerProgram()
{
    static const fs::path path = PathOf(VERITY_SERVER_PROGRAM);
    return path;
}

const fs::path& FlowProgram()
{
    static const fs::path path = PathOf(VERITY_FLOW_PROGRAM);
    return path;
}

const fs::path& RepoRoot()
{
    static const fs::path path = PathOf(VERITY_SOURCE_DIR);
    return path;
}

constexpr const char* kArgon2Hash =
    "$argon2id$v=19$m=19456,t=2,p=1$c2FsdHNhbHRzYWx0$aGFzaGhhc2hoYXNoaGFzaGhhc2hoYXNoaGFzaGhhc2g";

// A value of a dump's INSERT: NULL, a number, or text.
using Literal = std::variant<std::monostate, long long, std::string>;

const std::vector<std::string>& TokenColumns()
{
    static const std::vector<std::string> columns = {"token_hash", "ident_account", "ident_character", "issued",
                                                     "expires"};
    return columns;
}

const std::vector<std::vector<Literal>>& Tokens()
{
    static const std::vector<std::vector<Literal>> tokens = {
        {std::string(64, 'a'), 2LL, 5LL, 1700000000LL, 1700000300LL},
        {std::string(64, 'b'), 1LL, 3LL, 1700000010LL, std::monostate{}},
    };
    return tokens;
}

std::string Text(const Literal& value)
{
    if (std::holds_alternative<std::monostate>(value)) {
        return "NULL";
    }
    if (const auto* number = std::get_if<long long>(&value)) {
        return std::to_string(*number);
    }
    return "'" + std::get<std::string>(value) + "'";
}

std::string Insert(const std::string& table, const std::vector<std::string>& names, const std::vector<Literal>& values,
                   bool withColumns)
{
    std::string text = "INSERT INTO `" + table + "`";
    if (withColumns) {
        text += " (";
        for (std::size_t i = 0; i < names.size(); ++i) {
            text += (i > 0 ? ",`" : "`") + names[i] + "`";
        }
        text += ')';
    }
    text += " VALUES (";
    for (std::size_t i = 0; i < values.size(); ++i) {
        text += (i > 0 ? "," : "") + Text(values[i]);
    }
    return text + ");\n";
}

// The dump without its first line, which names the database it came from.
std::string Body(const fs::path& dump)
{
    const std::string bytes = verity::tools::ReadFile(dump);
    const std::size_t end = bytes.find('\n');
    return end == std::string::npos ? std::string() : bytes.substr(end + 1);
}

bool Contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

std::string LastLine(const std::string& text)
{
    const std::vector<std::string> lines = verity::tools::SplitLines(text);
    return lines.empty() ? std::string() : lines.back();
}

std::vector<Row> Rows(const fs::path& db, const std::string& table)
{
    Database database(db, Database::Mode::ReadOnly);
    return database.Rows("SELECT * FROM " + table + " ORDER BY rowid");
}

std::vector<std::string> Columns(const fs::path& db, const std::string& table)
{
    Database database(db, Database::Mode::ReadOnly);
    return database.Columns(table);
}

bool HasTable(const fs::path& db, const std::string& table)
{
    Database database(db, Database::Mode::ReadOnly);
    return !database.Rows("SELECT 1 FROM sqlite_master WHERE name = ?", {table}).empty();
}

// A cell as the dump wrote it: NULL, the integer, or the text with a CHAR column's padding left in.
Literal Stored(const Cell& cell)
{
    switch (cell.type) {
    case Cell::Type::Null:
        return std::monostate{};
    case Cell::Type::Integer:
        return cell.integer;
    default:
        return cell.bytes;
    }
}

std::string WithoutTrailingSpaces(std::string text)
{
    while (!text.empty() && text.back() == ' ') {
        text.pop_back();
    }
    return text;
}

// A run at Idle priority, in `folder` (empty: this process's), with `env` (null: this process's).
ToolRun RunProgram(const std::vector<std::string>& args, const verity::tools::Environment* env = nullptr,
                   const fs::path& folder = {})
{
    verity::flows::ToolOptions options;
    options.environment = env;
    options.folder = folder;
    options.timeout = verity::flows::Seconds(120);
    return verity::flows::RunTool(args, options);
}

class Dbtool : public ::testing::Test {
protected:
    void SetUp() override { folder_ = verity::flows::TemporaryFolder("verity_dbtool_"); }
    void TearDown() override { verity::flows::Remove(folder_); }

    ToolRun Tool(const std::vector<std::string>& args, const verity::tools::Environment* env = nullptr) const
    {
        std::vector<std::string> command{Utf8(DbtoolProgram())};
        command.insert(command.end(), args.begin(), args.end());
        return RunProgram(command, env);
    }

    // A success: the run, or a failed assertion naming the command and what it wrote.
    ToolRun Ok(const std::vector<std::string>& args) const
    {
        ToolRun done = Tool(args);
        std::string shown;
        for (const std::string& arg : args) {
            shown += " " + arg;
        }
        EXPECT_EQ(done.code, 0) << "verity-dbtool" << shown << ": " << (done.err.empty() ? done.out : done.err);
        return done;
    }

    // A dump with a legacy account (no hash) and an argon2id one, its columns those of init's endl_accounts.
    fs::path AccountsDump(bool withColumns = true) const
    {
        const fs::path made = folder_ / "columns.sqlite";
        if (!fs::exists(made)) {
            Ok({"init", Utf8(made)});
        }
        const std::vector<std::string> names = Columns(made, "endl_accounts");
        std::string text = "-- a dump\n";
        for (const auto& [ident, account, hashed] :
             {std::tuple<long long, std::string, Literal>{1, "legacy", std::monostate{}},
              std::tuple<long long, std::string, Literal>{2, "hashed", std::string(kArgon2Hash)}}) {
            const std::map<std::string, Literal> values{
                {"ident", ident},
                {"account", account},
                {"password", std::string()},
                {"realname", std::string("Real Name")},
                {"location", std::string("Here")},
                {"email", account + "@example.org"},
                {"type", std::string()},
                {"signup", std::monostate{}},
                {"lastvisit", std::monostate{}},
                {"serial_c", std::monostate{}},
                {"serial_h", std::monostate{}},
                {"ipaddress", std::string("127.0.0.1")},
                {"banned", 0LL},
                {"password_hash", hashed},
            };
            std::vector<Literal> row;
            row.reserve(names.size());
            for (const std::string& name : names) {
                row.push_back(values.at(name));
            }
            text += Insert("endl_accounts", names, row, withColumns);
        }
        const fs::path dump = folder_ / (withColumns ? "accounts.sql" : "accounts-plain.sql");
        verity::tools::WriteFile(dump, text);
        return dump;
    }

    fs::path folder_;
};

fs::path WithSuffix(fs::path path, const std::string& suffix)
{
    return path.replace_extension(suffix);
}

// A path the system's code page cannot spell (Cyrillic and CJK under Windows-1252) reaches the program as typed: its
// arguments, its files and SQLite's all take UTF-8 (the program runs with UTF-8 as its code page on Windows).
TEST_F(Dbtool, AFolderOutsideTheCodePage)
{
    const fs::path far = folder_ / fs::path(u8"Сервер 中");
    const fs::path db = far / "endless_db.sqlite";
    Ok({"init", Utf8(db)});
    ASSERT_TRUE(fs::is_regular_file(db));
    const fs::path dump = far / "dump.sql";
    Ok({"export", Utf8(db), Utf8(dump)});
    EXPECT_TRUE(fs::is_regular_file(dump));
}

TEST_F(Dbtool, InitMakesTheDatabasesFolderAndTheHashColumn)
{
    const fs::path db = folder_ / "data" / "endless_db.sqlite";
    Ok({"init", Utf8(db)});
    ASSERT_TRUE(fs::is_regular_file(db));
    EXPECT_EQ(Columns(db, "endl_accounts").back(), "password_hash");
}

TEST_F(Dbtool, TheAccountsRoundTripWithAndWithoutAHash)
{
    for (const bool withColumns : {true, false}) {
        SCOPED_TRACE(withColumns ? "ours" : "mysqldump's");
        const fs::path dump = AccountsDump(withColumns);
        const fs::path db = WithSuffix(dump, ".sqlite");
        Ok({"import", Utf8(dump), Utf8(db)});
        EXPECT_TRUE(Contains(Ok({"verify", Utf8(dump), Utf8(db)}).out, "verify: OK"));
        const std::vector<Row> got = Rows(db, "endl_accounts");
        std::vector<std::tuple<Literal, std::string, Literal>> seen;
        seen.reserve(got.size());
        for (const Row& row : got) {
            seen.emplace_back(Stored(row.cells.front()), WithoutTrailingSpaces(row.cells.at(1).bytes),
                              Stored(row.cells.back()));
        }
        EXPECT_EQ(seen, (std::vector<std::tuple<Literal, std::string, Literal>>{
                            {1LL, "legacy", std::monostate{}}, {2LL, "hashed", std::string(kArgon2Hash)}}));
        const fs::path exported = WithSuffix(dump, ".export.sql");
        Ok({"export", Utf8(db), Utf8(exported)});
        EXPECT_TRUE(Contains(verity::tools::ReadFile(exported), "`password_hash`"));
        const fs::path again = WithSuffix(dump, ".again.sqlite");
        Ok({"import", Utf8(exported), Utf8(again)});
        EXPECT_TRUE(Contains(Ok({"verify", Utf8(exported), Utf8(again)}).out, "verify: OK"));
        EXPECT_EQ(Rows(again, "endl_accounts"), got);
        const fs::path twice = WithSuffix(dump, ".twice.sql");
        Ok({"export", Utf8(again), Utf8(twice)});
        EXPECT_EQ(Body(twice), Body(exported));
    }
}

// A dump need not list a table's rows in key order (an operator's mysqldump of endless_db had 65518 rows out of
// ident order, and verify said every one of them differed): verify matches rows by primary key, and still names a
// changed row and a row on one side only.
TEST_F(Dbtool, VerifyMatchesRowsByPrimaryKeyInAnyOrder)
{
    const std::string ordered = verity::tools::ReadFile(AccountsDump());
    std::vector<std::string> inserts;
    std::string head;
    for (std::size_t at = 0; at < ordered.size();) {
        const std::size_t end = std::min(ordered.find('\n', at), ordered.size());
        const std::string line = ordered.substr(at, end - at + 1);
        if (line.rfind("INSERT", 0) == 0) {
            inserts.push_back(line);
        } else {
            head += line;
        }
        at = end + 1;
    }
    ASSERT_EQ(inserts.size(), 2U);
    const fs::path dump = folder_ / "out-of-order.sql";
    verity::tools::WriteFile(dump, head + inserts[1] + inserts[0]);
    const fs::path db = folder_ / "out-of-order.sqlite";
    Ok({"import", Utf8(dump), Utf8(db)});
    const ToolRun same = Ok({"verify", Utf8(dump), Utf8(db)});
    EXPECT_TRUE(Contains(same.out, "verify: OK")) << same.out;
    EXPECT_TRUE(Contains(same.out, "dump 2, database 2, equal 2")) << same.out;
    {
        Database database(db, Database::Mode::ReadWrite);
        database.PassMysqlFunctionsThrough();
        database.Script("UPDATE endl_accounts SET realname = 'Someone Else' WHERE ident = 2;"
                        "CREATE TEMP TABLE extra AS SELECT * FROM endl_accounts WHERE ident = 1;"
                        "UPDATE extra SET ident = 7, account = 'extra';"
                        "INSERT INTO endl_accounts SELECT * FROM extra;");
    }
    const ToolRun changed = Tool({"verify", Utf8(dump), Utf8(db)});
    EXPECT_EQ(changed.code, 1) << changed.out;
    EXPECT_TRUE(Contains(changed.out, "endl_accounts row ident 2 differs")) << changed.out;
    EXPECT_TRUE(Contains(changed.out, "endl_accounts row ident 7 is not in the dump")) << changed.out;
    EXPECT_FALSE(Contains(changed.out, "ident 1 ")) << changed.out;
    EXPECT_TRUE(Contains(changed.out, "verify: 2 rows differ")) << changed.out;
}

TEST_F(Dbtool, TheResumeTokensImportAndTheExportLeavesThemOut)
{
    const fs::path accounts = AccountsDump();
    for (const bool withColumns : {true, false}) {
        SCOPED_TRACE(withColumns ? "1.0.0's export" : "mysqldump's");
        const fs::path dump = folder_ / ("tokens-" + std::to_string(withColumns ? 1 : 0) + ".sql");
        std::string text = verity::tools::ReadFile(accounts);
        for (const auto& token : Tokens()) {
            text += Insert("endl_resume_tokens", TokenColumns(), token, withColumns);
        }
        verity::tools::WriteFile(dump, text);
        const fs::path db = WithSuffix(dump, ".sqlite");
        Ok({"import", Utf8(dump), Utf8(db)});
        EXPECT_TRUE(Contains(Ok({"verify", Utf8(dump), Utf8(db)}).out, "verify: OK"));
        EXPECT_EQ(Columns(db, "endl_resume_tokens"), TokenColumns());
        std::vector<std::vector<Literal>> rows;
        for (const Row& row : Rows(db, "endl_resume_tokens")) {
            std::vector<Literal> values;
            values.reserve(row.cells.size());
            for (const Cell& cell : row.cells) {
                values.push_back(Stored(cell));
            }
            rows.push_back(std::move(values));
        }
        EXPECT_EQ(rows, Tokens());
        const fs::path exported = WithSuffix(dump, ".export.sql");
        Ok({"export", Utf8(db), Utf8(exported)});
        EXPECT_FALSE(Contains(verity::tools::ReadFile(exported), "endl_resume_tokens"));
        EXPECT_TRUE(Contains(verity::tools::ReadFile(exported), "`endl_accounts`"));
    }
}

// Each command, run to success and to failure, ends with "exit N": the last line of stdout, or of stderr when
// import-eoserv --report json keeps stdout for the report. Only --version prints nothing more.
TEST_F(Dbtool, EveryCommandEndsWithItsExitCode)
{
    const fs::path db = folder_ / "data" / "endless_db.sqlite";
    const fs::path target = folder_ / "target.sqlite";
    const fs::path source = folder_ / "eoserv.sdb";
    const fs::path salt = folder_ / "salt.txt";
    const fs::path dump = AccountsDump();
    const fs::path password = folder_ / "password.txt";
    const ToolRun made = RunProgram(
        {Utf8(FlowProgram()), "import-source", "--out", Utf8(folder_ / "source"), "--schema", "eoserv-0.7.0"}, nullptr,
        RepoRoot());
    ASSERT_EQ(made.code, 0) << made.out << made.err;
    fs::rename(folder_ / "source" / "eoserv-0.7.0.sdb", source);
    fs::rename(folder_ / "source" / "salt.txt", salt);
    verity::tools::WriteFile(password, "NewSecret#9\n");
    const std::string missing = Utf8(folder_ / "missing" / "none.sqlite");
    const auto in = [&](const char* name) { return Utf8(folder_ / name); };
    const std::vector<std::string> eoserv{"--from",    "sqlite:" + Utf8(source), "--salt-file", Utf8(salt), "--to",
                                          Utf8(target)};
    const auto with = [&](std::vector<std::string> head, const std::vector<std::string>& tail) {
        head.insert(head.end(), tail.begin(), tail.end());
        return head;
    };
    // in order: each success leaves what the next one needs
    const std::vector<std::vector<std::string>> runs{
        {"init", Utf8(db)},
        {"init"},
        {"import", Utf8(dump), in("imported.sqlite")},
        {"import", missing, in("no.sqlite")},
        {"export", Utf8(db), in("out.sql")},
        {"export", missing, in("no.sql")},
        {"verify", Utf8(dump), in("imported.sqlite")},
        {"verify", Utf8(dump), Utf8(db)},
        {"upgrade-schema", Utf8(db)},
        {"upgrade-schema", missing},
        {"migrate-passwords", Utf8(db), "--backup", in("backup.sql")},
        {"migrate-passwords", Utf8(db)},
        {"restore-accounts", Utf8(db), in("backup.sql")},
        {"restore-accounts", missing, missing},
        {"setup", "--sqlite", Utf8(target)},
        {"setup"},
        with({"import-eoserv"}, with(eoserv, {"--accept-loss"})),
        with({"import-eoserv"}, with(eoserv, {"--check", "--dry-run"})),
        {"set-password", Utf8(target), "alice"},
        {"set-password", Utf8(target), "nobody"},
        {"ban-account", Utf8(target), "bob"},
        {"ban-account", Utf8(target), "nobody"},
        {"unban-account", Utf8(target), "bob"},
        {"unban-account", Utf8(target), "nobody"},
        {},
        {"frobnicate"},
    };
    verity::tools::Environment env = verity::tools::CurrentEnvironment();
    env["VERITY_SET_PASSWORD_FILE"] = Utf8(password);
    std::set<std::string> succeeded;
    std::set<std::string> failed;
    for (const auto& args : runs) {
        const std::string command = args.empty() ? std::string() : args.front();
        SCOPED_TRACE(command.empty() ? "(none)" : command);
        const ToolRun done = Tool(args, &env);
        (done.code == 0 ? succeeded : failed).insert(command);
        EXPECT_EQ(LastLine(done.out), "exit " + std::to_string(done.code)) << done.err;
    }
    // the runs above cover a success and a failure of every command
    for (const auto& args : runs) {
        if (!args.empty() && args.front() != "frobnicate") {
            EXPECT_EQ(succeeded.count(args.front()), 1U) << args.front() << " never succeeded";
            EXPECT_EQ(failed.count(args.front()), 1U) << args.front() << " never failed";
        }
    }
    // --report json: stdout is the report alone, and the exit line ends stderr
    const ToolRun report = Tool(with({"import-eoserv"}, with(eoserv, {"--check", "--report", "json"})));
    const std::string out = verity::tools::Trim(report.out);
    EXPECT_TRUE(!out.empty() && out.back() == '}') << out.substr(out.size() > 80 ? out.size() - 80 : 0);
    EXPECT_EQ(LastLine(report.err), "exit " + std::to_string(report.code));
    const std::string version = LastLine(Ok({"--version"}).out);
    EXPECT_EQ(version.substr(0, version.find(' ')), "verity-dbtool");
}

// --help (or -h) is a request, not a usage error: the usage on stdout, exit 0, as verity-server and verity-worldtool
// answer it. Each command's --help prints that command's usage, and none of them reads or makes a file of that name.
TEST_F(Dbtool, HelpIsARequestAndExitsZero)
{
    const std::vector<std::vector<std::string>> asks{{"--help"},
                                                     {"-h"},
                                                     {"init", "--help"},
                                                     {"import", "--help", "x.sqlite"},
                                                     {"export", "-h", "x.sql"},
                                                     {"verify", "--help", "x.sqlite"},
                                                     {"upgrade-schema", "--help"},
                                                     {"migrate-passwords", "--help"},
                                                     {"restore-accounts", "--help", "x.sql"},
                                                     {"setup", "--help"},
                                                     {"setup", "--sqlite", "x.sqlite", "--help"},
                                                     {"import-eoserv", "--help"},
                                                     {"verify-import", "--help"},
                                                     {"set-password", "--help"},
                                                     {"ban-account", "--help"},
                                                     {"unban-account", "-h"}};
    for (const auto& args : asks) {
        SCOPED_TRACE(args.front() + (args.size() > 1 ? " " + args[1] : std::string()));
        std::vector<std::string> command{Utf8(DbtoolProgram())};
        command.insert(command.end(), args.begin(), args.end());
        const ToolRun done = RunProgram(command, nullptr, folder_); // in the folder: a file named --help would show
        EXPECT_EQ(done.code, 0) << done.out << done.err;
        EXPECT_TRUE(Contains(done.out, "usage: verity-dbtool")) << done.out;
        if (args.front().rfind('-', 0) != 0) {
            EXPECT_TRUE(Contains(done.out, args.front())) << done.out;
        }
        EXPECT_EQ(LastLine(done.out), "exit 0");
        EXPECT_EQ(done.err, "");
    }
    EXPECT_FALSE(fs::exists(folder_ / "--help"));
    EXPECT_FALSE(fs::exists(folder_ / "x.sqlite"));
    // a usage error is still one
    const ToolRun wrong = Tool({"init"});
    EXPECT_EQ(wrong.code, 2);
    EXPECT_TRUE(Contains(wrong.err, "usage: verity-dbtool"));
}

// A dump, database or backup that is not there: exit 5 for what the command reads, 4 for the database it changes
// (import-eoserv's codes), a message naming the path, and no file made at that path or the output's.
TEST_F(Dbtool, AMissingInputIsNamedAndNothingIsMade)
{
    const fs::path db = folder_ / "endless_db.sqlite";
    const fs::path dump = AccountsDump();
    Ok({"init", Utf8(db)});
    const fs::path gone = folder_ / "gone" / "none.sqlite";
    const fs::path out = folder_ / "out";
    const std::vector<std::pair<std::vector<std::string>, int>> cases{
        {{"import", Utf8(gone), Utf8(out)}, 5},
        {{"export", Utf8(gone), Utf8(out)}, 5},
        {{"verify", Utf8(gone), Utf8(db)}, 5},
        {{"verify", Utf8(dump), Utf8(gone)}, 5},
        {{"upgrade-schema", Utf8(gone)}, 4},
        {{"migrate-passwords", Utf8(gone), "--backup", Utf8(out)}, 4},
        {{"restore-accounts", Utf8(gone), Utf8(dump)}, 4},
        {{"restore-accounts", Utf8(db), Utf8(gone)}, 5},
    };
    for (const auto& [args, code] : cases) {
        SCOPED_TRACE(args.front());
        const ToolRun done = Tool(args);
        EXPECT_EQ(done.code, code) << done.err;
        EXPECT_TRUE(Contains(done.err, Utf8(gone) + " does not exist")) << done.err;
        EXPECT_FALSE(fs::exists(gone) || fs::exists(gone.parent_path()) || fs::exists(out));
    }
}

TEST_F(Dbtool, ADatabaseWithoutTheTokensTableExports)
{
    const fs::path db = folder_ / "plain.sqlite";
    Ok({"init", Utf8(db)});
    EXPECT_FALSE(HasTable(db, "endl_resume_tokens"));
    const fs::path out = folder_ / "plain.sql";
    Ok({"export", Utf8(db), Utf8(out)});
    EXPECT_EQ(verity::tools::ReadFile(out).rfind("-- verity-dbtool export of ", 0), 0U);
}

class ServerFolder : public ::testing::Test {
protected:
    void SetUp() override { root_ = verity::flows::TemporaryFolder("verity_folder_"); }
    void TearDown() override { verity::flows::Remove(root_); }

    // Only these settings: none of the caller's VERITY_ variables (a port, a database) reaches the run.
    ToolRun Start() const { return Start(root_, {}); }
    ToolRun Start(const fs::path& root, const std::vector<std::string>& more) const
    {
        verity::tools::Environment env;
        for (const auto& [name, value] : verity::tools::CurrentEnvironment()) {
            if (verity::tools::Upper(name).rfind("VERITY_", 0) != 0) {
                env[name] = value;
            }
        }
        env["VERITY_NETWORK_TCP_ENABLED"] = "off";
        env["VERITY_NETWORK_WS_ENABLED"] = "off";
        std::vector<std::string> command{Utf8(ServerProgram()), "--root", Utf8(root)};
        command.insert(command.end(), more.begin(), more.end());
        return RunProgram(command, &env, root_);
    }

    std::vector<std::string> Names() const
    {
        std::vector<std::string> names;
        for (const auto& entry : fs::directory_iterator(root_)) {
            names.push_back(Utf8(entry.path().filename()));
        }
        std::sort(names.begin(), names.end());
        return names;
    }

    fs::path root_;
};

TEST_F(ServerFolder, AFolderWithoutLogsOrCacheGetsBothBeforeTheSettings)
{
    const ToolRun done = Start();
    EXPECT_EQ(done.code, 2) << done.err;
    EXPECT_TRUE(Contains(done.err, "nothing to listen on")) << done.err;
    EXPECT_TRUE(fs::is_directory(root_ / "logs")) << "logs/ was made";
    EXPECT_TRUE(fs::is_directory(root_ / "cache")) << "cache/ was made";
    EXPECT_EQ(Names(), (std::vector<std::string>{"cache", "logs"})) << "and nothing else";
}

// A server folder and a settings file the system's code page cannot spell (Cyrillic and CJK under Windows-1252) reach
// the server as typed: it runs with UTF-8 as its code page on Windows, as on Linux.
TEST_F(ServerFolder, AFolderAndSettingsOutsideTheCodePage)
{
    const fs::path far = root_ / fs::path(u8"Сервер 中");
    fs::create_directories(far);
    const fs::path settings = far / fs::path(u8"настройки.ini");
    verity::tools::WriteFile(settings, "; nothing set\n");
    const ToolRun done = Start(far, {"--config", Utf8(settings)});
    EXPECT_EQ(done.code, 2) << done.err;
    EXPECT_TRUE(Contains(done.err, "nothing to listen on")) << done.err;
    EXPECT_TRUE(fs::is_directory(far / "logs")) << done.err;
    EXPECT_TRUE(fs::is_directory(far / "cache")) << done.err;
}

TEST_F(ServerFolder, AFileNamedLogsStopsItWithAMessage)
{
    verity::tools::WriteFile(root_ / "logs", "not a folder\n");
    const ToolRun done = Start();
    EXPECT_EQ(done.code, 2) << done.err;
    EXPECT_TRUE(std::regex_search(done.err, std::regex("cannot make the logs folder .*logs"))) << done.err;
}

TEST_F(ServerFolder, AFileNamedCacheStopsItWithAMessage)
{
    verity::tools::WriteFile(root_ / "cache", "not a folder\n");
    const ToolRun done = Start();
    EXPECT_EQ(done.code, 2) << done.err;
    EXPECT_TRUE(std::regex_search(done.err, std::regex("cannot make the cache folder .*cache"))) << done.err;
}

} // namespace
