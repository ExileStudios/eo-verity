// Child processes for the developer tools (the gate, the test runner, the release): a program run with its arguments,
// in a folder, with an environment, at the lowest CPU priority and with no console window, its stdout and stderr
// read as they come, together.
#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace verity::tools {

// Environment names compare as the system compares them: ignoring ASCII case on Windows, exactly elsewhere.
struct EnvironmentNameLess {
    bool operator()(const std::string& a, const std::string& b) const;
};
using Environment = std::map<std::string, std::string, EnvironmentNameLess>;

// This process's environment (UTF-8).
Environment CurrentEnvironment();

// Where `name` runs from: itself when it holds a folder, else the first match on `env`'s PATH (with each PATHEXT
// extension on Windows), as a shell finds it; nullopt when there is none.
std::optional<std::filesystem::path> FindProgram(const std::string& name, const Environment& env);

struct RunOptions {
    std::filesystem::path folder;              // where it runs; empty: this process's folder
    const Environment* environment = nullptr;  // null: this process's
    bool lowPriority = true;                   // Idle on Windows, nice 19 elsewhere; no console window on Windows
    std::function<void(std::string_view)> out; // each piece of its merged stdout and stderr, as it comes
    // Windows only: the command line as it is, for cmd.exe, whose quoting is its own; `arguments` then names only the
    // program
    std::optional<std::string> windowsCommandLine;
};

// Runs `arguments` (the program, then its arguments; the program is looked up with FindProgram) and returns its exit
// code (on POSIX, minus the signal's number when a signal ended it); stdin is the null device. Throws
// std::runtime_error when it cannot be started.
int RunProcess(const std::vector<std::string>& arguments, const RunOptions& options);

// The same, keeping the output.
struct ProcessOutput {
    int code;
    std::string output;
};
ProcessOutput CaptureProcess(const std::vector<std::string>& arguments, RunOptions options = {});

// The command as a log shows it: the arguments joined with spaces, a long list (a formatter's files) cut.
std::string ShownCommand(const std::vector<std::string>& arguments);

// The environment a Visual Studio vcvars*.bat sets up: `env` with what `vcvars` adds and changes (Windows only;
// elsewhere `env` as it is). Throws std::runtime_error when the batch file fails.
Environment VcvarsEnvironment(const std::filesystem::path& vcvars, Environment env);

// This program's own file (its absolute path).
std::filesystem::path ProgramPath();

// Runs this process itself at the lowest CPU priority: Idle on Windows, nice 19 elsewhere.
void LowerOwnPriority();

// On Windows, `env` with the MSVC x64 environment (vcvars64.bat of the latest Visual Studio, by vswhere) when it has
// none yet (no VCINSTALLDIR); `env` as it is elsewhere. Throws std::runtime_error when Visual Studio is not found.
Environment WithMsvcEnvironment(Environment env);

} // namespace verity::tools
