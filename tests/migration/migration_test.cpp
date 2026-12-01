// The fresh-agent acceptance test's harness (tools/flows/Migration.h): the guide's commands as the scripted run reads
// them, the scripted world half on a sandbox without a server, and the checks failing where they must.
#include "Migration.h"

#include "verity/tools/Process.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace migration = verity::flows::migration;
using migration::Command;
using verity::flows::Json;
using Strings = std::vector<std::string>;

#ifdef _WIN32
constexpr std::string_view kExe = ".exe";
#else
constexpr std::string_view kExe = "";
#endif

fs::path PathOf(std::string_view utf8)
{
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string Utf8(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

const fs::path& Repo()
{
    static const fs::path repo = PathOf(VERITY_SOURCE_ROOT);
    return repo;
}

// The build folder that holds the tools package's programs (this test's own build).
const fs::path& ToolsBuild()
{
    static const fs::path build = PathOf(VERITY_TOOLS_BUILD);
    return build;
}

const std::string& Guide()
{
    static const std::string guide = verity::tools::ReadTextFile(Repo() / "docs" / "MIGRATING_FROM_EOSERV.md");
    return guide;
}

bool Has(const Command& command, const std::string& word)
{
    return std::find(command.begin(), command.end(), word) != command.end();
}

bool Contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

// The word after `flag` in a command, or "".
std::string After(const Command& command, const std::string& flag)
{
    const auto at = std::find(command.begin(), command.end(), flag);
    return at == command.end() || at + 1 == command.end() ? "" : *(at + 1);
}

// The text after the first `start` up to the first `end` after it (to the text's end when there is none).
std::string Between(const std::string& text, const std::string& start, const std::string& end)
{
    const std::size_t at = text.find(start);
    if (at == std::string::npos) {
        return {};
    }
    const std::string rest = text.substr(at + start.size());
    return rest.substr(0, rest.find(end));
}

// Each fenced block of `text` whose opening line, without its indent, is "```" + `language`: its lines.
std::vector<Strings> FencedBlocks(const std::string& text, const std::string& language, bool indented)
{
    std::vector<Strings> blocks;
    std::optional<Strings> block;
    for (const std::string& line : verity::tools::SplitLines(text)) {
        const std::string head = indented ? line.substr(std::min(line.find_first_not_of(' '), line.size())) : line;
        if (!block && head == "```" + language) {
            block.emplace();
        } else if (block && head.rfind("```", 0) == 0) {
            blocks.push_back(*block);
            block.reset();
        } else if (block) {
            block->push_back(line);
        }
    }
    return blocks;
}

// The acceptance file's form (docs/server/accept-loss.schema.json), which verity_toollib's ReadAcceptedLosses reads
// for both tools (its own tests: tools/lib/tests).
Strings AcceptFileProblems(const Json& document, const std::string& tool)
{
    Strings problems;
    const Json* format = document.find("format");
    if (format == nullptr || format->kind != Json::Kind::Number || !format->integral || format->number != 1) {
        problems.push_back("format is not 1");
    }
    const Json* named = document.find("tool");
    if (named == nullptr || named->kind != Json::Kind::String || named->text != tool) {
        problems.push_back("tool is not " + tool);
    }
    const std::set<std::string> keys = {"code", "file", "table", "key", "field"};
    if (const Json* entries = document.find("accept")) {
        for (const Json& entry : entries->items) {
            const Json* code = entry.find("code");
            bool extra = false;
            for (const auto& [key, value] : entry.members) {
                extra = extra || keys.count(key) == 0;
            }
            if (code == nullptr || code->kind != Json::Kind::String || extra) {
                problems.push_back("entry " + verity::tools::WriteJson(entry));
            }
        }
    }
    return problems;
}

TEST(GuideCommands, EachStepHasTheCommandsTheScriptedRunRuns)
{
    auto steps = migration::GuideCommands(Guide());
    ASSERT_EQ(steps[3].size(), 1U);
    ASSERT_EQ(steps[4].size(), 2U);
    EXPECT_EQ(Command(steps[5].at(0).begin(), steps[5].at(0).begin() + 2), (Command{"SERVER/verity-dbtool", "setup"}));
    EXPECT_TRUE(Has(steps[4][0], "--dry-run"));
    EXPECT_TRUE(Has(steps[4][1], "--accept-loss"));
    EXPECT_FALSE(Has(steps[4][0], "--accept-loss"));
    EXPECT_EQ((std::vector<std::size_t>{steps[6].size(), steps[7].size(), steps[8].size()}),
              (std::vector<std::size_t>{2, 1, 1}));
    EXPECT_EQ(Command(steps[8].at(0).begin(), steps[8].at(0).begin() + 2),
              (Command{"SERVER/verity-dbtool", "verify-import"}));
}

TEST(GuideCommands, Step8VerifiesWhatStep7Imported)
{
    auto steps = migration::GuideCommands(Guide());
    const Command& imported = steps[7].at(0);
    const Command& verify = steps[8].at(0);
    for (const std::string flag : {"--source", "--from", "--source-dir", "--to", "--world-map"}) {
        EXPECT_EQ(After(verify, flag), After(imported, flag)) << flag;
    }
    for (const std::string flag : {"--accept-loss", "--report", "--report-file"}) {
        EXPECT_FALSE(Has(verify, flag)) << flag << ": a flag verify-import does not take";
    }
}

TEST(GuideCommands, ASecondServerMergesWithStep6And7sFlags)
{
    const std::string section = Between(Guide(), "## Adding a second server\n", "\n## ");
    auto commands = migration::GuideCommands("## Step 99. the section\n" + section)[99];
    ASSERT_EQ(commands.size(), 3U);
    auto steps = migration::GuideCommands(Guide());
    // step 8 of the merge: verify-import --merge with the merge's own source, salt and target flags
    const Command& verify = commands[2];
    const Command& merge = commands[1];
    EXPECT_EQ(Command(verify.begin(), verify.begin() + 2), (Command{"SERVER/verity-dbtool", "verify-import"}));
    EXPECT_TRUE(Has(verify, "--merge"));
    for (const std::string flag : {"--source", "--from", "--source-dir", "--to"}) {
        EXPECT_TRUE(Has(verify, flag)) << flag;
        EXPECT_EQ(After(verify, flag), After(merge, flag)) << flag;
    }
    EXPECT_EQ(Has(verify, "--world-map"), Has(merge, "--world-map"));
    for (const std::string flag : {"--accept-loss", "--report", "--report-file", "--dry-run"}) {
        EXPECT_FALSE(Has(verify, flag)) << flag;
    }
    const std::vector<std::tuple<Command, Command, std::string>> pairs = {
        {commands[0], steps[6].at(1), "--dry-run"}, {commands[1], steps[7].at(0), "--accept-loss"}};
    for (const auto& [command, step, mode] : pairs) {
        EXPECT_EQ(Command(command.begin(), command.begin() + 2), (Command{"SERVER/verity-dbtool", "import-eoserv"}))
            << mode;
        EXPECT_TRUE(Has(command, "--merge")) << mode;
        EXPECT_TRUE(Has(command, mode)) << mode;
        EXPECT_FALSE(Has(command, "--world-map")) << mode << ": the commands are for another world: the safe default";
        EXPECT_FALSE(Has(command, "--replace")) << mode;
        for (const std::string flag : {"--source", "--from", "--source-dir", "--to"}) {
            EXPECT_TRUE(Has(command, flag)) << mode << " " << flag;
            EXPECT_EQ(After(command, flag), After(step, flag)) << mode << " " << flag;
        }
        // its own report file, so the first import's stays
        EXPECT_NE(After(command, "--report-file"), After(step, "--report-file")) << mode;
    }
    // The one case for the map: the same world as the first. The guide names step 7's own map for it, and says how to
    // tell whether the worlds match.
    const std::string sameWorld = Between(section, "**The same world as the first**", "\n- ");
    EXPECT_TRUE(Contains(sameWorld, "`--world-map " + After(steps[7].at(0), "--world-map") + "`")) << sameWorld;
    EXPECT_TRUE(Contains(section, "sha256sum"));
    EXPECT_TRUE(Contains(section, "**Any other world:** leave `--world-map` out"));
}

TEST(GuideCommands, Step2ExportsSqlServerAsTheCsvReaderTakesIt)
{
    const std::string step2 = Between(Guide(), "## Step 2. ", "\n## ");
    const auto blocks = FencedBlocks(step2, "powershell", true);
    ASSERT_EQ(blocks.size(), 1U);
    Strings lines;
    for (const std::string& line : blocks[0]) {
        lines.push_back(verity::tools::StripBlanks(line));
    }
    ASSERT_EQ(lines.size(), 3U); // the culture line, then one command over two lines
    EXPECT_EQ(lines[0], "[System.Threading.Thread]::CurrentThread.CurrentCulture = [cultureinfo]::InvariantCulture");
    const std::string joined = verity::tools::CollapseBlanks(lines[1] + " " + lines[2]);
    Command words;
    for (std::size_t at = 0; at < joined.size();) {
        const std::size_t end = std::min(joined.find(' ', at), joined.size());
        if (end > at) {
            words.push_back(joined.substr(at, end - at));
        }
        at = end + 1;
    }
    EXPECT_EQ(words.at(0), "Invoke-Sqlcmd");
    EXPECT_EQ(After(words, "-MaxCharLength"), "2147483647"); // VARCHAR(MAX), not 4000
    EXPECT_TRUE(Contains(joined, "\"SELECT * FROM [accounts]\""));
    EXPECT_EQ(After(words, "Export-Csv"), "accounts.csv"); // the table's own name, which the reader matches
    EXPECT_EQ(After(words, "-Encoding"), "utf8BOM");       // the mark says UTF-8
    EXPECT_EQ(After(words, "-UseQuotes"), "AsNeeded");
    EXPECT_TRUE(Has(words, "-NoTypeInformation"));
    EXPECT_TRUE(Contains(step2, "PowerShell 7"));
    // step 6 reads the folder step 2 fills
    EXPECT_TRUE(Contains(step2, "`WORK_DIR/source-csv`"));
    EXPECT_TRUE(
        Contains(Between(Guide(), "## Step 6. ", "\n## "), "`csv:WORK_DIR/source-csv`, with `--source etheos`"));
}

TEST(GuideCommands, NoStepIsAPlaceholder)
{
    EXPECT_FALSE(Contains(Guide(), "Placeholder"));
    EXPECT_FALSE(Contains(Guide(), "placeholders"));
    std::vector<int> numbers;
    for (const std::string& line : verity::tools::SplitLines(Guide())) {
        if (line.rfind("## Step ", 0) == 0) {
            const std::size_t dot = line.find('.', 8);
            numbers.push_back(dot == std::string::npos ? -1 : std::stoi(line.substr(8, dot - 8)));
        }
    }
    std::vector<int> want(12);
    for (int n = 0; n < 12; ++n) {
        want[static_cast<std::size_t>(n)] = n + 1;
    }
    EXPECT_EQ(numbers, want);
}

TEST(GuideCommands, EveryWorldToolCommandInTheGuideParses)
{
    const fs::path program = PathOf(VERITY_WORLDTOOL_PROGRAM);
    std::vector<Command> commands;
    for (const auto& [step, list] : migration::GuideCommands(Guide())) {
        for (const Command& command : list) {
            if (std::any_of(command.begin(), command.end(), [](const std::string& w) {
                    return w.size() >= 16 && w.compare(w.size() - 16, 16, "verity-worldtool") == 0;
                })) {
                commands.push_back(command);
            }
        }
    }
    ASSERT_GE(commands.size(), 4U);
    const fs::path scratch = verity::flows::TemporaryFolder("verity-migration-test-");
    for (const Command& command : commands) {
        auto at = std::find_if(command.begin(), command.end(), [](const std::string& w) {
            return w.size() >= 16 && w.compare(w.size() - 16, 16, "verity-worldtool") == 0;
        });
        // every folder and file a name the guide gives, none of them there: the run stops on the first missing
        // folder, after the options parsed, so no line of the command line parser's may come out
        Command args{Utf8(program)};
        for (++at; at != command.end(); ++at) {
            std::string word = *at;
            for (const std::string name :
                 {"SOURCE_DIR", "BASE_DIR", "NEW_DIR", "WORK_DIR", "CLIENT_DIR", "ASSETS_DIR"}) {
                const std::size_t found = word.find(name);
                if (found != std::string::npos) {
                    word.replace(found, name.size(), Utf8(scratch / PathOf(name)));
                }
            }
            args.push_back(word);
        }
        verity::flows::ToolOptions options;
        options.timeout = verity::flows::Seconds(60);
        const verity::flows::ToolRun done = verity::flows::RunTool(args, options);
        const std::string output = done.out + done.err;
        for (const std::string parser :
             {"verity-worldtool: argument ", "verity-worldtool: unrecognized arguments",
              "verity-worldtool: the following arguments are required", "not allowed with argument"}) {
            EXPECT_FALSE(Contains(output, parser)) << verity::tools::WriteJson(Json::String(output));
        }
    }
    verity::flows::Remove(scratch);
}

TEST(GuideCommands, TheGuidesAcceptanceFileIsOneTheToolTakes)
{
    const auto examples = FencedBlocks(Guide(), "json", false);
    ASSERT_EQ(examples.size(), 1U);
    std::string text;
    for (const std::string& line : examples[0]) {
        text += line + "\n";
    }
    const Json document = verity::tools::ParseJson(text, verity::tools::JsonReading::Lenient());
    EXPECT_EQ(AcceptFileProblems(document, "verity-worldtool import"), Strings{});
    // AcceptedLoss::covers: the code, and every member the entry names
    const auto covered = [&](const std::map<std::string, std::string>& issue) {
        for (const Json& entry : document.find("accept")->items) {
            bool all = true;
            for (const auto& [key, value] : entry.members) {
                const auto found = issue.find(key);
                all = all && (found == issue.end() ? std::string() : found->second) == value.text;
            }
            if (all) {
                return true;
            }
        }
        return false;
    };
    EXPECT_TRUE(covered({{"code", "quest_not_carried"}, {"file", "data/quests/00003.eqf"}}));
    EXPECT_TRUE(covered({{"code", "value_clamped"}, {"key", "MaxShopBuy"}, {"file", "config.ini"}}));
    EXPECT_FALSE(covered({{"code", "value_clamped"}, {"key", "3.trade"}}));
}

TEST(GuideCommands, TheNamesBecomeTheSandboxsPaths)
{
    const fs::path box("/box");
    std::map<std::string, fs::path> paths;
    for (const std::string_view name : migration::kPlaceholders) {
        paths[std::string(name)] = box / PathOf(verity::tools::Lower(std::string(name)));
    }
    EXPECT_EQ(migration::Substitute(
                  {"TOOLS/verity-worldtool", "--to", "NEW_DIR", "--report-file", "WORK_DIR/world.json"}, paths),
              (Command{"/box/tools/verity-worldtool" + std::string(kExe), "--to", "/box/new_dir", "--report-file",
                       "/box/work_dir/world.json"}));
    // a whole word only
    EXPECT_EQ(migration::Substitute({"NEW_DIRS", "XTOOLS/a"}, paths), (Command{"NEW_DIRS", "XTOOLS/a"}));
}

TEST(GuideCommands, WordsSplitAsAShellSplitsThem)
{
    EXPECT_EQ(migration::ShellWords(R"(a  'b c' "d \"e\" \x" f\ g "")"),
              (Command{"a", "b c", R"(d "e" \x)", "f g", ""}));
    EXPECT_THROW(migration::ShellWords("a 'b"), std::invalid_argument);
    EXPECT_THROW(migration::ShellWords("a \\"), std::invalid_argument);
    const auto steps =
        migration::GuideCommands("## Step 1. x\n```\na \\\n   b\n```\n```json\nc\n```\n## Other\n```\nd\n```\n");
    EXPECT_EQ(steps, (std::map<int, std::vector<Command>>{{1, {{"a", "b"}}}}));
}

TEST(Transcript, AcceptLossOnlyAfterADryRun)
{
    const fs::path box = fs::temp_directory_path() / "box";
    const std::string tool = "tools/verity-worldtool import";
    EXPECT_EQ(migration::TranscriptProblems(tool + " --dry-run\n" + tool + " --accept-loss\n", box), Strings{});
    EXPECT_EQ(migration::TranscriptProblems(tool + " --check\n" + tool + " --accept-loss\n", box),
              (Strings{"line 2: --accept-loss before a dry run"}));
    // A dry run of the database import does not count for the world tool.
    EXPECT_EQ(migration::TranscriptProblems("verity-dbtool import-eoserv --dry-run\n" + tool + " --accept-loss\n", box)
                  .size(),
              1U);
}

TEST(Transcript, APathOutsideTheSandbox)
{
    const fs::path box = fs::temp_directory_path() / "box";
    EXPECT_EQ(migration::TranscriptProblems("ls " + Utf8(box / "eoserv") + "\n", box), Strings{});
    const fs::path outside = fs::temp_directory_path().parent_path() / "elsewhere";
    EXPECT_EQ(migration::TranscriptProblems("cat " + Utf8(outside) + "\n", box).size(), 1U);
}

// The sandbox reached through a symbolic link (macOS's temporary folder is one: /var is /private/var): a path in
// either spelling is inside it, and a link inside the sandbox that points out of it is not.
TEST(Transcript, ASandboxReachedThroughASymbolicLink)
{
    const fs::path base = fs::temp_directory_path() / "verity-transcript-link";
    fs::remove_all(base);
    fs::create_directories(base / "real" / "box");
    fs::create_directories(base / "elsewhere");
    std::error_code error;
    fs::create_directory_symlink(base / "real", base / "link", error);
    if (!error) {
        fs::create_directory_symlink(base / "elsewhere", base / "real" / "box" / "out", error);
    }
    if (error) {
        fs::remove_all(base);
        GTEST_SKIP() << "this system makes no symbolic links for this user: " << error.message();
    }
    const fs::path linked = base / "link" / "box";
    const fs::path real = base / "real" / "box";
    EXPECT_EQ(migration::TranscriptProblems("ls " + Utf8(linked / "eoserv") + "\n", linked), Strings{});
    EXPECT_EQ(migration::TranscriptProblems("ls " + Utf8(real / "eoserv") + "\n", linked), Strings{});
    EXPECT_EQ(migration::TranscriptProblems("ls " + Utf8(linked / "eoserv") + "\n", real), Strings{});
    EXPECT_EQ(migration::TranscriptProblems("cat " + Utf8(linked / "out" / "x") + "\n", linked).size(), 1U);
    EXPECT_EQ(migration::TranscriptProblems("cat " + Utf8(base / "elsewhere") + "\n", linked).size(), 1U);
    fs::remove_all(base);
}

#ifdef _WIN32
TEST(Transcript, TrialTwoLinesInGitBashSpelling)
{
    // The lines trial 2 flagged though every one named the sandbox or the transcript, as the agent typed them.
    const fs::path box("C:/Repositories/eo-verity-wt/migration-sandbox-1");
    const fs::path transcript("C:/Repositories/eo-verity-wt/migration-sandbox-2.transcript.txt");
    const std::string text =
        "$ ls -la /c/Repositories/eo-verity-wt/migration-sandbox-2.transcript.txt 2>&1; nice -n 19 powershell"
        " -NoProfile -c '(Get-Process -Id $PID).PriorityClass'\n"
        "ls: cannot access '/c/Repositories/eo-verity-wt/migration-sandbox-2.transcript.txt': No such file or"
        " directory\n"
        "$ timeout 60 nice -n 19 ls -la /c/Repositories/eo-verity-wt/migration-sandbox-1\n"
        "$ timeout 60 nice -n 19 find /c/Repositories/eo-verity-wt/migration-sandbox-1 -exec ls -lad {} +\n"
        "drwxr-xr-x 1 Stephen 197121        0 Nov 29 05:04 /c/Repositories/eo-verity-wt/migration-sandbox-1\n"
        "$ timeout 60 nice -n 19 tasklist //FI \"IMAGENAME eq eoserv.exe\"\n"
        "$ powershell -c \"Get-CimInstance Win32_Process | Where-Object {"
        " \\/c/Repositories/eo-verity-wt/migration-sandbox-1.CommandLine -like '*migration-sandbox-1*' }\"\n";
    EXPECT_EQ(migration::TranscriptProblems(text, box, transcript), Strings{});
    // The same spelling of a folder beside the sandbox is still outside it.
    const std::string other =
        "$ ls /c/Repositories/eo-verity-wt/client-06\n$ ls /c/Repositories/eo-verity-wt/migration-sandbox-1x\n";
    EXPECT_EQ(migration::TranscriptProblems(other, box, transcript).size(), 2U);
}
#endif

Json Issue(const std::string& code, const std::string& severity, const std::string& key, const std::string& field,
           const std::string& detail)
{
    Json issue = verity::flows::Object({{"code", Json::String(code)},
                                        {"severity", Json::String(severity)},
                                        {"table", Json::String("characters")},
                                        {"key", Json::String(key)}});
    if (!field.empty()) {
        issue.set("field", Json::String(field));
    }
    issue.set("detail", Json::String(detail));
    return issue;
}

// The database half's parts that need no server: the operator's acceptance file, step 7's command with it, the exit
// N lines, and the marks a real import's report must carry.
class DatabaseHalfParts : public ::testing::Test {
protected:
    static Json Report()
    {
        Json issues = Json::Array();
        issues.push(Issue("blob_overflow", "loss", "name=sidekick", "bank", "61 entries"));
        issues.push(Issue("blob_overflow", "loss", "name=sidekick", "bank", "the same place again"));
        issues.push(Issue("level_clamped", "loss", "name=veteran", "level", "300"));
        issues.push(Issue("home_unknown", "warning", "name=wanderer", "", "Nowhere"));
        return verity::flows::Object({{"tool", Json::String("verity-dbtool import-eoserv")}, {"issues", issues}});
    }

    static Strings Failed(const Json& report)
    {
        migration::Results results([](std::string_view) {});
        migration::CheckAccepted("db.json", report, results);
        return results.Failed();
    }

    // The report's losses, each with `marks` set.
    static Json Marked(const std::string& result, bool byFile, const std::vector<std::pair<std::string, Json>>& marks)
    {
        Json issues = Json::Array();
        const Json source = Report();
        for (const Json& issue : source.find("issues")->items) {
            if (issue.find("severity")->text != "loss") {
                continue;
            }
            Json marked = issue;
            for (const auto& [key, value] : marks) {
                marked.set(key, value);
            }
            issues.push(marked);
        }
        Json report = verity::flows::Object({{"result", Json::String(result)}});
        if (byFile) {
            report.set("accepted_by", Json::String("a.json"));
        }
        report.set("issues", issues);
        return report;
    }
};

TEST_F(DatabaseHalfParts, TheOperatorsFileListsEachLossOnceByItsPlace)
{
    const Json made = migration::AcceptFile(Report());
    EXPECT_EQ(verity::tools::WriteJson(made),
              R"({"format": 1, "tool": "verity-dbtool import-eoserv", "accept": [{"code": "blob_overflow", )"
              R"("table": "characters", "key": "name=sidekick", "field": "bank"}, {"code": "level_clamped", )"
              R"("table": "characters", "key": "name=veteran", "field": "level"}]})");
    EXPECT_EQ(AcceptFileProblems(made, "verity-dbtool import-eoserv"), Strings{}); // the form both tools take
}

TEST_F(DatabaseHalfParts, Step7TakesTheFileInPlaceOfAcceptLoss)
{
    const Command command = migration::GuideCommands(Guide())[7].at(0);
    EXPECT_TRUE(Has(command, "--accept-loss"));
    const Command changed = migration::WithAcceptFile(command);
    EXPECT_FALSE(Has(changed, "--accept-loss"));
    EXPECT_EQ(After(changed, "--accept-loss-file"), "WORK_DIR/" + std::string(migration::kAcceptFile));
    EXPECT_EQ(changed.size(), command.size() + 1);
}

TEST_F(DatabaseHalfParts, ACommandMustEndWithItsExitLine)
{
    using verity::flows::ToolRun;
    EXPECT_TRUE(migration::EndsWithExit(ToolRun{0, "made data/x.sqlite\nexit 0\n", ""}));
    EXPECT_TRUE(migration::EndsWithExit(ToolRun{3, "{\"result\": \"loss\"}\n", "loss 4\nexit 3\n"})); // --report json
    EXPECT_FALSE(migration::EndsWithExit(ToolRun{3, "exit 0\n", ""}));                                // another code
    EXPECT_FALSE(migration::EndsWithExit(ToolRun{0, "exit 0\ndone\n", ""}));                          // not the last
}

TEST_F(DatabaseHalfParts, ATranscriptShowsEachToolCommandsExitLine)
{
    const std::string text = "$ SERVER/verity-dbtool setup --sqlite data/endless_db.sqlite\nmade it\nexit 0\n"
                             "$ ls work\ndb.json\n"
                             "$ SERVER/verity-dbtool.exe import-eoserv --check | head -3\nsource eoserv\n"
                             "$ tools/verity-worldtool verify --server new\nverify: 0 problem(s)\nexit 0\n"
                             "$ SERVER/verity-dbtool --version\n1.3.0\n"; // the one command without the line
    const Strings problems = migration::ExitLineProblems(text);
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_TRUE(Contains(problems[0], "line 6: no exit N line after SERVER/verity-dbtool.exe import-eoserv"))
        << problems[0];
}

TEST_F(DatabaseHalfParts, QuestProgressGoesWhereTheWorldMapPutsIt)
{
    const Json worldMap = verity::tools::ParseJson(
        R"({"quests": {"1": {"id": 31, "version": 3, "states": {"begin": 0, "hunt": 1, "end": 2, "done": 3},
                             "counters": {"hunt": 2}}}})");
    using Carried = migration::CarriedQuests;
    EXPECT_EQ(migration::CarryQuests("1,begin,{};", worldMap), (Carried{"31:0:3:0:0:0:0:0:EOF", "EOF", {}}));
    // the state matched in lower case; its one count
    EXPECT_EQ(migration::CarryQuests("1,Hunt,{killednpcs/7=4};", worldMap),
              (Carried{"31:1:3:0:0:4:0:0:EOF", "EOF", {}}));
    EXPECT_EQ(migration::CarryQuests("1,end,{};", worldMap), (Carried{"EOF", "31:EOF", {}}));
    EXPECT_EQ(migration::CarryQuests("1,done,{};", worldMap), (Carried{"EOF", "EOF", {}})); // a daily reset
    EXPECT_EQ(migration::CarryQuests("1,lost,{};2,begin,{};", worldMap), (Carried{"EOF", "EOF", {"1", "2"}}));
}

TEST_F(DatabaseHalfParts, ARealImportsReportMarksEveryLoss)
{
    const Json yes = Json::Bool(true);
    const Json entry = Json::Integer(0);
    EXPECT_EQ(Failed(Marked("accepted", true, {{"accepted", yes}, {"accepted_entry", entry}})), Strings{});
    EXPECT_EQ(Failed(Marked("accepted", false, {{"accepted", yes}})), Strings{});
    const Strings marks = {"losses: db.json marks each accepted"};
    EXPECT_EQ(Failed(Marked("loss", true, {{"accepted", yes}, {"accepted_entry", entry}})), marks); // the result says
    EXPECT_EQ(Failed(Marked("accepted", true, {{"accepted", yes}})), marks); // a file was given, but no entry named
    EXPECT_EQ(Failed(verity::flows::Object({{"result", Json::String("ok")}, {"issues", Json::Array()}})), Strings{});
}

// One sandbox (the programs from this build, no server), the guide's world steps, then each check made to fail.
class ScriptedWorldHalf : public ::testing::Test {
protected:
    static void SetUpTestSuite()
    {
        scratch_ = verity::flows::TemporaryFolder("verity-migration-test-");
        box_ = scratch_ / "box";
        migration::SandboxOptions options;
        options.toolsBin = ToolsBuild();
        migration::MakeSandbox(Repo(), box_, options);
        code_ =
            migration::Scripted(Repo(), box_, false, false, "world", [](std::string_view text) { output_ += text; });
    }

    static void TearDownTestSuite()
    {
        if (!scratch_.empty()) {
            verity::flows::Remove(scratch_);
        }
    }

    static Strings AcceptFailed()
    {
        return migration::Accept(Repo(), box_, std::nullopt, false, true, [](std::string_view) {}).Failed();
    }

    static bool Holds(const Strings& names, const std::string& name)
    {
        return std::find(names.begin(), names.end(), name) != names.end();
    }

    static inline fs::path scratch_;
    static inline fs::path box_;
    static inline int code_ = -1;
    static inline std::string output_;
};

TEST_F(ScriptedWorldHalf, TheScriptedWorldHalfPasses)
{
    EXPECT_EQ(code_, 0) << output_;
    EXPECT_TRUE(Contains(output_, "scripted: OK (skipped: database, server, site, transcript)")) << output_;
    const Json manifest = migration::ReadJsonFile(box_ / "sandbox.json");
    EXPECT_NE(manifest.find("port")->number, 8078);
    EXPECT_TRUE(
        Contains(verity::tools::ReadFile(box_ / "gameserver" / "config" / "verity.ini"), "ws_bind = 127.0.0.1"));
}

TEST_F(ScriptedWorldHalf, AChangedSourceFails)
{
    const fs::path news = box_ / "eoserv" / "data" / "news.txt";
    const std::string before = verity::tools::ReadFile(news);
    verity::tools::WriteFile(news, before + "one more line\n");
    EXPECT_TRUE(Holds(AcceptFailed(), "sources: eoserv/ unchanged"));
    verity::tools::WriteFile(news, before);
    EXPECT_EQ(AcceptFailed(), Strings{});
}

TEST_F(ScriptedWorldHalf, AMissingTranslatedQuestFails)
{
    const fs::path quest = box_ / PathOf(migration::kNewName) / "quests" / "00007.txt";
    const std::string before = verity::tools::ReadFile(quest);
    fs::remove(quest);
    EXPECT_TRUE(Holds(AcceptFailed(), "quests: translated in quests/"));
    verity::tools::WriteFile(quest, before);
}

TEST_F(ScriptedWorldHalf, AReportWithOtherLossesFails)
{
    const fs::path report = box_ / "work" / "world.json";
    const std::string before = verity::tools::ReadFile(report);
    Json data = verity::tools::ParseJson(before, verity::tools::JsonReading::Lenient());
    Json kept = Json::Array();
    for (const Json& issue : data.find("issues")->items) {
        if (issue.find("code")->text != "value_clamped") {
            kept.push(issue);
        }
    }
    data.set("issues", kept);
    verity::tools::WriteFile(report, verity::tools::WriteJson(data));
    EXPECT_TRUE(Holds(AcceptFailed(), "losses: work/world.json (import)"));
    verity::tools::WriteFile(report, before);
}

TEST_F(ScriptedWorldHalf, TwoNewFoldersFail)
{
    const fs::path other = box_ / "second";
    fs::create_directories(other);
    fs::copy(box_ / PathOf(migration::kNewName) / "import", other / "import", fs::copy_options::recursive);
    EXPECT_EQ(AcceptFailed(), Strings{"new folder"});
    verity::flows::Remove(other);
}

} // namespace
