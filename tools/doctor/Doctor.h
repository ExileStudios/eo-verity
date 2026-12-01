// verity-doctor: checks what building and testing EO Verity needs, and says how to get what is missing.
//
// Parts: server, client-native (Windows only), client-web, e2e, release, or all. The default is what verity-test
// builds: server and client-native on Windows, server and client-web elsewhere; the browser flows (e2e) and the
// packages (release) are asked for by name. Each tool is looked for only where the build itself looks: PATH, the
// variable the build reads (VERITY_LLVM, VERITY_EMSDK, VCPKG_ROOT, VERITY_BROWSER) and that variable's documented
// default. Nothing is downloaded, installed or searched for, and the only programs run are the tools
// themselves, asked for their --version. The exit code is 1 when a tool a chosen part needs is missing or too old.
//
// It also lists the inputs from outside the repository (an operator's own game data, the archived source, the 1.0.0
// packages), whether each is set, and what runs without it: those never make the exit code 1.
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace verity::doctor {

// What the checks may look at: the real machine (SystemProbe), or a made-up one in the tests.
class Probe {
public:
    virtual ~Probe() = default;
    // An environment variable, or nullopt when it is not set.
    virtual std::optional<std::string> env(const std::string& name) const = 0;
    // Where `program` runs from on PATH, or nullopt.
    virtual std::optional<std::string> which(const std::string& program) const = 0;
    virtual bool exists(const std::string& path) const = 0;
    virtual std::string read(const std::string& path) const = 0;
    // What the command prints on stdout and stderr; empty when it cannot run.
    virtual std::string output(const std::vector<std::string>& command) const = 0;
    // The repository's folder.
    virtual std::string repo() const = 0;
};

// This machine, the repository being `repo`.
class SystemProbe final : public Probe {
public:
    explicit SystemProbe(std::string repo) : repo_(std::move(repo)) {}
    std::optional<std::string> env(const std::string& name) const override;
    std::optional<std::string> which(const std::string& program) const override;
    bool exists(const std::string& path) const override;
    std::string read(const std::string& path) const override;
    std::string output(const std::vector<std::string>& command) const override;
    std::string repo() const override { return repo_; }

private:
    std::string repo_;
};

inline constexpr const char* kParts[] = {"server", "client-native", "client-web", "e2e", "release"};

// One check's result: the parts that need it, whether it passed, what was found, how to get it.
struct Result {
    std::string name;
    std::vector<std::string> parts;
    bool ok = false;
    std::string found;
    std::string hint;
    bool optional = false;                  // reported, never failing the run
    std::vector<std::string> packages = {}; // the system packages that install it, for the one combined install line
};

// The version a program printed: the first `major.minor[.patch]` in it, the patch 0 when absent.
std::optional<std::vector<int>> VersionOf(const std::string& text);

// The system the install commands are written for. On Linux, the package manager comes from /etc/os-release: its ID
// and ID_LIKE (debian, ubuntu: apt; fedora, rhel: dnf; arch: pacman), else Other and the packages' usual names.
enum class System { Windows, Linux, MacOS };
enum class Packages { Winget, Apt, Dnf, Pacman, Brew, Other };
struct Host {
    System system = System::Windows;
    Packages packages = Packages::Winget;
    std::string name; // os-release's PRETTY_NAME on Linux, else the system's name
};
// The Linux host an os-release file's text describes (an empty text: Other).
Host LinuxHost(const std::string& osRelease);
// This build's system, and on Linux the probe's /etc/os-release (or /usr/lib/os-release).
Host HostOf(const Probe& probe);

// What an install command is for.
enum class Need {
    CMake,
    Ninja,
    Gcc,        // g++: the linux-gcc presets, and the compiler vcpkg builds the dependencies with
    Clang,      // clang++: linux-clang (verity-test, verity-check) on Linux, AppleClang on macOS
    VcpkgTools, // what vcpkg and its ports run: git, curl, zip, tar, pkg-config, make, autotools (libsodium), perl
    Vcpkg,
    Node,
    Emsdk,
    Quadmath,
    Docker,
};
// The system packages that install `need` on `host` (none on Windows, or for what comes from git), and the exact
// command for `need` there: the package manager's install line, then the steps no package covers.
std::vector<std::string> PackagesFor(Need need, const Host& host);
std::string InstallHint(Need need, const Host& host);
// The package manager's install line for `packages` ("" when there are none, or on Windows).
std::string InstallLine(const Host& host, const std::vector<std::string>& packages);

// Every check, in the order they are reported.
std::vector<Result> Checks(const Probe& probe);

// The required checks that the given parts need and that failed.
std::vector<Result> MissingFor(const Probe& probe, const std::vector<std::string>& parts);

// The exact fix for a clang-cl the server presets cannot find, with `llvm` the client's LLVM folder.
std::string ClangClHint(const std::string& llvm);

// A build folder whose CMakeCache.txt names a compiler that does not resolve now: the folder, the entry, and why.
struct StaleCache {
    std::string folder;
    std::string entry;
    std::string why;
};
std::vector<StaleCache> StaleCaches(const Probe& probe, const std::vector<std::string>& folders);

// The inputs no clone has: the variable, what it is, and what runs without it.
struct Input {
    const char* name;
    const char* what;
    const char* without;
};
const std::vector<Input>& Inputs();

// The report for `args` (--for part,part); `code` is its exit code. Throws std::invalid_argument for a command line
// it does not take.
struct Report {
    int code = 0;
    std::string text;
};
Report Diagnose(const std::vector<std::string>& args, const Probe& probe);
std::string Usage();

} // namespace verity::doctor
