#include "Doctor.h"

#include "verity/tools/Process.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string_view>

namespace verity::doctor {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr bool kWindows = true;
constexpr char kSeparator = '\\';
#else
constexpr bool kWindows = false;
constexpr char kSeparator = '/';
#endif

constexpr std::size_t kMaxRepoPath = 80;
// The browsers tests/e2e/lib/browser.mjs tries when VERITY_BROWSER is not set.
constexpr const char* kBrowsers[] = {
    "C:/Program Files/Google/Chrome/Application/chrome.exe",
    "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe",
    "C:/Program Files/Microsoft/Edge/Application/msedge.exe",
};
// The vcvars32.bat files verity-clientdev build tries when VERITY_VCVARS is not set.
constexpr const char* kVcvars[] = {
    "C:/Program Files/Microsoft Visual Studio/18/Community/VC/Auxiliary/Build/vcvars32.bat",
    "C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Auxiliary/Build/vcvars32.bat",
};

using Parts = std::vector<std::string>;
using Version = std::vector<int>;

Parts AllParts()
{
    return Parts(std::begin(kParts), std::end(kParts));
}

// `base` and `names` joined by the system's separator, as the build names its files.
std::string Join(std::string base, std::initializer_list<std::string_view> names)
{
    for (const std::string_view name : names) {
        if (!base.empty() && base.back() != '/' && base.back() != '\\') {
            base.push_back(kSeparator);
        }
        base.append(name);
    }
    return base;
}

std::string Show(const std::optional<Version>& version)
{
    if (!version) {
        return "unknown version";
    }
    std::string text;
    for (const int part : *version) {
        text += (text.empty() ? "" : ".") + std::to_string(part);
    }
    return text;
}

std::string Value(const Probe& p, const std::string& name, const std::string& fallback = "")
{
    return p.env(name).value_or(fallback);
}

// A program on PATH, asked for its version: at least `minimum`, or exactly it.
Result Tool(const Probe& p, const std::string& name, Parts parts, const std::string& program, const Version& minimum,
            const std::string& hint, bool exact = false, bool optional = false)
{
    const auto path = p.which(program);
    if (!path) {
        return {name, std::move(parts), false, program + " not on PATH", hint, optional};
    }
    const auto version = VersionOf(p.output({*path, "--version"}));
    bool good = false;
    if (version) {
        good = exact ? Version(version->begin(), version->begin() + static_cast<std::ptrdiff_t>(std::min(
                                                                        version->size(), minimum.size()))) == minimum
                     : *version >= minimum;
    }
    const std::string need = (exact ? "exactly " : "at least ") + Show(minimum);
    return {name, std::move(parts), good, Show(version) + " at " + *path + (good ? "" : " (needs " + need + ")"),
            hint, optional};
}

// The checkout path's length in characters (Windows only: the native build's MAX_PATH).
[[maybe_unused]] std::size_t CharactersOf(const std::string& utf8)
{
    return static_cast<std::size_t>(
        std::count_if(utf8.begin(), utf8.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

bool StartsWithDrive(const std::string& path)
{
    return path.size() >= 3 && ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) &&
           path[1] == ':' && path[2] == '/';
}

} // namespace

std::optional<std::string> SystemProbe::env(const std::string& name) const
{
    const tools::Environment environment = tools::CurrentEnvironment();
    const auto it = environment.find(name);
    return it == environment.end() ? std::nullopt : std::optional<std::string>(it->second);
}

std::optional<std::string> SystemProbe::which(const std::string& program) const
{
    const auto found = tools::FindProgram(program, tools::CurrentEnvironment());
    if (!found) {
        return std::nullopt;
    }
    const std::u8string utf8 = found->u8string();
    return std::string(utf8.begin(), utf8.end());
}

bool SystemProbe::exists(const std::string& path) const
{
    std::error_code ignored;
    return fs::exists(fs::path(std::u8string(path.begin(), path.end())), ignored);
}

std::string SystemProbe::read(const std::string& path) const
{
    return tools::ReadFile(fs::path(std::u8string(path.begin(), path.end())));
}

std::string SystemProbe::output(const std::vector<std::string>& command) const
{
    try {
        tools::RunOptions options;
        options.lowPriority = true;
        return tools::CaptureProcess(command, options).output;
    } catch (const std::exception&) {
        return "";
    }
}

std::optional<std::vector<int>> VersionOf(const std::string& text)
{
    auto digits = [&](std::size_t at) {
        std::size_t end = at;
        while (end < text.size() && tools::IsDigit(static_cast<unsigned char>(text[end]))) {
            ++end;
        }
        return end;
    };
    auto number = [&](std::size_t from, std::size_t to) {
        int value = 0;
        for (std::size_t i = from; i < to; ++i) {
            value = value > 99999999 ? value : value * 10 + (text[i] - '0');
        }
        return value;
    };
    for (std::size_t at = 0; at < text.size(); ++at) {
        const std::size_t majorEnd = digits(at);
        if (majorEnd == at || majorEnd >= text.size() || text[majorEnd] != '.') {
            continue;
        }
        const std::size_t minorEnd = digits(majorEnd + 1);
        if (minorEnd == majorEnd + 1) {
            continue;
        }
        Version version{number(at, majorEnd), number(majorEnd + 1, minorEnd), 0};
        if (minorEnd < text.size() && text[minorEnd] == '.') {
            const std::size_t patchEnd = digits(minorEnd + 1);
            if (patchEnd > minorEnd + 1) {
                version[2] = number(minorEnd + 1, patchEnd);
            }
        }
        return version;
    }
    return std::nullopt;
}

std::string ClangClHint(const std::string& llvm)
{
    std::string bin = Join(llvm, {"bin"});
    std::replace(bin.begin(), bin.end(), '\\', '/');
    const std::string bash =
        StartsWithDrive(bin) ? "/" + std::string(1, static_cast<char>(bin[0] | 0x20)) + bin.substr(2) : bin;
    return "put the bin folder of LLVM 20 or newer first on PATH; the client's LLVM 23.1.5 (VERITY_LLVM, default "
           "C:/Tools/llvm-23.1.5) will do. PowerShell: $env:PATH = \"" +
           bin + ";$env:PATH\"   Git Bash: export PATH=\"" + bash + ":$PATH\"   For good: add " + bin +
           " to the user PATH. The server presets name the compiler clang-cl and find it on PATH only "
           "(CMakePresets.json; docs/server/BUILD.md)";
}

std::vector<StaleCache> StaleCaches(const Probe& probe, const std::vector<std::string>& folders)
{
    // A completed configure records each compiler it found, by its full path, in CMakeFiles/<CMake's version>/
    // CMake<C|CXX>Compiler.cmake. A bare name in the cache with no such record means the last configure never got that
    // far (CMake drops a cache whose compiler changes, then stops when the new one is not found). A bare name beside
    // the record is the preset's own value (`cmake --preset` on a configured folder leaves it UNINITIALIZED): usable.
    std::vector<StaleCache> found;
    for (const std::string& folder : folders) {
        const std::string cache = Join(folder, {"CMakeCache.txt"});
        if (!probe.exists(cache)) {
            continue;
        }
        std::map<std::string, std::string> entries; // NAME -> value, for the NAME:TYPE=value lines
        for (const std::string& raw : tools::SplitLines(probe.read(cache))) {
            const std::string line = tools::StripBlanks(raw);
            const std::size_t colon = line.find(':');
            const std::size_t equals = line.find('=', colon == std::string::npos ? 0 : colon);
            if (colon == std::string::npos || equals == std::string::npos || equals == colon + 1) {
                continue;
            }
            const std::string type = line.substr(colon + 1, equals - colon - 1);
            if (std::all_of(type.begin(), type.end(), [](char c) { return c >= 'A' && c <= 'Z'; })) {
                entries[line.substr(0, colon)] = tools::StripBlanks(line.substr(equals + 1));
            }
        }
        const std::string version = entries["CMAKE_CACHE_MAJOR_VERSION"] + "." + entries["CMAKE_CACHE_MINOR_VERSION"] +
                                    "." + entries["CMAKE_CACHE_PATCH_VERSION"];
        for (const char* language : {"C", "CXX"}) {
            const std::string value = entries[std::string("CMAKE_") + language + "_COMPILER"];
            if (value.empty()) {
                continue;
            }
            const std::string entry = std::string("CMAKE_") + language + "_COMPILER = " + value;
            if (!fs::path(std::u8string(value.begin(), value.end())).is_absolute() && value[0] != '/') {
                const std::string record =
                    Join(folder, {"CMakeFiles", version, std::string("CMake") + language + "Compiler.cmake"});
                if (!probe.exists(record)) {
                    found.push_back({folder, entry,
                                     "a bare name: the last configure stopped before it found the "
                                     "compiler"});
                }
            } else if (!probe.exists(value)) {
                found.push_back({folder, entry, "that file is gone"});
            }
        }
    }
    return found;
}

std::vector<Result> Checks(const Probe& p)
{
    std::vector<Result> results;
    const Parts builds{"server", "client-native", "client-web", "release"};
    results.push_back(Tool(p, "CMake", builds, "cmake", {3, 28},
                           kWindows ? "winget install Kitware.CMake"
                                    : "your package manager's cmake (3.28 or newer), or https://cmake.org/download/"));
    results.push_back(Tool(p, "Ninja", builds, "ninja", {1, 10},
                           kWindows ? "winget install Ninja-build.Ninja" : "your package manager's ninja-build"));

    // The server: vcpkg and a compiler of its presets (CMakePresets.json).
    const std::string vcpkgRoot = Value(p, "VCPKG_ROOT");
    const std::string vcpkg = vcpkgRoot.empty() ? "" : Join(vcpkgRoot, {kWindows ? "vcpkg.exe" : "vcpkg"});
    const bool haveVcpkg = !vcpkg.empty() && p.exists(vcpkg);
    results.push_back(
        {"vcpkg (VCPKG_ROOT)",
         {"server", "release"},
         haveVcpkg,
         haveVcpkg ? vcpkg : (vcpkgRoot.empty() ? "VCPKG_ROOT is not set" : "no vcpkg in " + vcpkgRoot),
         std::string(kWindows
                         ? "git clone https://github.com/microsoft/vcpkg C:/vcpkg && C:/vcpkg/bootstrap-vcpkg.bat, "
                           "then set VCPKG_ROOT=C:/vcpkg"
                         : "git clone https://github.com/microsoft/vcpkg ~/vcpkg && ~/vcpkg/bootstrap-vcpkg.sh, "
                           "then export VCPKG_ROOT=~/vcpkg") +
             " (the server's Boost, SQLite, libsodium, spdlog, OpenSSL and GoogleTest come through it; its binary "
             "cache makes a later clone's first build a restore)"});
    const std::string llvm = Value(p, "VERITY_LLVM", "C:/Tools/llvm-23.1.5");
    if constexpr (kWindows) {
        // The server presets name the compiler "clang-cl" (CMakePresets.json), so CMake finds it on PATH alone.
        results.push_back(
            Tool(p, "clang-cl (server presets)", {"server", "release"}, "clang-cl", {20}, ClangClHint(llvm)));
        // SDL3's object paths under build/ are long: a 130-character checkout fails the native build (MAX_PATH).
        const std::size_t length = CharactersOf(p.repo());
        const bool shortEnough = length <= kMaxRepoPath;
        results.push_back({"checkout path length",
                           {"client-native"},
                           shortEnough,
                           std::to_string(length) + " characters" +
                               (shortEnough ? "" : " (at most " + std::to_string(kMaxRepoPath) + ")"),
                           "clone or move the repository to a shorter path, such as C:/src/eo-verity"});
    } else {
        results.push_back(Tool(p, "g++ (server presets)", {"server"}, "g++", {11},
                               "your package manager's g++, and autoconf autoconf-archive automake libtool for "
                               "vcpkg's libsodium (docs/server/BUILD.md)"));
    }

    // The client: LLVM 23.1.5 and Visual Studio for the native build, emsdk 7.0.1 for the web build.
    const std::string clang = Join(llvm, {"bin", kWindows ? "clang.exe" : "clang"});
    const std::string llvmHint = "the LLVM 23.1.5 release's clang+llvm-23.1.5-x86_64-pc-windows-msvc.tar.xz, extracted "
                                 "to C:/Tools/llvm-23.1.5 or to the folder VERITY_LLVM names (client/README.md)";
    if (p.exists(clang)) {
        const auto version = VersionOf(p.output({clang, "--version"}));
        const bool good = version == Version{23, 1, 5};
        results.push_back({"LLVM (VERITY_LLVM)",
                           {"client-native"},
                           good,
                           Show(version) + " at " + llvm + (good ? "" : " (needs 23.1.5)"),
                           llvmHint});
    } else {
        results.push_back({"LLVM (VERITY_LLVM)", {"client-native"}, false, "no clang in " + llvm, llvmHint});
    }
    if constexpr (kWindows) {
        std::optional<std::string> vcvars;
        if (const auto named = p.env("VERITY_VCVARS"); named && !named->empty() && p.exists(*named)) {
            vcvars = named;
        } else {
            for (const char* candidate : kVcvars) {
                if (p.exists(candidate)) {
                    vcvars = candidate;
                    break;
                }
            }
        }
        results.push_back({"Visual Studio (vcvars32.bat)",
                           {"client-native"},
                           vcvars.has_value(),
                           vcvars.value_or("no vcvars32.bat at Visual Studio 18 or 2022 Community's path"),
                           "Visual Studio 2022 or 18 with the C++ workload, or VERITY_VCVARS naming its vcvars32.bat"});
    }
    const std::string emsdk = Value(p, "VERITY_EMSDK", "C:/Tools/emsdk");
    const std::string stamp = Join(emsdk, {"upstream", "emscripten", "emscripten-version.txt"});
    const std::string emHint = "git clone https://github.com/emscripten-core/emsdk, then in it: git checkout 7.0.1, "
                               "python emsdk.py install 7.0.1, python emsdk.py activate 7.0.1; at C:/Tools/emsdk or "
                               "the folder VERITY_EMSDK names";
    if (p.exists(stamp)) {
        const auto version = VersionOf(p.read(stamp));
        const bool good = version == Version{7, 0, 1};
        results.push_back({"Emscripten (VERITY_EMSDK)",
                           {"client-web", "release"},
                           good,
                           Show(version) + " at " + emsdk + (good ? "" : " (needs 7.0.1)"),
                           emHint});
    } else {
        results.push_back(
            {"Emscripten (VERITY_EMSDK)", {"client-web", "release"}, false, "no emsdk 7.0.1 in " + emsdk, emHint});
    }

    // The browser tests.
    results.push_back(Tool(p, "Node.js", {"client-native", "client-web", "e2e"}, "node", {22},
                           kWindows ? "winget install OpenJS.NodeJS" : "Node.js 22 or newer (nodejs.org)"));
    const bool modules = p.exists(Join(p.repo(), {"tests", "e2e", "node_modules", "playwright-core"}));
    results.push_back({"tests/e2e packages",
                       {"e2e"},
                       modules,
                       modules ? "installed" : "tests/e2e/node_modules has no playwright-core",
                       "cd tests/e2e && npm ci"});
    std::string browser = Value(p, "VERITY_BROWSER");
    if (browser.empty()) {
        for (const char* candidate : kBrowsers) {
            if (p.exists(candidate)) {
                browser = candidate;
                break;
            }
        }
    }
    results.push_back({"Chrome or Edge",
                       {"e2e"},
                       !browser.empty() && p.exists(browser),
                       browser.empty() ? "none at the standard paths and VERITY_BROWSER is not set" : browser,
                       "install Google Chrome or Microsoft Edge, or set VERITY_BROWSER to its executable"});
    // The 1.0.0 comparison (tests/e2e/compat-1.0.0.mjs, the client gate's compat stage): the 1.0.0 release's Windows
    // tools package, whose verity-assets makes the 1.0.0 assets, and this tree's verity-assets (VERITY_ASSETS_BIN, else
    // the build folders compat-1.0.0.mjs tries).
    std::string release = Value(p, "VERITY_RELEASE_1_0_0");
    if (release.empty()) {
        release = Join(p.repo(), {"out", "release"});
    }
    const std::string package = Join(release, {"eo-verity-1.0.0-tools-windows-x64.zip"});
    std::string assets = Value(p, "VERITY_ASSETS_BIN");
    if (assets.empty()) {
        for (const char* preset : {"windows-clang-release", "windows-clang", "linux-gcc-release", "linux-gcc"}) {
            const std::string candidate = Join(p.repo(), {"build", preset, "client", "tools", "assets",
                                                          kWindows ? "verity-assets.exe" : "verity-assets"});
            if (p.exists(candidate)) {
                assets = candidate;
                break;
            }
        }
    }
    const bool havePackage = p.exists(package);
    const bool haveAssets = !assets.empty() && p.exists(assets);
    results.push_back({"the 1.0.0 comparison (compat-1.0.0.mjs)",
                       {"e2e"},
                       havePackage && haveAssets,
                       !havePackage  ? "no " + package
                       : !haveAssets ? std::string("no verity-assets built")
                                     : package + " and " + assets,
                       "the 1.0.0 release's packages in out/release (or VERITY_RELEASE_1_0_0), and a build of "
                       "verity-assets (or VERITY_ASSETS_BIN)",
                       true});
    results.push_back(Tool(p, "Docker (the Linux package)", {"release"}, "docker", {20},
                           "Docker Desktop or Docker Engine; without it: verity-release --no-linux", false, true));
    return results;
}

std::vector<Result> MissingFor(const Probe& probe, const std::vector<std::string>& parts)
{
    std::vector<Result> missing;
    for (Result& r : Checks(probe)) {
        const bool needed = std::any_of(r.parts.begin(), r.parts.end(), [&](const std::string& part) {
            return std::find(parts.begin(), parts.end(), part) != parts.end();
        });
        if (!r.ok && !r.optional && needed) {
            missing.push_back(std::move(r));
        }
    }
    return missing;
}

const std::vector<Input>& Inputs()
{
    static const std::vector<Input> inputs{
        {"VERITY_GAME_DATA",
         "a folder laid out as the 0.0.28 archive: GameClient/src (the client's data and source) and GameServer/src "
         "(the server's data and source), your own copy",
         "the client and server source ledgers and the inventory are skipped by the gates; verity-assets needs "
         "--from; the browser flows and the server's live stages need the game data"},
        {"VERITY_ARCHIVE_03", "the archived 0.3.29K client's GameClient/src, your own copy",
         "the 0.3.29K halves of the client's inventory and ledger stages are skipped"},
        {"VERITY_GAME_DATA_03", "the 0.3.29K release's files, your own copy (verity-assets --update)",
         "no 0.3.29K site can be built: verity-assets --version 0.3.29k needs --update"},
        {"VERITY_RELEASE_1_0_0", "the folder holding the EO Verity 1.0.0 release's packages and SHA256SUMS",
         "the client gate's compat stage is skipped"},
        {"VERITY_TEST_MYSQL",
         "host:port of a throwaway MariaDB or MySQL server (with VERITY_TEST_MYSQL_USER and "
         "VERITY_TEST_MYSQL_PASSWORD); each test makes and drops its own database",
         "the database suite's mysql half is skipped"},
        {"VERITY_ASSETS", "a folder with your own 0.0.28 client data (gfx/)",
         "the client test that parses every bitmap of the real .egf files is skipped"},
    };
    return inputs;
}

std::string Usage()
{
    return "usage: verity-doctor [--for PART,PART]\n"
           "  --for  comma-separated parts: server, client-native, client-web, e2e, release, or all (default: what "
           "verity-test builds)\n";
}

Report Diagnose(const std::vector<std::string>& args, const Probe& probe)
{
    std::string partsArg;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--help" || args[i] == "-h") {
            return {0, Usage()};
        }
        if (args[i] == "--for") {
            if (i + 1 == args.size()) {
                throw std::invalid_argument("--for needs a part");
            }
            partsArg = args[++i];
        } else if (args[i].rfind("--for=", 0) == 0) {
            partsArg = args[i].substr(6);
        } else {
            throw std::invalid_argument("unknown argument " + args[i]);
        }
    }
    Parts chosen;
    std::size_t start = 0;
    while (start <= partsArg.size()) {
        const std::size_t comma = std::min(partsArg.find(',', start), partsArg.size());
        if (comma > start) {
            chosen.push_back(partsArg.substr(start, comma - start));
        }
        start = comma + 1;
    }
    if (chosen.empty()) {
        chosen = {"server", kWindows ? "client-native" : "client-web"};
    }
    if (chosen == Parts{"all"}) {
        chosen = AllParts();
        if constexpr (!kWindows) {
            std::erase(chosen, "client-native"); // the native client builds on Windows only
        }
    }
    std::string unknown;
    for (const std::string& part : chosen) {
        if (std::find(std::begin(kParts), std::end(kParts), part) == std::end(kParts)) {
            unknown += (unknown.empty() ? "" : ", ") + part;
        }
    }
    if (!unknown.empty()) {
        throw std::invalid_argument("unknown part " + unknown +
                                    ": choose from server, client-native, client-web, e2e, release");
    }

    auto joined = [](const Parts& parts) {
        std::string text;
        for (const std::string& part : parts) {
            text += (text.empty() ? "" : ", ") + part;
        }
        return text;
    };
    std::string out = "EO Verity doctor, for: " + joined(chosen) + "\n";
    int missing = 0;
    for (const Result& r : Checks(probe)) {
        Parts used;
        for (const std::string& part : r.parts) {
            if (std::find(chosen.begin(), chosen.end(), part) != chosen.end()) {
                used.push_back(part);
            }
        }
        if (used.empty()) {
            continue;
        }
        const char* mark = r.ok ? "ok  " : (r.optional ? "opt " : "MISS");
        out += std::string("  ") + mark + " " + r.name + ": " + r.found + "  [" + joined(used) + "]\n";
        if (!r.ok) {
            out += "       how: " + r.hint + "\n";
            missing += r.optional ? 0 : 1;
        }
    }
    out += "Network: the first build fetches pinned, hash-checked sources (vcpkg's packages, SDL3, doctest, emsdk's "
           "SDL3 port); after that no step uses it.\n";
    out += "Inputs from outside the repository (supply your own; never needed for the unit tests):\n";
    for (const Input& input : Inputs()) {
        const std::string value = Value(probe, input.name);
        const bool present = !value.empty() && probe.exists(value);
        const std::string state = present ? "set: " + value : (value.empty() ? "not set" : "set but missing: " + value);
        out += std::string("  ") + input.name + ": " + state + "\n       what: " + input.what + "\n";
        if (!present) {
            out += std::string("       without it: ") + input.without + "\n";
        }
    }
    if (missing != 0) {
        out += "doctor: " + std::to_string(missing) + " required tool(s) missing or the wrong version\n";
        return {1, out};
    }
    out += "doctor: every required tool is present\n";
    return {0, out};
}

} // namespace verity::doctor
