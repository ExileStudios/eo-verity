#include "ClientHalf.h"

#include "verity/tools/Process.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>
#include <random>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace verity::suite::client {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr bool kWindows = true;
constexpr const char* kExe = ".exe";
constexpr char kPathSeparator = ';';
#else
constexpr bool kWindows = false;
constexpr const char* kExe = "";
constexpr char kPathSeparator = ':';
#endif

// The test programs of the two-tree build (tests/client/CMakeLists.txt); on Windows the GDI oracle runs after them,
// the GDI rules against this machine's GDI.
constexpr std::array<const char*, 3> kTestTargets = {"client_tests", "client_game_tests", "client_game_tests_0329k"};
constexpr const char* kGdiOracle = "client_gdi_oracle";

constexpr std::string_view kDoctestNeeds =
    "each needs an input from outside the repository, such as VERITY_ASSETS (a folder with your own 0.0.28 data)";

std::string Utf8(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

fs::path Preferred(fs::path path)
{
    return path.make_preferred();
}

std::string Seconds(std::chrono::steady_clock::duration elapsed)
{
    return std::to_string(
        std::chrono::duration_cast<std::chrono::seconds>(elapsed + std::chrono::milliseconds(500)).count());
}

// A word character, as a Unicode-aware \w reads one: an ASCII letter, digit or '_', or any byte of a non-ASCII one.
bool IsWordByte(unsigned char c)
{
    return tools::IsIdentifierChar(c) || c >= 0x80;
}

// The first "(name)" whose name is word characters and dots.
std::optional<std::string> ParenthesizedName(std::string_view line)
{
    for (std::size_t open = line.find('('); open != std::string_view::npos; open = line.find('(', open + 1)) {
        std::size_t end = open + 1;
        while (end < line.size() && (IsWordByte(static_cast<unsigned char>(line[end])) || line[end] == '.')) {
            ++end;
        }
        if (end > open + 1 && end < line.size() && line[end] == ')') {
            return std::string(line.substr(open + 1, end - open - 1));
        }
    }
    return std::nullopt;
}

// A verbose skip line's "... skipped 'why'" at the line's end: the reason.
std::optional<std::string> VerboseSkip(std::string_view line)
{
    constexpr std::string_view kHead = "... skipped '";
    if (line.empty() || line.back() != '\'') {
        return std::nullopt;
    }
    const std::size_t at = line.find(kHead);
    if (at == std::string_view::npos || at + kHead.size() > line.size() - 1) {
        return std::nullopt;
    }
    return std::string(line.substr(at + kHead.size(), line.size() - 1 - at - kHead.size()));
}

// doctest's summary "[doctest] test cases: ... | N skipped": N, from the last such count on the line.
std::optional<std::string> DoctestSkipped(std::string_view line)
{
    constexpr std::string_view kHead = "[doctest] test cases:";
    const std::size_t head = line.find(kHead);
    if (head == std::string_view::npos) {
        return std::nullopt;
    }
    const std::size_t from = head + kHead.size();
    constexpr std::string_view kTail = " skipped";
    for (std::size_t at = line.rfind(kTail); at != std::string_view::npos && at > from;
         at = at == 0 ? std::string_view::npos : line.rfind(kTail, at - 1)) {
        std::size_t digits = at;
        while (digits > from && tools::IsDigit(static_cast<unsigned char>(line[digits - 1]))) {
            --digits;
        }
        std::size_t bar = digits;
        while (bar > from && tools::IsBlank(static_cast<unsigned char>(line[bar - 1]))) {
            --bar;
        }
        if (digits < at && bar > from && line[bar - 1] == '|') {
            return std::string(line.substr(digits, at - digits));
        }
    }
    return std::nullopt;
}

// The program a "+ <command>" line ran: its last word's file name without the extension.
std::string ProgramOf(std::string_view command)
{
    std::size_t end = command.size();
    while (end > 0 && tools::IsBlank(static_cast<unsigned char>(command[end - 1]))) {
        --end;
    }
    std::size_t start = end;
    while (start > 0 && !tools::IsBlank(static_cast<unsigned char>(command[start - 1]))) {
        --start;
    }
    std::string_view word = command.substr(start, end - start);
    const std::size_t slash = word.find_last_of(kWindows ? "/\\" : "/");
    if (slash != std::string_view::npos) {
        word.remove_prefix(slash + 1);
    }
    const std::size_t dot = word.rfind('.');
    const bool leadingDots = word.find_first_not_of('.') == std::string_view::npos ||
                             (dot != std::string_view::npos && word.find_first_not_of('.') > dot);
    return std::string(dot == std::string_view::npos || leadingDots ? word : word.substr(0, dot));
}

std::string RandomName(std::string_view prefix)
{
    constexpr std::string_view kChars = "abcdefghijklmnopqrstuvwxyz0123456789_";
    std::random_device device;
    std::uniform_int_distribution<std::size_t> pick(0, kChars.size() - 1);
    std::string name(prefix);
    for (int i = 0; i < 8; ++i) {
        name += kChars[pick(device)];
    }
    return name;
}

// A new folder `prefix`<random> in `parent`.
fs::path NewFolder(const fs::path& parent, std::string_view prefix)
{
    fs::create_directories(parent);
    for (int attempt = 0; attempt < 100; ++attempt) {
        const fs::path folder = parent / RandomName(prefix);
        if (fs::create_directory(folder)) {
            return folder;
        }
    }
    throw std::runtime_error("cannot make a temporary folder in " + Utf8(parent));
}

// One run of the half: the steps' shared runner, its environment and what it found skipped.
class ClientRun {
public:
    ClientRun(const HalfRun& run, ClientOptions options, const fs::path& temp)
        : run_(run), options_(options), temp_(temp), env_(tools::CurrentEnvironment())
    {
        for (const char* name : {"TMP", "TEMP", "TMPDIR"}) {
            env_[name] = Utf8(Preferred(temp));
        }
    }

    std::vector<std::string>& skips() { return skips_; }
    std::vector<std::string>& output() { return output_; }

    int Page()
    {
        std::vector<std::string> files;
        std::error_code ignored;
        for (const auto& entry : fs::directory_iterator(run_.repo / "tests" / "e2e" / "unit", ignored)) {
            const std::string name = Utf8(entry.path().filename());
            if (name.size() > 9 && name.compare(name.size() - 9, 9, ".test.mjs") == 0) {
                files.push_back(Utf8(Preferred(entry.path())));
            }
        }
        std::sort(files.begin(), files.end());
        std::vector<std::string> command{"node", "--test"};
        command.insert(command.end(), files.begin(), files.end());
        return Run(command);
    }

    int Native()
    {
        if (options_.noNative) {
            return Skipped("native", "left out by --no-native");
        }
        if (!kWindows) {
            return Skipped("native", "needs Windows (the native build targets i686-pc-windows-msvc); the web step runs "
                                     "the same tests");
        }
        return BuildAndTest("native");
    }

    int Web()
    {
        if (!options_.web && kWindows && !options_.noNative) {
            return Skipped("web", "the native tests again, built for wasm (none runs only there): run with --web");
        }
        return BuildAndTest("web");
    }

private:
    int Skipped(const std::string& what, const std::string& why)
    {
        const std::string line = "SKIPPED: " + what + ": " + why;
        run_.print(line + "\n");
        skips_.push_back(line);
        return 0;
    }

    // The command shown as "+ <command>", its output passed through and kept, line by line, for SkipsIn.
    int Run(const std::vector<std::string>& command, const tools::Environment* env = nullptr,
            const fs::path& folder = {})
    {
        std::string shown = "+";
        for (const std::string& argument : command) {
            shown += " " + argument;
        }
        run_.print(shown + "\n");
        output_.push_back(shown);
        tools::RunOptions options;
        options.folder = folder.empty() ? run_.repo : folder;
        options.environment = env != nullptr ? env : &env_;
        std::string text;
        options.out = [&](std::string_view piece) {
            run_.print(piece);
            text.append(piece);
        };
        const int code = tools::RunProcess(command, options);
        for (std::string& line : tools::SplitLines(text)) {
            output_.push_back(std::move(line));
        }
        return code;
    }

    int BuildAndTest(const std::string& platform)
    {
        std::vector<std::string> build{VERITY_CLIENTDEV_PROGRAM, "build", platform, "--client", "both", "--tests-only"};
        for (const char* target : kTestTargets) {
            build.insert(build.end(), {"--target", target});
        }
        if (platform == "native" && kWindows) {
            build.insert(build.end(), {"--target", kGdiOracle});
        }
        if (const int code = Run(build); code != 0) {
            return code;
        }
        const fs::path tests = Preferred(run_.repo / "build" / ("client-" + platform + "-debug-both-tests")) / "tests";
        const fs::path work = NewFolder(temp_, "verity-client-tests-");
        class Removed {
        public:
            explicit Removed(fs::path folder) : folder_(std::move(folder)) {}
            Removed(const Removed&) = delete;
            Removed& operator=(const Removed&) = delete;
            Removed(Removed&&) = delete;
            Removed& operator=(Removed&&) = delete;
            ~Removed()
            {
                try {
                    std::error_code ignored;
                    fs::remove_all(folder_, ignored);
                } catch (const std::exception&) { // NOLINT(bugprone-empty-catch): a folder left behind is only clutter
                }
            }

        private:
            fs::path folder_;
        } removed{work};
        if (platform == "web") {
            // Node 24 (V8 13.6) ships JSPI behind a flag; browsers from Chrome 137 have it on.
            for (const char* name : kTestTargets) {
                const std::string script = Utf8(tests / (std::string(name) + ".js"));
                if (const int code = Run({"node", "--experimental-wasm-jspi", script}, nullptr, work); code != 0) {
                    return code;
                }
            }
            return 0;
        }
        // The build lists the folders the tree's programs need on PATH (the ASan runtime DLL).
        tools::Environment env = env_;
        std::string path;
        for (const std::string& line : tools::SplitLines(tools::ReadFile(tests.parent_path() / "runtime_path.txt"))) {
            if (!line.empty()) {
                path += line + kPathSeparator;
            }
        }
        env["PATH"] = path + env["PATH"];
        std::vector<std::string> programs(kTestTargets.begin(), kTestTargets.end());
        if (kWindows) {
            programs.emplace_back(kGdiOracle);
        }
        for (const std::string& name : programs) {
            if (const int code = Run({Utf8(tests / (name + kExe))}, &env, work); code != 0) {
                return code;
            }
        }
        return 0;
    }

    const HalfRun& run_;
    ClientOptions options_;
    fs::path temp_;
    tools::Environment env_;
    std::vector<std::string> skips_;
    std::vector<std::string> output_;
};

} // namespace

std::vector<std::string> SkipsIn(const std::vector<std::string>& lines)
{
    std::vector<std::string> found;
    std::string program;
    std::string previous;
    for (const std::string& raw : lines) {
        std::string_view line = raw;
        while (!line.empty() && line.back() == '\n') {
            line.remove_suffix(1);
        }
        if (line.substr(0, 2) == "+ ") {
            program = ProgramOf(line.substr(2));
        }
        if (const auto reason = VerboseSkip(line)) {
            auto name = ParenthesizedName(line);
            if (!name) {
                name = ParenthesizedName(previous);
            }
            found.push_back("SKIPPED: " + name.value_or("an unnamed test") + ": " + *reason);
        }
        if (const auto count = DoctestSkipped(line); count && count->find_first_not_of('0') != std::string::npos) {
            found.push_back("SKIPPED: " + *count + " case(s) in " + program + ": " + std::string(kDoctestNeeds));
        }
        previous = line;
    }
    return found;
}

fs::path PrivateTemp(const fs::path& repo)
{
    return NewFolder(repo / "out", "verity-test-quick-");
}

std::vector<std::string> RemoveTemp(const fs::path& folder, const std::function<void(std::string_view)>& print)
{
    std::vector<std::string> left;
    std::error_code ignored;
    if (fs::is_directory(folder, ignored)) {
        for (const auto& entry : fs::directory_iterator(folder, ignored)) {
            left.push_back(Utf8(entry.path().filename()));
        }
    }
    std::sort(left.begin(), left.end());
    if (!left.empty()) {
        std::string names;
        for (std::size_t i = 0; i < std::min<std::size_t>(left.size(), 10); ++i) {
            names += (i > 0 ? ", " : "") + left[i];
        }
        print("client: the tests left " + std::to_string(left.size()) +
              " entries in their temporary folder (removed): " + names + (left.size() > 10 ? " ..." : "") + "\n");
    }
    fs::remove_all(folder, ignored);
    return left;
}

std::string ClientUsage()
{
    return "usage: verity-test --only client [-- [--web] [--no-native]]\n"
           "  --web        also build the tests with Emscripten and run them\n"
           "  --no-native  leave out the native build and its tests\n";
}

ClientOptions ParseClientOptions(const std::vector<std::string>& args)
{
    ClientOptions options;
    for (const std::string& arg : args) {
        if (arg == "--web") {
            options.web = true;
        } else if (arg == "--no-native") {
            options.noNative = true;
        } else if (arg == "--help" || arg == "-h") {
            options.help = true;
        } else {
            throw std::invalid_argument("unknown argument " + arg);
        }
    }
    return options;
}

int RunClientHalf(const HalfRun& run)
{
    ClientOptions options;
    try {
        options = ParseClientOptions(run.args);
    } catch (const std::invalid_argument& e) {
        run.print(ClientUsage() + "client: " + e.what() + "\n");
        return 2;
    }
    if (options.help) {
        run.print(ClientUsage());
        return 0;
    }
    const fs::path temp = PrivateTemp(run.repo);
    const auto started = std::chrono::steady_clock::now();
    std::string failed;
    {
        ClientRun steps(run, options, temp);
        const std::array<std::pair<const char*, int (ClientRun::*)()>, 3> kSteps = {
            {{"page", &ClientRun::Page}, {"native", &ClientRun::Native}, {"web", &ClientRun::Web}}};
        for (const auto& [name, step] : kSteps) {
            const auto began = std::chrono::steady_clock::now();
            run.print(std::string("== client: ") + name + "\n");
            steps.output().clear();
            int code = 0;
            try {
                code = (steps.*step)();
            } catch (const std::exception& e) {
                run.print(std::string("client: ") + e.what() + "\n");
                code = 1;
            }
            for (const std::string& line : SkipsIn(steps.output())) {
                run.print(line + "\n");
                steps.skips().push_back(line);
            }
            if (code != 0) {
                failed = name;
                break;
            }
            run.print(std::string("== client: ") + name + " done in " +
                      Seconds(std::chrono::steady_clock::now() - began) + " s\n");
        }
        RemoveTemp(temp, run.print);
        const std::string total = Seconds(std::chrono::steady_clock::now() - started);
        if (!failed.empty()) {
            run.print("== client FAILED at " + failed + " after " + total + " s\n");
            return 1;
        }
        const std::size_t skipped = steps.skips().size();
        run.print("== client passed in " + total + " s" +
                  (skipped != 0 ? " (" + std::to_string(skipped) + " skipped)" : std::string()) + "\n");
    }
    return 0;
}

} // namespace verity::suite::client
