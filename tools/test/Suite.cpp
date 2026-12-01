#include "Suite.h"

#include "ClientHalf.h"
#include "ServerHalf.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>
#include <stdexcept>
#include <system_error>

namespace verity::suite {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr bool kWindows = true;
#else
constexpr bool kWindows = false;
#endif
// The system's primary server preset (CMakePresets.json): clang on each.
#if defined(_WIN32)
constexpr const char* kPrimary = "windows-clang";
#elif defined(__APPLE__)
constexpr const char* kPrimary = "macos-clang";
#else
constexpr const char* kPrimary = "linux-clang";
#endif

std::string Native(const fs::path& path)
{
    const std::u8string utf8 = path.u8string();
    return std::string(utf8.begin(), utf8.end());
}

std::string Seconds(std::chrono::steady_clock::duration elapsed)
{
    return std::to_string(std::llround(std::chrono::duration<double>(elapsed).count()));
}

struct Outcome {
    std::string half;
    int code = 0;
    std::chrono::steady_clock::duration elapsed{};
    std::vector<std::string> notes;
};

// The chosen halves' tools present and their build folders' caches usable; else says why and returns false.
bool Preflight(const std::vector<std::string>& chosen, bool fresh, const doctor::Probe& probe,
               const fs::path& buildRoot, const std::function<void(std::string_view)>& print)
{
    std::vector<std::string> parts;
    for (const std::string& half : chosen) {
        for (const std::string& part : PartsOf(half)) {
            parts.push_back(part);
        }
    }
    const std::vector<doctor::Result> missing = doctor::MissingFor(probe, parts);
    for (const doctor::Result& r : missing) {
        print("test: MISS " + r.name + ": " + r.found + "\n      how: " + r.hint + "\n");
    }
    if (!missing.empty()) {
        print("test: stopped before configuring anything: " + std::to_string(missing.size()) +
              " required tool(s) missing or the wrong version (verity-doctor lists them all)\n");
        return false;
    }
    std::vector<std::string> folders;
    for (const std::string& half : chosen) {
        for (const std::string& build : BuildsOf(half)) {
            folders.push_back(Native(buildRoot / build));
        }
    }
    const std::vector<doctor::StaleCache> stale = doctor::StaleCaches(probe, folders);
    if (!stale.empty() && !fresh) {
        for (const doctor::StaleCache& s : stale) {
            print("test: " + Native(fs::path(std::u8string(s.folder.begin(), s.folder.end())) / "CMakeCache.txt") +
                  " names " + s.entry + ": " + s.why + "\n");
        }
        print("test: stopped: that cache cannot configure again as it is. Rerun with --fresh (verity-test --fresh) to "
              "remove its CMakeCache.txt and CMakeFiles/ and configure from the start\n");
        return false;
    }
    std::set<std::string> toClear;
    for (const doctor::StaleCache& s : stale) {
        toClear.insert(s.folder);
    }
    for (const std::string& folder : toClear) {
        print("test: --fresh: removing " + folder + "'s CMakeCache.txt and CMakeFiles/\n");
        const fs::path path(std::u8string(folder.begin(), folder.end()));
        std::error_code ignored;
        fs::remove(path / "CMakeCache.txt", ignored);
        fs::remove_all(path / "CMakeFiles", ignored);
    }
    return true;
}

// Runs one half, passing its output through; returns its exit code and its SKIPPED lines.
int RunHalf(const Half& half, const std::vector<std::string>& extra, const fs::path& repo,
            const std::function<void(std::string_view)>& print, std::vector<std::string>& skips)
{
    std::string pending;
    auto line = [&](std::string text) {
        if (!text.empty() && text.back() == '\r') {
            text.pop_back();
        }
        if (text.rfind("SKIPPED: ", 0) == 0) {
            skips.push_back(text);
        }
    };
    const HalfRun run{extra, repo, [&](std::string_view piece) {
                          print(piece);
                          pending.append(piece);
                          for (std::size_t end = pending.find('\n'); end != std::string::npos;
                               end = pending.find('\n')) {
                              line(pending.substr(0, end));
                              pending.erase(0, end + 1);
                          }
                      }};
    int code = 1;
    try {
        code = half.run(run);
    } catch (const std::exception& e) {
        run.print("test: " + half.name + ": " + e.what() + "\n");
    }
    if (!pending.empty()) {
        line(pending);
    }
    return code;
}

} // namespace

std::vector<Half> Halves()
{
    return {{"server", [](const HalfRun& run) { return server::RunServerHalf(run); }},
            {"client", [](const HalfRun& run) { return client::RunClientHalf(run); }}};
}

std::vector<std::string> PartsOf(const std::string& half)
{
    if (half == "server") {
        return {"server"};
    }
    return {kWindows ? "client-native" : "client-web"};
}

std::vector<std::string> BuildsOf(const std::string& half)
{
    // the server's preset (ServerHalf.h) and the client's test builds (ClientHalf.h)
    if (half == "server") {
        return {kPrimary};
    }
    return {"client-native-debug-both-tests", "client-web-debug-both-tests"};
}

std::string Usage()
{
    return "usage: verity-test [--only client|server] [--fresh] [-- options for the half]\n"
           "  --only HALF  run one half\n"
           "  --fresh      remove a build folder's cache whose compiler no longer resolves, and configure anew\n";
}

Options ParseOptions(const std::vector<std::string>& args, const std::vector<Half>& halves)
{
    Options options;
    bool passThrough = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (passThrough || arg.empty() || arg[0] != '-') {
            options.extra.push_back(arg);
        } else if (arg == "--") {
            passThrough = true;
        } else if (arg == "--fresh") {
            options.fresh = true;
        } else if (arg == "--help" || arg == "-h") {
            options.help = true;
        } else if (arg == "--only" || arg.rfind("--only=", 0) == 0) {
            if (arg == "--only" && i + 1 == args.size()) {
                throw std::invalid_argument("--only needs a half");
            }
            options.only = arg == "--only" ? args[++i] : arg.substr(7);
            const bool known =
                std::any_of(halves.begin(), halves.end(), [&](const Half& h) { return h.name == options.only; });
            if (!known) {
                throw std::invalid_argument("--only takes client or server, not " + options.only);
            }
        } else {
            throw std::invalid_argument("unknown argument " + arg);
        }
    }
    if (!options.extra.empty() && options.only.empty()) {
        throw std::invalid_argument("options for a half need --only");
    }
    return options;
}

int RunSuite(const Options& options, const std::vector<Half>& halves, const doctor::Probe& probe, const fs::path& repo,
             const fs::path& buildRoot, const std::function<void(std::string_view)>& print)
{
    std::vector<const Half*> chosen;
    for (const Half& half : halves) {
        if (options.only.empty() || half.name == options.only) {
            chosen.push_back(&half);
        }
    }
    std::vector<std::string> names;
    names.reserve(chosen.size());
    for (const Half* half : chosen) {
        names.push_back(half->name);
    }
    if (!Preflight(names, options.fresh, probe, buildRoot, print)) {
        print("=== test: FAILED (nothing was run)\n");
        return 1;
    }
    const auto started = std::chrono::steady_clock::now();
    std::vector<Outcome> outcomes;
    for (const Half* half : chosen) {
        print("=== test: " + half->name + "\n");
        const auto began = std::chrono::steady_clock::now();
        Outcome outcome{half->name, 0, {}, {}};
        outcome.code = RunHalf(*half, options.extra, repo, print, outcome.notes);
        outcome.elapsed = std::chrono::steady_clock::now() - began;
        outcomes.push_back(std::move(outcome));
    }
    print("=== test summary (" + Seconds(std::chrono::steady_clock::now() - started) + " s)\n");
    bool failed = false;
    for (const Outcome& o : outcomes) {
        failed = failed || o.code != 0;
        print("  " + o.half + ": " + (o.code == 0 ? "ok" : "FAILED") + " in " + Seconds(o.elapsed) + " s\n");
        for (const std::string& note : o.notes) {
            print("    " + note + "\n");
        }
    }
    print(std::string("=== test: ") + (failed ? "FAILED" : "passed") + "\n");
    return failed ? 1 : 0;
}

} // namespace verity::suite
