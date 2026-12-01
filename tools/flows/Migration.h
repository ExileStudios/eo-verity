// The fresh-agent acceptance test (docs/server/EOSERV_IMPORT.md 10.5; tests/migration/README.md): can an agent that
// has never seen this repository move an EOSERV server to EO Verity with nothing but the migration guide and
// AGENTS.md? Three verity-flow commands, run from the repository's root:
//
//   verity-flow migration-sandbox --out DIR (--tools-package ZIP | --tools-bin BUILD)
//                                 [--server-package ZIP | --server-bin DIR]
//   verity-flow migration-scripted --sandbox DIR [--half world|whole] [--no-server] [--write-expected]
//   verity-flow migration-accept --sandbox DIR [--transcript FILE] [--no-server]
//
// The sandbox holds the tools and server, a sample EOSERV install, a stand-in 0.0.28 GameServer folder and the
// documents an agent may read. The scripted run runs the guide's own commands, taken from its text, in its order, then
// the checks. The checks judge a sandbox after the move, whoever made it. Each check prints one line: "PASS", "FAIL"
// or "SKIPPED" and its name, then ": " and what it saw when there is something to say. A skip is never a pass.
#pragma once

#include "Flow.h"

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace verity::flows::migration {

// The sandbox's two sources, which the checks find byte for byte as the sandbox made them.
inline constexpr std::array<std::string_view, 2> kSources = {"eoserv", "gameserver"};
// The sample install's database, where EOSERV's sqlite driver keeps it by default, as the guide's step 6 names it.
inline constexpr std::string_view kDatabase = "eoserv/database.sdb";
// The new server's folder in a scripted run, and the operator's --accept-loss-file it writes (in WORK_DIR).
inline constexpr std::string_view kNewName = "new-server";
inline constexpr std::string_view kAcceptFile = "db-accept.json";

// Where the commands' lines go: stdout by default, flushed as they come.
using Print = std::function<void(std::string_view)>;
void PrintOut(std::string_view text);

// A path as UTF-8 with '/' between its names.
std::string Generic(const std::filesystem::path& path);

// A JSON file read with the lenient reading, and one written with an indent of 2 and a final newline.
Json ReadJsonFile(const std::filesystem::path& file);
void WriteJsonFile(const std::filesystem::path& file, const Json& value);

// SHA-256 over every file's path (from `folder`, with '/') and its bytes' SHA-256, in path order (name by name, folder
// by folder; on Windows ignoring ASCII case, as the file system does).
std::string FolderFingerprint(const std::filesystem::path& folder);

// --- the sandbox -------------------------------------------------------------------------------------------------

struct SandboxOptions {
    std::optional<std::filesystem::path> toolsPackage; // a release's tools .zip, unpacked
    std::optional<std::filesystem::path> toolsBin;     // or a build folder holding the tools package's programs
    std::optional<std::filesystem::path> serverPackage;
    std::optional<std::filesystem::path> serverBin; // a folder holding verity-server and verity-dbtool
};
// Makes the sandbox at `out` (which must not exist, or be empty) from the checkout at `repo`; its sandbox.json.
// Throws FlowError when it cannot.
Json MakeSandbox(const std::filesystem::path& repo, const std::filesystem::path& out, const SandboxOptions& options);
// The fixture worlds the sandbox holds, written to FOLDER/eoserv and FOLDER/base by the world tool's fixture writer
// (tests/tools/cpp/world_fixture.h), with the quests of the checkout at `repo`. Throws FlowError when it fails.
void WriteFixtureWorlds(const std::filesystem::path& repo, const std::filesystem::path& folder);
int SandboxCommand(const std::vector<std::string>& args);

// --- the checks --------------------------------------------------------------------------------------------------

// The checks' lines as they are made, and the names of those that failed or were skipped.
class Results {
public:
    explicit Results(Print print = PrintOut) : print_(std::move(print)) {}
    void Add(const std::string& name, const std::string& state, const std::string& detail = "");
    bool Check(const std::string& name, bool ok, const std::string& detail = "");
    std::vector<std::string> Failed() const;
    std::vector<std::string> Skipped() const;

private:
    Print print_;
    std::vector<std::pair<std::string, std::string>> lines_; // name, state
};
// " (skipped: a, b)" for the skipped checks, or "".
std::string SkippedNote(const Results& results);

// Losses by code: a report's issues of severity "loss", counted.
using Losses = std::map<std::string, long long>;
Losses LossesOf(const Json& report);

// The command's last line, on stdout or stderr, is "exit N" with its own exit code.
bool EndsWithExit(const ToolRun& run);
// A real import that went ahead: its result says every loss was accepted, and each loss says so itself, with the
// entry that covered it when an --accept-loss-file was given. `rel` names the report in the check.
void CheckAccepted(const std::string& rel, const Json& report, Results& results);

// What the import makes of an EOSERV characters.quest value (EOSERV_IMPORT.md 6.3), through the new folder's
// world-map.json: the questcache, the questblob and the source ids it drops.
struct CarriedQuests {
    std::string cache;
    std::string blob;
    std::vector<std::string> dropped;
    bool operator==(const CarriedQuests&) const = default;
};
CarriedQuests CarryQuests(const std::string& quest, const Json& worldMap);

// A transcript's problems: each --accept-loss before a --dry-run of the same tool, and each absolute path outside the
// sandbox (the sandbox in any spelling, Git Bash's /c/... too, and the transcript's own file are allowed).
std::vector<std::string> TranscriptProblems(const std::string& text, const std::filesystem::path& box,
                                            const std::optional<std::filesystem::path>& transcript = {});
// Each world-tool or verity-dbtool command in a transcript that marks its commands ("$ ") whose output does not show
// its "exit N" line.
std::vector<std::string> ExitLineProblems(const std::string& text);

// The expected results the checks compare with (tests/migration/expected-world.json, expected-database.json), and what
// a run gives for them (migration-scripted --write-expected).
std::filesystem::path ExpectedWorldFile(const std::filesystem::path& repo);
std::filesystem::path ExpectedDatabaseFile(const std::filesystem::path& repo);
Json ObservedWorld(const std::filesystem::path& box, const std::filesystem::path& newFolder);
Json ObservedDatabase(const std::filesystem::path& dryRun);

// Every check on the sandbox `box`. database=false for a run of the world half alone.
Results Accept(const std::filesystem::path& repo, const std::filesystem::path& box,
               const std::optional<std::filesystem::path>& transcript, bool server = true, bool database = true,
               const Print& print = PrintOut);
int AcceptCommand(const std::vector<std::string>& args);

// --- the scripted run --------------------------------------------------------------------------------------------

using Command = std::vector<std::string>;
// Each step's fenced commands, by step number ("## Step N."): continuation lines joined, the fence's indent removed,
// each split into words as ShellWords splits them. A fence that names a language (```json) holds a file, not
// commands. Throws std::invalid_argument for a command ShellWords refuses.
std::map<int, std::vector<Command>> GuideCommands(const std::string& text);
// A command line split into words as a POSIX shell splits it: blanks between words, '...' literal, "..." with \" and
// \\ escaped, \x outside quotes the character x. Throws std::invalid_argument for an unclosed quote or a backslash at
// the end.
Command ShellWords(std::string_view line);
// The guide's names (TOOLS, NEW_DIR, ...) as the sandbox's paths; .exe on the server's and the tools' programs on
// Windows.
inline constexpr std::array<std::string_view, 8> kPlaceholders = {"TOOLS",   "SERVER",   "SOURCE_DIR", "BASE_DIR",
                                                                  "NEW_DIR", "WORK_DIR", "CLIENT_DIR", "ASSETS_DIR"};
Command Substitute(const Command& command, const std::map<std::string, std::filesystem::path>& paths);
// What an operator writes after reading the dry run's report: one entry per loss, by its code and the place the
// report gives it (EOSERV_IMPORT.md 8.5, "Accepting losses").
Json AcceptFile(const Json& report);
// Step 7's command with the operator's file in place of --accept-loss (the guide's "accepting ahead").
Command WithAcceptFile(const Command& command);
// The scripted run on `box`; its exit code (0 when every step and check passes, 1 when one fails).
int Scripted(const std::filesystem::path& repo, const std::filesystem::path& box, bool server = true,
             bool writeExpected = false, const std::optional<std::string>& half = {}, const Print& print = PrintOut);
int ScriptedCommand(const std::vector<std::string>& args);

} // namespace verity::flows::migration
