#include "ServerHalf.h"

#include "verity/tools/Process.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <stdexcept>

namespace verity::suite::server {

namespace {

// The system's primary server preset (CMakePresets.json): clang on each.
#if defined(_WIN32)
constexpr const char* kPrimary = "windows-clang";
#elif defined(__APPLE__)
constexpr const char* kPrimary = "macos-clang";
#else
constexpr const char* kPrimary = "linux-clang";
#endif

constexpr std::size_t kFailureTailLines = 40;

bool StartsWith(std::string_view text, std::string_view head)
{
    return text.substr(0, head.size()) == head;
}

bool EndsWith(std::string_view text, std::string_view tail)
{
    return text.size() >= tail.size() && text.substr(text.size() - tail.size()) == tail;
}

std::string_view TrimEnd(std::string_view text)
{
    while (!text.empty() && tools::IsBlank(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }
    return text;
}

// The test named after `head` ("[ RUN      ] "): the characters up to the first blank, or empty when there are none.
std::string TestAfter(std::string_view line, std::string_view head)
{
    if (!StartsWith(line, head)) {
        return {};
    }
    line.remove_prefix(head.size());
    std::size_t end = 0;
    while (end < line.size() && !tools::IsBlank(static_cast<unsigned char>(line[end]))) {
        ++end;
    }
    return std::string(line.substr(0, end));
}

// A step's command shown, its output passed through and kept; a failure prints its last lines and throws.
std::string Step(const std::vector<std::string>& command, const HalfRun& run, const tools::Environment& env,
                 bool passThrough)
{
    run.print("$ " + tools::ShownCommand(command) + "\n");
    tools::RunOptions options;
    options.folder = run.repo;
    options.environment = &env;
    std::string output;
    options.out = [&](std::string_view piece) {
        if (passThrough) {
            run.print(piece);
        }
        output.append(piece);
    };
    const int code = tools::RunProcess(command, options);
    if (code != 0) {
        const std::vector<std::string> lines = tools::SplitLines(output);
        const std::size_t first = lines.size() > kFailureTailLines ? lines.size() - kFailureTailLines : 0;
        run.print("server: the last " + std::to_string(lines.size() - first) + " line(s) of the failing step:\n");
        for (std::size_t i = first; i < lines.size(); ++i) {
            run.print("  | " + lines[i] + "\n");
        }
        throw std::runtime_error(tools::ShownCommand(command) + " (exit " + std::to_string(code) + ")");
    }
    return output;
}

std::string Seconds(std::chrono::steady_clock::duration elapsed)
{
    return std::to_string(
        std::chrono::duration_cast<std::chrono::seconds>(elapsed + std::chrono::milliseconds(500)).count());
}

} // namespace

std::string ExcludedRegex()
{
    std::string regex = "^(";
    for (std::string_view suite : kExcluded) {
        regex += (regex.size() > 2 ? "|" : "") + std::string(suite);
    }
    return regex + ")\\.";
}

std::string Needs(std::string_view reason)
{
    std::string text = tools::StripBlanks(reason);
    if (text.empty()) {
        text = "no reason given";
    }
    if (StartsWith(text, "needs ")) {
        return text;
    }
    constexpr std::string_view kNotSet = " is not set";
    if (EndsWith(text, kNotSet)) {
        return "needs " + text.substr(0, text.size() - kNotSet.size());
    }
    return "needs another build (" + text + ")";
}

std::vector<std::string> SkippedLines(std::string_view ctestOutput)
{
    struct Test {
        std::string name; // empty: none running
        bool skipped = false;
        std::vector<std::string> reason;
    };
    std::map<std::string, Test, std::less<>> byNumber;
    std::vector<std::string> lines;
    for (const std::string& raw : tools::SplitLines(ctestOutput)) {
        std::size_t digits = 0;
        while (digits < raw.size() && tools::IsDigit(static_cast<unsigned char>(raw[digits]))) {
            ++digits;
        }
        if (digits == 0 || raw.compare(digits, 2, ": ") != 0) {
            continue;
        }
        Test& test = byNumber[raw.substr(0, digits)];
        const std::string_view line = std::string_view(raw).substr(digits + 2);
        const std::string started = TestAfter(line, "[ RUN      ] ");
        const std::string finished = TestAfter(line, "[  SKIPPED ] ");
        if (!started.empty()) {
            test = Test{started, false, {}};
        } else if (EndsWith(TrimEnd(line), ": Skipped") && !test.name.empty()) {
            test.skipped = true;
        } else if (!finished.empty() && finished == test.name) {
            std::string reason;
            for (const std::string& part : test.reason) {
                reason += (reason.empty() ? "" : " ") + part;
            }
            lines.push_back("SKIPPED: " + test.name + ": " + Needs(reason));
            test = Test{};
        } else if (test.skipped && !tools::StripBlanks(line).empty()) {
            test.reason.push_back(tools::StripBlanks(line));
        }
    }
    return lines;
}

std::vector<std::string> Grouped(const std::vector<std::string>& lines)
{
    constexpr std::string_view kHead = "SKIPPED: ";
    constexpr std::string_view kNeeds = ": needs ";
    std::vector<std::pair<std::string, std::vector<std::string>>> byNeed; // in first-seen order
    for (const std::string& line : lines) {
        const std::string_view rest = std::string_view(line).substr(std::min(kHead.size(), line.size()));
        const std::size_t cut = rest.rfind(kNeeds);
        const std::string what(cut == std::string_view::npos ? std::string_view() : rest.substr(0, cut));
        const std::string need(cut == std::string_view::npos ? rest : rest.substr(cut + kNeeds.size()));
        auto group = std::find_if(byNeed.begin(), byNeed.end(), [&](const auto& g) { return g.first == need; });
        if (group == byNeed.end()) {
            group = byNeed.insert(byNeed.end(), {need, {}});
        }
        group->second.push_back(what);
    }
    std::vector<std::string> grouped;
    grouped.reserve(byNeed.size());
    for (const auto& [need, tests] : byNeed) {
        grouped.push_back(tests.size() == 1 ? "SKIPPED: " + tests[0] + ": needs " + need
                                            : "SKIPPED: " + std::to_string(tests.size()) +
                                                  " tests (first: " + tests[0] + "): needs " + need);
    }
    return grouped;
}

std::string ServerUsage()
{
    return "usage: verity-test --only server [-- [--preset NAME] [--jobs N] [--list]]\n"
           "  --preset NAME  the preset to build and test (default: " +
           std::string(kPrimary) +
           ")\n"
           "  --jobs N       build and test jobs (default: 4)\n"
           "  --list         print what would run and stop\n";
}

ServerOptions ParseServerOptions(const std::vector<std::string>& args)
{
    ServerOptions options;
    options.preset = kPrimary;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        auto value = [&](std::string_view name) {
            if (arg.size() > name.size() && arg.compare(0, name.size(), name) == 0 && arg[name.size()] == '=') {
                return arg.substr(name.size() + 1);
            }
            if (i + 1 == args.size()) {
                throw std::invalid_argument(std::string(name) + " needs a value");
            }
            return args[++i];
        };
        auto is = [&](std::string_view name) { return arg == name || StartsWith(arg, std::string(name) + "="); };
        if (is("--preset")) {
            options.preset = value("--preset");
        } else if (is("--jobs")) {
            const std::string text = value("--jobs");
            const bool number = !text.empty() && std::all_of(text.begin(), text.end(), [](char c) {
                return tools::IsDigit(static_cast<unsigned char>(c));
            });
            if (!number || text.size() > 4 || std::stoi(text) == 0) {
                throw std::invalid_argument("--jobs takes a number of jobs, not " + text);
            }
            options.jobs = std::stoi(text);
        } else if (arg == "--list") {
            options.list = true;
        } else if (arg == "--help" || arg == "-h") {
            options.help = true;
        } else {
            throw std::invalid_argument("unknown argument " + arg);
        }
    }
    return options;
}

int RunServerHalf(const HalfRun& run)
{
    ServerOptions options;
    try {
        options = ParseServerOptions(run.args);
    } catch (const std::invalid_argument& e) {
        run.print(ServerUsage() + "server: " + e.what() + "\n");
        return 2;
    }
    if (options.help) {
        run.print(ServerUsage());
        return 0;
    }
    const auto started = std::chrono::steady_clock::now();
    const std::string& preset = options.preset;
    const std::string jobs = std::to_string(options.jobs);
    if (options.list) {
        run.print("build: cmake --preset " + preset + "; cmake --build --preset " + preset + "\n");
        run.print("ctest --preset " + preset + " -E '" + ExcludedRegex() + "'\n");
        return 0;
    }
    try {
        const tools::Environment env = tools::WithMsvcEnvironment(tools::CurrentEnvironment());
        if (env.find("VCPKG_ROOT") == env.end()) {
            run.print("SKIPPED: the C++ build and its tests: needs VCPKG_ROOT (a vcpkg checkout)\n");
            run.print("server: FAILED: no build\n");
            return 1;
        }
        run.print("== build " + preset + "\n");
        Step({"cmake", "--preset", preset}, run, env, true);
        Step({"cmake", "--build", "--preset", preset, "-j", jobs}, run, env, true);

        run.print("== ctest\n");
        tools::Environment testEnv = env;
        testEnv["ASAN_OPTIONS"] = "detect_leaks=0";
        const std::string output =
            Step({"ctest", "--preset", preset, "-j", jobs, "-E", ExcludedRegex(), "-V"}, run, testEnv, false);
        for (const std::string& line : tools::SplitLines(output)) {
            if (line.find("tests passed") != std::string::npos || line.find("Total Test time") != std::string::npos) {
                run.print(line + "\n");
            }
        }
        for (const std::string& line : Grouped(SkippedLines(output))) {
            run.print(line + "\n");
        }
    } catch (const std::exception& failure) {
        run.print(std::string("server: FAILED: ") + failure.what() + "\n");
        return 1;
    }
    run.print("server: OK (" + Seconds(std::chrono::steady_clock::now() - started) + " s)\n");
    return 0;
}

} // namespace verity::suite::server
