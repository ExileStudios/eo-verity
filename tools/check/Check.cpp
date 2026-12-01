#include "Check.h"

#include "Ledger.h"

#include "verity/tools/Json.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <set>
#include <stdexcept>
#include <utility>

namespace verity::check {

namespace fs = std::filesystem;
using tools::Environment;

namespace {

#ifdef _WIN32
constexpr bool kWindows = true;
constexpr const char* kExe = ".exe";
#else
constexpr bool kWindows = false;
constexpr const char* kExe = "";
#endif
// The system's primary server preset (CMakePresets.json): clang on each.
#if defined(_WIN32)
constexpr const char* kPrimary = "windows-clang";
#elif defined(__APPLE__)
constexpr const char* kPrimary = "macos-clang";
#else
constexpr const char* kPrimary = "linux-clang";
#endif

constexpr std::size_t kFailureTailLines = 40;
// Windows limits a command line to 32767 characters; the formatter's files go in batches well under it.
constexpr std::size_t kCommandLineBudget = 24000;

std::string Primary()
{
    return kPrimary;
}

void Print(std::string_view text)
{
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
}

void Line(const std::string& text)
{
    Print(text + "\n");
}

std::vector<std::string> SplitList(const std::string& text)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t comma = text.find(',', start);
        parts.push_back(text.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (comma == std::string::npos) {
            return parts;
        }
        start = comma + 1;
    }
}

std::string Utf8(const fs::path& p)
{
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

const std::string* Find(const Environment& env, const std::string& name)
{
    const auto it = env.find(name);
    return it == env.end() || it->second.empty() ? nullptr : &it->second;
}

// One step: the command shown, its output passed through, its last lines kept for a failure.
void Run(const std::vector<std::string>& command, const Environment& env, const fs::path& folder)
{
    Line("$ " + tools::ShownCommand(command));
    std::deque<std::string> tail;
    std::string pending;
    tools::RunOptions options;
    options.folder = folder;
    options.environment = &env;
    options.out = [&](std::string_view piece) {
        Print(piece);
        pending.append(piece);
        for (std::size_t end = pending.find('\n'); end != std::string::npos; end = pending.find('\n')) {
            std::string line = pending.substr(0, end);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            tail.push_back(std::move(line));
            if (tail.size() > kFailureTailLines) {
                tail.pop_front();
            }
            pending.erase(0, end + 1);
        }
    };
    const int code = tools::RunProcess(command, options);
    if (!pending.empty()) {
        tail.push_back(pending);
        if (tail.size() > kFailureTailLines) {
            tail.pop_front();
        }
    }
    if (code != 0) {
        Line("check: the last " + std::to_string(tail.size()) + " line(s) of the failing step:");
        for (const std::string& line : tail) {
            Line("  | " + line);
        }
        throw std::runtime_error("FAILED (" + std::to_string(code) + "): " + tools::ShownCommand(command));
    }
}

std::string Tool(const std::string& name, const Environment& env)
{
    const auto found = tools::FindProgram(name, env);
    if (!found) {
        throw std::runtime_error(name + " not found on PATH");
    }
    return Utf8(*found);
}

void LedgerStep(const fs::path& archive, const fs::path& repo)
{
    const fs::path docs = repo / "docs" / "server";
    const fs::path ledgerFile = docs / "adaptations.ledger";
    const ledger::Ledger entries =
        fs::exists(ledgerFile) ? ledger::ParseLedger(tools::ReadFile(ledgerFile)) : ledger::Ledger{};
    const auto ids = ledger::AdaptationIds(tools::ReadFile(docs / "ADAPTATIONS.md"));
    const ledger::Result result = ledger::Check(archive / "src", repo / "server" / "src" / "game", entries, ids);
    Print(ledger::Report(result));
    if (!result.errors.empty()) {
        throw std::runtime_error("FAILED (1): source ledger");
    }
}

} // namespace

std::string Usage()
{
    return "usage: verity-check [--archive DIR] [--presets a,b,...] [--sanitizers] [--tidy] [--quick]\n"
           "                    [--root SERVER_FOLDER [--oracle DIR] [--replays run,...] [--no-fuzz]]\n"
           "Run from the repository's root. The gate every commit passes: format, source ledger, build and test on\n"
           "each compiler, then the optional steps (docs/server/BUILD.md, \"The check gate\").\n";
}

Options ParseOptions(const std::vector<std::string>& args, const Environment& env, const fs::path& repo)
{
    Options o;
    if (const std::string* archive = Find(env, "VERITY_ARCHIVE")) {
        o.archive = *archive;
    } else if (const std::string* data = Find(env, "VERITY_GAME_DATA")) {
        o.archive = Utf8(fs::path(std::u8string(data->begin(), data->end())) / "GameServer");
    }
    o.oracle = repo.parent_path() / "oracle-out";
    std::string presets;
    std::string replays;
    for (std::size_t i = 0; i < args.size(); ++i) {
        std::string name = args[i];
        std::optional<std::string> value;
        if (const std::size_t eq = name.find('='); name.rfind("--", 0) == 0 && eq != std::string::npos) {
            value = name.substr(eq + 1);
            name = name.substr(0, eq);
        }
        auto take = [&]() -> std::string {
            if (value) {
                return *value;
            }
            if (i + 1 >= args.size()) {
                throw std::invalid_argument(name + " needs a value");
            }
            return args[++i];
        };
        auto flag = [&](bool& target) {
            if (value) {
                throw std::invalid_argument(name + " takes no value");
            }
            target = true;
        };
        if (name == "--archive") {
            o.archive = take();
        } else if (name == "--presets") {
            presets = take();
        } else if (name == "--sanitizers") {
            flag(o.sanitizers);
        } else if (name == "--tidy") {
            flag(o.tidy);
        } else if (name == "--quick") {
            flag(o.quick);
        } else if (name == "--root") {
            const std::string root = take();
            o.root = fs::path(std::u8string(root.begin(), root.end()));
        } else if (name == "--oracle") {
            const std::string oracle = take();
            o.oracle = fs::path(std::u8string(oracle.begin(), oracle.end()));
        } else if (name == "--replays") {
            replays = take();
        } else if (name == "--no-fuzz") {
            bool noFuzz = false;
            flag(noFuzz);
            o.fuzz = false;
        } else if (name == "-h" || name == "--help") {
            o.help = true;
        } else {
            throw std::invalid_argument("unknown argument " + args[i]);
        }
    }
    if (!presets.empty()) {
        o.presets = SplitList(presets);
    }
    if (!replays.empty()) {
        o.replays = SplitList(replays);
    }
    if (!o.replays.empty() && !o.root) {
        throw std::runtime_error("--replays needs --root");
    }
    if (!o.replays.empty() && o.archive.empty()) {
        throw std::runtime_error(std::string("--replays reads the archive's cache: ") + kLedgerNeeds);
    }
    return o;
}

std::optional<fs::path> LedgerArchive(const std::string& value)
{
    if (value.empty()) {
        return std::nullopt;
    }
    fs::path archive(std::u8string(value.begin(), value.end()));
    std::error_code ignored;
    if (!fs::is_directory(archive / "src", ignored)) {
        throw std::runtime_error("archive GameServer folder not found: " + value +
                                 " (pass --archive, or set VERITY_ARCHIVE or VERITY_GAME_DATA)");
    }
    return archive;
}

std::vector<std::string> PresetsOf(const Options& options)
{
    std::vector<std::string> presets = options.presets;
    if (presets.empty()) {
        std::vector<std::string> compilers;
        if (options.quick) {
            compilers = {Primary()};
        } else if (kWindows) {
            compilers = {"windows-clang", "windows-msvc", "windows-mingw-gcc"};
        } else if (std::string(kPrimary) == "macos-clang") {
            compilers = {"macos-clang"};
        } else {
            compilers = {"linux-clang", "linux-gcc"};
        }
        for (const std::string& compiler : compilers) {
            presets.push_back(compiler);
            presets.push_back(compiler + "-release");
        }
    }
    if (options.sanitizers) {
        presets.push_back(Primary() + "-asan");
        presets.push_back(Primary() + "-ubsan");
    }
    return presets;
}

std::vector<fs::path> NewCodeFiles(const fs::path& repo)
{
    static const std::vector<std::set<std::string>> kExcluded = {
        {"server", "src", "game"}, {"tests", "server", "golden"}, {"server", "src", "third_party"}};
    static const std::set<std::string> kSuffixes = {".c", ".cc", ".cpp", ".h", ".hpp"};
    std::vector<fs::path> files;
    for (const char* top : {"client/tools/assets", "compat", "server", "tests", "tools"}) {
        std::vector<fs::path> found;
        std::error_code ignored;
        if (!fs::is_directory(repo / top, ignored)) {
            continue;
        }
        for (const auto& entry : fs::recursive_directory_iterator(repo / top)) {
            const fs::path& path = entry.path();
            if (!entry.is_regular_file() || kSuffixes.count(path.extension().string()) == 0) {
                continue;
            }
            std::set<std::string> parts;
            for (const fs::path& part : path.lexically_relative(repo)) {
                parts.insert(Utf8(part));
            }
            const bool excluded = std::any_of(kExcluded.begin(), kExcluded.end(), [&](const std::set<std::string>& ex) {
                return std::includes(parts.begin(), parts.end(), ex.begin(), ex.end());
            });
            if (!excluded) {
                found.push_back(path);
            }
        }
        std::sort(found.begin(), found.end());
        files.insert(files.end(), found.begin(), found.end());
    }
    return files;
}

namespace {

// A path as the compile database and NewCodeFiles may both spell it: normal form, '/' separators, and on Windows
// without case.
std::string PathKey(const fs::path& path)
{
    const std::u8string generic = path.lexically_normal().generic_u8string();
    const std::string key(generic.begin(), generic.end());
#ifdef _WIN32
    return tools::Lower(key);
#else
    return key;
#endif
}

} // namespace

TidySources SplitTidySources(const std::vector<fs::path>& files, const std::string& compileCommands)
{
    const tools::JsonValue database = tools::ParseJson(compileCommands);
    if (database.kind != tools::JsonValue::Kind::Array) {
        throw std::runtime_error("compile_commands.json is not a JSON array");
    }
    std::set<std::string> compiled;
    for (const tools::JsonValue& entry : database.items) {
        const tools::JsonValue* file = entry.find("file");
        if (file == nullptr || file->kind != tools::JsonValue::Kind::String) {
            continue;
        }
        fs::path path = fs::path(std::u8string(file->text.begin(), file->text.end()));
        const tools::JsonValue* directory = entry.find("directory");
        if (path.is_relative() && directory != nullptr && directory->kind == tools::JsonValue::Kind::String) {
            path = fs::path(std::u8string(directory->text.begin(), directory->text.end())) / path;
        }
        compiled.insert(PathKey(path));
    }
    TidySources sources;
    for (const fs::path& f : files) {
        const std::string extension = f.extension().string();
        if (extension != ".cpp" && extension != ".cc" && extension != ".c") {
            continue;
        }
        (compiled.contains(PathKey(f)) ? sources.tidied : sources.skipped).push_back(f);
    }
    return sources;
}

int RunGate(const Options& options, const fs::path& repo, Environment env)
{
    env = tools::WithMsvcEnvironment(std::move(env));
    if (Find(env, "VCPKG_ROOT") == nullptr) {
        throw std::runtime_error("set VCPKG_ROOT to a vcpkg checkout");
    }
    const std::string primary = Primary();
    const std::vector<std::string> presets = PresetsOf(options);

    const std::vector<fs::path> files = NewCodeFiles(repo);
    Line("== format: " + std::to_string(files.size()) + " files");
    const std::string clangFormat = Tool("clang-format", env);
    for (std::size_t first = 0; first < files.size();) {
        std::vector<std::string> command{clangFormat, "--dry-run", "-Werror"};
        std::size_t length = 0;
        while (first < files.size() && (command.size() == 3 || length < kCommandLineBudget)) {
            command.push_back(Utf8(files[first].lexically_relative(repo)));
            length += command.back().size() + 1;
            ++first;
        }
        Run(command, env, repo);
    }

    std::vector<std::string> skipped;
    Line("== source ledger");
    if (const auto archive = LedgerArchive(options.archive)) {
        LedgerStep(*archive, repo);
    } else {
        Line(std::string("== check: ledger SKIPPED: ") + kLedgerNeeds);
        skipped.emplace_back("ledger");
    }

    for (const std::string& preset : presets) {
        Line("== " + preset);
        Run({"cmake", "--preset", preset}, env, repo);
        Run({"cmake", "--build", "--preset", preset, "-j", "4"}, env, repo);
        Run({"ctest", "--preset", preset, "-j", "4"}, env, repo);
    }

    if (options.tidy) {
        const fs::path database = repo / "build" / primary / "compile_commands.json";
        const TidySources sources = SplitTidySources(files, tools::ReadFile(database));
        Line("== clang-tidy: " + std::to_string(sources.tidied.size()) + " files");
        if (!sources.skipped.empty()) {
            Line("== clang-tidy: " + std::to_string(sources.skipped.size()) + " new-code sources not in " +
                 Utf8(database.lexically_relative(repo)) + ", not tidied:");
            for (const fs::path& f : sources.skipped) {
                Line("   " + Utf8(f.lexically_relative(repo)));
            }
        }
        std::vector<std::string> command{Tool("clang-tidy", env), "-p", Utf8(repo / "build" / primary),
                                         "--warnings-as-errors=*", "--quiet"};
        for (const fs::path& f : sources.tidied) {
            command.push_back(Utf8(f.lexically_relative(repo)));
        }
        Run(command, env, repo);
    }

    if (options.root) {
        const std::string root = Utf8(*options.root);
        const fs::path build = repo / "build" / primary / "server";
        const std::string server = Utf8(build / ("verity-server" + std::string(kExe)));
        const std::string dbtool = Utf8(build / ("verity-dbtool" + std::string(kExe)));
        // The live flows (tools/flows), from the same build.
        const std::string verityFlow =
            Utf8(repo / "build" / primary / "tools" / "flows" / ("verity-flow" + std::string(kExe)));
        auto live = [&](const std::string& name, std::vector<std::string> extra = {}) {
            std::vector<std::string> command{verityFlow, name, "--exe", server, "--dbtool", dbtool, "--root", root};
            command.insert(command.end(), extra.begin(), extra.end());
            Run(command, env, repo);
        };
        Line("== packet tests");
        if (std::find(presets.begin(), presets.end(), primary) == presets.end()) {
            Run({"cmake", "--preset", primary}, env, repo);
            Run({"cmake", "--build", "--preset", primary, "-j", "4"}, env, repo);
        }
        Line("== password flow");
        live("account",
             {"--mode", "legacy", "--golden", Utf8(repo / "tests" / "server" / "golden" / "account_flow_legacy.json")});
        live("account", {"--mode", "upgrade"});
        Line("== dbtool round trip");
        live("dbtool");
        Line("== sql flow");
        live("sql");
        Line("== folder flow");
        live("folder");
        live("packets", {"--oracle", Utf8(options.oracle)});
        Line("== listeners");
        live("listeners");
        Line("== proxy flow");
        live("proxy");
        Line("== resume flow");
        live("resume");
        Line("== walk flow");
        live("walk");
        Line("== v03 flow");
        live("v03");
        if (options.fuzz) {
            Line("== fuzz");
            const fs::path fuzzed = repo / "build" / (options.sanitizers ? primary + "-asan" : primary) / "server";
            const fs::path out = repo / "out" / "check-fuzz";
            fs::remove_all(out);
            fs::create_directories(out);
            Environment fuzzEnv = env;
            // quoted: a Windows path's drive colon would end the option, and ASan then refuses to start every child
            // ("expected '=' in ASAN_OPTIONS"), the dbtool included
            fuzzEnv["ASAN_OPTIONS"] = "log_path=\"" + Utf8(out / "asan") + "\":detect_leaks=0";
            Run({verityFlow, "fuzz", "--exe", Utf8(fuzzed / ("verity-server" + std::string(kExe))), "--dbtool",
                 Utf8(fuzzed / ("verity-dbtool" + std::string(kExe))), "--root", root, "--out", Utf8(out), "--short"},
                fuzzEnv, repo);
        }
    }

    if (!options.replays.empty()) {
        const std::string hooks = primary + "-hooks";
        Line("== " + hooks);
        Run({"cmake", "--preset", hooks}, env, repo);
        Run({"cmake", "--build", "--preset", hooks, "-j", "4"}, env, repo);
        const fs::path build = repo / "build" / hooks / "server";
        // ParseOptions refuses --replays without --root or an archive
        const std::optional<fs::path> archive = LedgerArchive(options.archive);
        if (!archive || !options.root) {
            throw std::runtime_error("--replays needs --root and the archive");
        }
        // verity-flow replay, from the hooks build too
        const std::string verityFlow =
            Utf8(repo / "build" / hooks / "tools" / "flows" / ("verity-flow" + std::string(kExe)));
        for (const std::string& name : options.replays) {
            Line("== lockstep replay " + name);
            Run({verityFlow, "replay", "--exe", Utf8(build / ("verity-server" + std::string(kExe))), "--dbtool",
                 Utf8(build / ("verity-dbtool" + std::string(kExe))), "--root", Utf8(*options.root), "--trace",
                 Utf8(options.oracle / "runs" / name / "full_trace.jsonl"), "--cache",
                 Utf8(*archive / "src" / "cache")},
                env, repo);
        }
    }

    std::string notes;
    for (const std::string& step : skipped) {
        notes += (notes.empty() ? "" : ", ") + step;
    }
    Line("check: OK" + (notes.empty() ? std::string() : " (skipped: " + notes + ")"));
    return 0;
}

} // namespace verity::check
