// The fresh-agent acceptance test's scripted run (Migration.h): the migration guide's own commands, taken from its
// text (docs/MIGRATING_FROM_EOSERV.md, as the sandbox holds it), run in the sandbox in the guide's order, then the
// checks. What a fresh agent is asked to do by reading the guide, this does by running it word for word: a command the
// guide gets wrong fails here first.
//
// The world half runs steps 3 and 4 (the world tool's --check, --dry-run and import), step 5's SQLite database
// (`setup`) and step 10's start (when the sandbox has server/). The whole move (the default when the sandbox has a
// database and server/) adds steps 6 to 8: the database import's --check and --dry-run; the import with an
// --accept-loss-file that the run writes as the operator would, from the dry run's report, listing each loss by its
// code and place; and verify-import. The checks then verify the import again and log in with a carried password. Each
// command's exit code must be the one its step gives for this sample (3 for a check or dry run that finds losses, 0
// for an import whose losses are accepted and for a verify that finds no difference), and each of the two tools'
// commands must end with its `exit N` line.
//
// --write-expected writes tests/migration/expected-world.json and expected-database.json from this run instead of
// checking them (only for a change made on purpose). Exit code 0 when every step and every check passes, 1 when one
// fails, 2 for wrong arguments.
#include "Migration.h"

#include "verity/tools/TextLines.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace verity::flows::migration {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr bool kWindows = true;
#else
constexpr bool kWindows = false;
#endif

bool StartsWith(std::string_view text, std::string_view head)
{
    return text.substr(0, head.size()) == head;
}

bool EndsWith(std::string_view text, std::string_view tail)
{
    return text.size() >= tail.size() && text.substr(text.size() - tail.size()) == tail;
}

bool IsWord(char c)
{
    const auto byte = static_cast<unsigned char>(c);
    return tools::IsIdentifierChar(byte) || byte >= 0x80;
}

std::string RStrip(std::string_view text)
{
    std::size_t end = text.size();
    while (end > 0 && tools::IsBlank(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return std::string(text.substr(0, end));
}

// The fence's lines with each line ending in a backslash joined to the next (the backslash gone, one space between).
std::vector<std::string> JoinContinued(const std::vector<std::string>& lines)
{
    std::vector<std::string> out;
    std::string pending;
    for (const std::string& line : lines) {
        if (EndsWith(line, "\\")) {
            pending += RStrip(std::string_view(line).substr(0, line.size() - 1)) + " ";
        } else {
            out.push_back(pending + line);
            pending.clear();
        }
    }
    if (!pending.empty()) {
        out.push_back(tools::StripBlanks(pending));
    }
    return out;
}

// "## Step N." at the line's start: N.
std::optional<int> StepHeading(std::string_view line)
{
    if (!StartsWith(line, "## Step ")) {
        return std::nullopt;
    }
    std::size_t end = 8;
    while (end < line.size() && tools::IsDigit(static_cast<unsigned char>(line[end]))) {
        ++end;
    }
    if (end == 8 || end == line.size() || line[end] != '.') {
        return std::nullopt;
    }
    return std::stoi(std::string(line.substr(8, end - 8)));
}

// `word` with each whole-word `name` (no word character on either side) as `value`.
std::string ReplaceWord(const std::string& word, std::string_view name, const std::string& value)
{
    std::string out;
    std::size_t from = 0;
    for (std::size_t at = word.find(name); at != std::string::npos; at = word.find(name, at + 1)) {
        const std::size_t end = at + name.size();
        if (at < from || (at > 0 && IsWord(word[at - 1])) || (end < word.size() && IsWord(word[end]))) {
            continue;
        }
        out += word.substr(from, at - from) + value;
        from = end;
    }
    return out + word.substr(from);
}

} // namespace

Command ShellWords(std::string_view line)
{
    Command words;
    std::string word;
    bool inWord = false;
    for (std::size_t at = 0; at < line.size(); ++at) {
        const char c = line[at];
        if (tools::IsBlank(static_cast<unsigned char>(c))) {
            if (inWord) {
                words.push_back(word);
                word.clear();
                inWord = false;
            }
        } else if (c == '\\') {
            if (++at == line.size()) {
                throw std::invalid_argument("no escaped character");
            }
            word += line[at];
            inWord = true;
        } else if (c == '\'') {
            const std::size_t close = line.find('\'', at + 1);
            if (close == std::string_view::npos) {
                throw std::invalid_argument("no closing quotation");
            }
            word += line.substr(at + 1, close - at - 1);
            at = close;
            inWord = true;
        } else if (c == '"') {
            for (++at;; ++at) {
                if (at == line.size()) {
                    throw std::invalid_argument("no closing quotation");
                }
                if (line[at] == '"') {
                    break;
                }
                if (line[at] == '\\' && at + 1 < line.size() && (line[at + 1] == '"' || line[at + 1] == '\\')) {
                    ++at;
                }
                word += line[at];
            }
            inWord = true;
        } else {
            word += c;
            inWord = true;
        }
    }
    if (inWord) {
        words.push_back(word);
    }
    return words;
}

std::map<int, std::vector<Command>> GuideCommands(const std::string& text)
{
    std::map<int, std::vector<Command>> steps;
    // the numbered step the line is in, if any (two plain values: gcc 13 -O2 takes a std::optional<int> read only
    // under its has_value() for one that may be uninitialised, -Wmaybe-uninitialized)
    bool inStep = false;
    int step = 0;
    std::optional<std::vector<std::string>> fence;
    bool commands = false;
    for (const std::string& line : tools::SplitLines(text)) {
        if (const std::optional<int> heading = StepHeading(line)) {
            inStep = true;
            step = *heading;
            continue;
        }
        if (StartsWith(line, "## ")) {
            inStep = false;
        }
        const std::string stripped = tools::StripBlanks(line);
        if (StartsWith(stripped, "```")) {
            if (!fence) {
                fence.emplace();
                commands = stripped == "```";
            } else {
                if (inStep && commands) {
                    for (const std::string& command : JoinContinued(*fence)) {
                        if (!tools::StripBlanks(command).empty()) {
                            steps[step].push_back(ShellWords(command));
                        }
                    }
                }
                fence.reset();
            }
            continue;
        }
        if (fence) {
            fence->push_back(stripped);
        }
    }
    return steps;
}

Command Substitute(const Command& command, const std::map<std::string, fs::path>& paths)
{
    Command out;
    for (std::string word : command) {
        for (const std::string_view name : kPlaceholders) {
            word = ReplaceWord(word, name, Generic(paths.at(std::string(name))));
        }
        if (kWindows) {
            for (const std::string_view program : {"server", "dbtool", "worldtool", "assets"}) {
                if (EndsWith(word, "/verity-" + std::string(program))) {
                    word += ".exe";
                }
            }
        }
        out.push_back(word);
    }
    return out;
}

Json AcceptFile(const Json& report)
{
    Json entries = Json::Array();
    std::vector<std::string> seen;
    const Json* issues = report.find("issues");
    for (const Json& issue : issues != nullptr ? issues->items : std::vector<Json>{}) {
        const Json* severity = issue.find("severity");
        if (severity == nullptr || severity->text != "loss") {
            continue;
        }
        Json entry = Json::Object();
        for (const std::string key : {"code", "file", "table", "key", "field"}) {
            if (const Json* value = issue.find(key)) {
                entry.set(key, *value);
            }
        }
        const std::string text = tools::WriteJson(entry);
        if (std::find(seen.begin(), seen.end(), text) == seen.end()) {
            seen.push_back(text);
            entries.push(std::move(entry));
        }
    }
    const Json* tool = report.find("tool");
    return Object({{"format", Json::Integer(1)},
                   {"tool", tool != nullptr ? *tool : Json::Null()},
                   {"accept", std::move(entries)}});
}

Command WithAcceptFile(const Command& command)
{
    Command out;
    for (const std::string& word : command) {
        if (word == "--accept-loss") {
            out.insert(out.end(), {"--accept-loss-file", "WORK_DIR/" + std::string(kAcceptFile)});
        } else {
            out.push_back(word);
        }
    }
    return out;
}

int Scripted(const fs::path& repo, const fs::path& box, bool server, bool writeExpected,
             const std::optional<std::string>& half, const Print& print)
{
    const std::map<std::string, fs::path> paths = {{"TOOLS", box / "tools"},
                                                   {"SERVER", box / "server"},
                                                   {"SOURCE_DIR", box / "eoserv"},
                                                   {"BASE_DIR", box / "gameserver"},
                                                   {"NEW_DIR", box / PathOf(std::string(kNewName))},
                                                   {"WORK_DIR", box / "work"},
                                                   {"CLIENT_DIR", box / "client"},
                                                   {"ASSETS_DIR", box / "site" / "assets"}};
    const fs::path work = paths.at("WORK_DIR");
    const fs::path newFolder = paths.at("NEW_DIR");
    fs::create_directories(work);
    auto steps = GuideCommands(tools::ReadTextFile(box / "docs" / "MIGRATING_FROM_EOSERV.md"));
    std::vector<std::string> failed;

    const auto step = [&](const std::string& label, const Command& command, int want, const fs::path& folder) {
        ToolOptions options;
        options.folder = folder;
        const ToolRun done = RunTool(Substitute(command, paths), options);
        const std::vector<std::string> err = tools::SplitLines(tools::StripBlanks(done.err));
        const std::vector<std::string> out = tools::SplitLines(tools::StripBlanks(done.out));
        const std::string last = !err.empty() ? err.back() : !out.empty() ? out.back() : "";
        const bool ok = done.code == want;
        const std::string code = std::to_string(done.code);
        print(std::string(ok ? "PASS   " : "FAIL   ") + " " + label + ": exit " + code + " (the guide's step gives " +
              std::to_string(want) + "): " + last + "\n");
        if (!ok) {
            failed.push_back(label);
            const auto tail = [](const std::string& text) {
                return text.size() > 2000 ? text.substr(text.size() - 2000) : text;
            };
            print(tail(done.out) + tail(done.err) + "\n");
        }
        const bool said = EndsWithExit(done);
        print(std::string(said ? "PASS   " : "FAIL   ") + " " + label + ": its last line is exit " + code + "\n");
        if (!said) {
            failed.push_back(label + ": no exit line");
        }
        return ok;
    };

    const int worldLosses =
        writeExpected || ReadJsonFile(ExpectedWorldFile(repo)).find("losses")->members.size() > 0 ? 3 : 0;
    if (steps[3].size() != 1 || steps[4].size() != 2) {
        print("FAIL    the guide: step 3 must hold one command and step 4 two (dry run, import)\n");
        return 1;
    }
    step("step 3, --check", steps[3][0], worldLosses, box);
    step("step 4, --dry-run", steps[4][0], worldLosses, box);
    if (!step("step 4, import", steps[4][1], 0, box)) {
        return 1;
    }
    for (const char* folder : {"data", "logs"}) {
        fs::create_directories(newFolder / folder);
    }
    const bool hasServer = server && fs::is_directory(box / "server");
    const Json manifest = ReadJsonFile(box / "sandbox.json");
    const Json* database = manifest.find("database");
    const bool hasDatabase = database != nullptr && database->kind == Json::Kind::String && !database->text.empty();
    const bool whole = half.value_or(hasDatabase && hasServer ? "whole" : "world") == "whole";
    if (whole && !(hasDatabase && hasServer)) {
        print("FAIL    the whole move needs a sandbox with a database and server/ (migration-sandbox --server-bin "
              "or --server-package)\n");
        return 1;
    }
    if (hasServer) {
        step("step 5, setup", steps[5].at(0), 0, newFolder);
    }
    if (whole) {
        if (steps[6].size() != 2 || steps[7].size() != 1 || steps[8].size() != 1) {
            print("FAIL    the guide: step 6 must hold two commands (--check, --dry-run), step 7 one and step 8 one\n");
            return 1;
        }
        const int dbLosses =
            writeExpected || ReadJsonFile(ExpectedDatabaseFile(repo)).find("losses")->members.size() > 0 ? 3 : 0;
        step("step 6, --check", steps[6][0], dbLosses, newFolder);
        step("step 6, --dry-run", steps[6][1], dbLosses, newFolder);
        WriteJsonFile(work / PathOf(std::string(kAcceptFile)), AcceptFile(ReadJsonFile(work / "db-dry-run.json")));
        if (!step("step 7, import with the operator's --accept-loss-file", WithAcceptFile(steps[7][0]), 0, newFolder)) {
            return 1;
        }
        step("step 8, verify-import", steps[8][0], 0, newFolder);
    }
    if (writeExpected) {
        WriteJsonFile(ExpectedWorldFile(repo), ObservedWorld(box, newFolder));
        print("wrote " + Utf8(ExpectedWorldFile(repo)) + "\n");
        if (whole) {
            WriteJsonFile(ExpectedDatabaseFile(repo), ObservedDatabase(work / "db-dry-run.json"));
            print("wrote " + Utf8(ExpectedDatabaseFile(repo)) + "\n");
        }
        return failed.empty() ? 0 : 1;
    }
    const Results results = Accept(repo, box, std::nullopt, server, whole, print);
    for (const std::string& name : results.Failed()) {
        failed.push_back(name);
    }
    std::string names;
    for (const std::string& name : failed) {
        names += (names.empty() ? "" : ", ") + name;
    }
    print("scripted: " + (failed.empty() ? std::string("OK") : "FAIL (" + names + ")") + SkippedNote(results) + "\n");
    return failed.empty() ? 0 : 1;
}

int ScriptedCommand(const std::vector<std::string>& args)
{
    const Arguments options(args, {"--sandbox", "--half"}, {"--no-server", "--write-expected"});
    if (options.help) {
        PrintOut("usage: verity-flow migration-scripted --sandbox DIR [--half world|whole] [--no-server] "
                 "[--write-expected]\n"
                 "Run from the repository's root. --half: whole (the default with a database and server/) or world.\n");
        return 0;
    }
    const std::optional<std::string> half = options.Value("--half");
    if (half && *half != "world" && *half != "whole") {
        throw std::invalid_argument("--half: invalid choice: '" + *half + "' (choose from 'world', 'whole')");
    }
    const fs::path given = options.RequiredPath("--sandbox");
    if (!fs::is_regular_file(given / "sandbox.json")) {
        std::fputs(("migration-scripted: " + Utf8(given) + " is not a sandbox (no sandbox.json)\n").c_str(), stderr);
        return 2;
    }
    const fs::path box = fs::canonical(given);
    if (fs::exists(box / PathOf(std::string(kNewName)))) {
        std::fputs(("migration-scripted: " + Utf8(box / PathOf(std::string(kNewName))) + " exists: use a new sandbox\n")
                       .c_str(),
                   stderr);
        return 2;
    }
    const fs::path repo = fs::current_path();
    if (!fs::is_regular_file(ExpectedWorldFile(repo))) {
        throw FlowError("no tests/migration here: run from the repository's root");
    }
    return Scripted(repo, box, !options.Flag("--no-server"), options.Flag("--write-expected"), half);
}

} // namespace verity::flows::migration
