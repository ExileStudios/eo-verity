// What the flows share: their command lines, their JSON results, and the server folder's scratch databases (made with
// verity-dbtool; Sqlite.h reads them back).
#pragma once

#include "Net.h"
#include "Sqlite.h"

#include "verity/tools/Json.h"
#include "verity/tools/Process.h"

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace verity::flows {

// A flow's options: `--name VALUE` (or `--name=VALUE`) for each of `values`, `--name` for each of `flags`. Throws
// std::invalid_argument for one it does not take, a value missing, or a required one left out (Required).
class Arguments {
public:
    Arguments(const std::vector<std::string>& args, const std::set<std::string>& values,
              const std::set<std::string>& flags);

    bool Flag(const std::string& name) const;
    std::optional<std::string> Value(const std::string& name) const;
    std::string Value(const std::string& name, const std::string& fallback) const;
    std::string Required(const std::string& name) const;
    // A path option, made absolute against the current folder: the flows start programs in other folders (the server
    // in its --root) and hand them paths built from these, which a relative --root would leave pointing nowhere.
    std::filesystem::path RequiredPath(const std::string& name) const;
    std::optional<std::filesystem::path> Path(const std::string& name) const;
    bool help = false;

private:
    std::map<std::string, std::string> values_;
    std::set<std::string> flags_;
};

// A flow failed in a way its result cannot hold (a server that did not start, a tool that failed): the message, and
// exit code 1.
class FlowError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

std::string Utf8(const std::filesystem::path& path);
std::filesystem::path PathOf(const std::string& utf8);
void Sleep(Seconds seconds);

// Bytes read as Latin-1 (each byte its own code point), as UTF-8 for a JSON string.
std::string Latin1(std::string_view bytes);
// Bytes as lowercase hex digits.
std::string Hex(std::string_view bytes);

using Json = tools::JsonValue;
// json.dumps(value, indent=2, sort_keys=True): the result as the flows print and record it.
std::string ResultText(const Json& value);
// Two results with the same members and values, in any order.
bool SameResult(const Json& a, const Json& b);
// A JSON object from members, in order: Object({{"code", Json::Integer(3)}}).
Json Object(std::vector<std::pair<std::string, Json>> members);

// A verity-dbtool command's success, or FlowError("dbtool <command>: <its output>").
void Dbtool(const std::filesystem::path& dbtool, const std::vector<std::string>& args);

// A tool's run: its exit code and what it wrote, each stream's lines ended with LF (CRLF read as LF, as a text
// stream reads it).
struct ToolRun {
    int code = 0;
    std::string out;
    std::string err;
};
struct ToolOptions {
    std::string input;                               // written to its stdin, which is then closed
    const tools::Environment* environment = nullptr; // null: this process's
    std::filesystem::path folder;                    // where it runs; empty: this process's folder
    Seconds timeout = Seconds(600);                  // then it is killed and the run is a FlowError
};
// Runs `args` (the program, then its arguments) at Idle priority with no console window.
ToolRun RunTool(const std::vector<std::string>& args, const ToolOptions& options = {});

// Removes a file or a folder with what it holds, if it is there.
void Remove(const std::filesystem::path& path);
// A new, empty folder in the system's temporary folder, its name `prefix` and a random number.
std::filesystem::path TemporaryFolder(const std::string& prefix);
// `from` copied to `to`, leaving out every file and folder, at any depth, whose name `skip` says so.
void CopyFolder(const std::filesystem::path& from, const std::filesystem::path& to,
                const std::function<bool(const std::string& name)>& skip);

// Runs `steps`, then `cleanup` whatever happened (a server's stop, a file's removal), as a try/finally does.
template <class Steps, class Cleanup> void Finally(Steps&& steps, Cleanup&& cleanup)
{
    try {
        steps();
    } catch (...) {
        cleanup();
        throw;
    }
    cleanup();
}

// The flows that check many things: one PASS or FAIL line per check, as it is made, and the failed ones kept.
class Checks {
public:
    // Prints "PASS what" or "FAIL what"; returns `ok`.
    bool operator()(bool ok, const std::string& what);
    const std::vector<std::string>& failures() const { return failures_; }
    // A line of its own ("SKIPPED: ...", "note: ...").
    static void Line(const std::string& text);

private:
    std::vector<std::string> failures_;
};

// A flow: its name, what it does in one line, and what runs it (its options, the output for its lines).
struct FlowCommand {
    std::string name;
    std::string summary;
    std::function<int(const std::vector<std::string>&)> run;
};

} // namespace verity::flows
