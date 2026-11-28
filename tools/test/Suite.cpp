#include "Suite.h"

#include "ClientHalf.h"
#include "ServerHalf.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace verity::suite {

namespace fs = std::filesystem;

namespace {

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

std::string Usage()
{
    return "usage: verity-test [--only client|server] [-- options for the half]\n"
           "  --only HALF  run one half\n";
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

int RunSuite(const Options& options, const std::vector<Half>& halves, const fs::path& repo,
             const std::function<void(std::string_view)>& print)
{
    std::vector<const Half*> chosen;
    for (const Half& half : halves) {
        if (options.only.empty() || half.name == options.only) {
            chosen.push_back(&half);
        }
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
