#include "ClientGate.h"

#include "Arguments.h"
#include "ClientBuild.h"
#include "ClientInventory.h"
#include "ClientLedger.h"

#include "verity/tools/Process.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"
#include "verity/tools/ToolMain.h"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <random>
#include <stdexcept>

namespace verity::clientdev::gate {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr bool kWindows = true;
constexpr char kPathSeparator = ';';
#else
constexpr bool kWindows = false;
constexpr char kPathSeparator = ':';
#endif

constexpr const char* kNeedsArchive =
    "the archived 0.0.28 client's source (--archive, VERITY_ARCHIVE or VERITY_GAME_DATA)";
constexpr const char* kNeedsArchive03 = "the archived 0.3.29K client's source (--archive-03 or VERITY_ARCHIVE_03)";
constexpr const char* kNeedsRelease = "the 1.0.0 release's packages (--release-1.0.0 or VERITY_RELEASE_1_0_0)";

std::string Text(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

fs::path FromText(const std::string& text)
{
    return fs::path(std::u8string(text.begin(), text.end()));
}

void Print(std::string_view text)
{
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
}

std::string Env(const tools::Environment& env, const std::string& name)
{
    const auto found = env.find(name);
    return found == env.end() ? std::string() : found->second;
}

struct Inputs {
    std::optional<std::string> archive;
    std::optional<std::string> archive03;
    std::optional<std::string> release;
};

// The unit test programs of each game tree's build (tests/client/CMakeLists.txt): the platform's, then the game
// units' own. The 0.3.29K tree is its own build (build --client 0.3.29k), with its own game-unit tests.
const std::vector<std::pair<std::string, std::vector<std::string>>>& TestPrograms()
{
    static const std::vector<std::pair<std::string, std::vector<std::string>>> programs = {
        {"0.0.28", {"client_tests", "client_game_tests"}}, {"0.3.29k", {"client_game_tests_0329k"}}};
    return programs;
}

class Gate {
public:
    Gate(fs::path repo, Inputs inputs)
        : repo_(std::move(repo)), inputs_(std::move(inputs)), env_(tools::CurrentEnvironment())
    {
        const std::string llvm = Env(env_, "VERITY_LLVM");
        llvm_ = FromText(llvm.empty() ? "C:/Tools/llvm-23.1.5" : llvm);
    }

    std::vector<std::string>& skipped() { return skipped_; }

    int stage(const std::string& name)
    {
        if (name == "format") {
            return format();
        }
        if (name == "inventory") {
            return inventory();
        }
        if (name == "ledger") {
            return ledger();
        }
        if (name == "native" || name == "sanitize" || name == "web" || name == "web_sanitize") {
            return buildAndTest(name.starts_with("web") ? "web" : "native", name.ends_with("sanitize"));
        }
        if (name == "probe") {
            return run({"node", "probe.mjs", Text(repo_ / "build" / "client-web-debug")}, repo_ / "tests" / "e2e");
        }
        if (name == "present") {
            return present();
        }
        return compat();
    }

private:
    // Runs `command` at the lowest priority, its output passed through as it comes (a long build shows its progress).
    int run(const std::vector<std::string>& command, const fs::path& folder = {},
            const tools::Environment* env = nullptr) const
    {
        std::string shown = "+";
        for (const std::string& argument : command) {
            shown += " " + argument;
        }
        Print(shown + "\n");
        tools::RunOptions options;
        options.folder = folder.empty() ? repo_ : folder;
        options.environment = env;
        options.out = Print;
        try {
            return tools::RunProcess(command, options);
        } catch (const std::runtime_error& error) {
            Print(std::string("check: ") + error.what() + "\n");
            return 1;
        }
    }

    // One of this program's own commands, run here, its exit code; an error it ends with is its message and 1.
    static int self(const std::string& shown, const std::function<int()>& command)
    {
        Print("+ verity-clientdev " + shown + "\n");
        try {
            return command();
        } catch (const std::exception& error) {
            Print(std::string("verity-clientdev: ") + error.what() + "\n");
            return 1;
        }
    }

    int skip(const std::string& what, const std::string& needs)
    {
        Print("== check: " + what + " SKIPPED: needs " + needs + "\n");
        skipped_.push_back(what);
        return 0;
    }

    std::vector<std::string> newCodeFiles() const
    {
        std::vector<std::string> files;
        for (const char* root : {"platform", "client", "tests/client"}) {
            std::error_code error;
            for (auto it = fs::recursive_directory_iterator(repo_ / root, error);
                 it != fs::recursive_directory_iterator(); it.increment(error)) {
                const std::u8string relative = it->path().lexically_relative(repo_).generic_u8string();
                const std::string generic(relative.begin(), relative.end());
                if (generic.starts_with("client/game/") || generic.starts_with("client/game-0.3.29k/")) {
                    continue;
                }
                const std::string name = Text(it->path().filename());
                if (it->is_regular_file() &&
                    (name.ends_with(".cpp") || name.ends_with(".h") || name.ends_with(".hpp"))) {
                    files.push_back(Text(fs::path(it->path()).make_preferred()));
                }
            }
        }
        std::sort(files.begin(), files.end());
        return files;
    }

    int format() const
    {
        const fs::path program = llvm_ / "bin" / (kWindows ? "clang-format.exe" : "clang-format");
        std::vector<std::string> command = {Text(fs::path(program).make_preferred()), "--dry-run", "-Werror"};
        const std::vector<std::string> files = newCodeFiles();
        command.insert(command.end(), files.begin(), files.end());
        return run(command);
    }

    std::optional<fs::path> archive() const
    {
        if (!inputs_.archive) {
            return std::nullopt;
        }
        if (!fs::is_directory(FromText(*inputs_.archive))) {
            throw tools::ExitError("check: the archive's GameClient/src not found: " + *inputs_.archive +
                                       " (from --archive, VERITY_ARCHIVE or VERITY_GAME_DATA)",
                                   1);
        }
        return FromText(*inputs_.archive);
    }

    std::optional<fs::path> archive03() const
    {
        if (inputs_.archive03) {
            if (!fs::is_directory(FromText(*inputs_.archive03))) {
                throw tools::ExitError("check: the 0.3.29K client's GameClient/src not found: " + *inputs_.archive03 +
                                           " (from --archive-03 or VERITY_ARCHIVE_03)",
                                       1);
            }
            return FromText(*inputs_.archive03).lexically_normal();
        }
        if (inputs_.archive) {
            // endless-online-archive's layout: 0.0.x/0.0.28/GameClient/src beside 0.3.x/GameClient/src
            const fs::path beside =
                FromText(*inputs_.archive) / ".." / ".." / ".." / ".." / "0.3.x" / "GameClient" / "src";
            if (fs::is_directory(beside)) {
                return beside.lexically_normal();
            }
        }
        return std::nullopt;
    }

    int inventory()
    {
        if (const auto source = archive()) {
            const std::string folder = Text(*source);
            if (const int code = self("inventory " + folder + " --unclassified",
                                      [&] { return inventory::Command({folder, "--unclassified"}); })) {
                return code;
            }
        } else {
            skip("inventory (0.0.28)", kNeedsArchive);
        }
        const auto source03 = archive03();
        if (!source03) {
            return skip("inventory (0.3.29K)", kNeedsArchive03);
        }
        const std::string folder = Text(*source03);
        return self("inventory " + folder + " --unclassified",
                    [&] { return inventory::Command({folder, "--unclassified"}); });
    }

    int ledger()
    {
        if (const auto source = archive()) {
            const std::string folder = Text(*source);
            if (const int code = self("ledger --archive " + folder,
                                      [&] { return ledger::Command({"--archive", folder, "--repo", Text(repo_)}); })) {
                return code;
            }
        } else {
            skip("ledger (0.0.28)", kNeedsArchive);
        }
        const auto source03 = archive03();
        if (!source03) {
            return skip("ledger (0.3.29K)", kNeedsArchive03);
        }
        const std::string folder = Text(*source03);
        return self("ledger --tree game-0.3.29k --archive " + folder, [&] {
            return ledger::Command({"--tree", "game-0.3.29k", "--archive", folder, "--repo", Text(repo_)});
        });
    }

    int buildClient(const std::vector<std::string>& args) const
    {
        std::string shown = "build";
        for (const std::string& arg : args) {
            shown += " " + arg;
        }
        return self(shown, [&] {
            build::Build(build::ParseOptions(args, env_), repo_, Print);
            return 0;
        });
    }

    static fs::path NewWorkFolder()
    {
        std::random_device random;
        for (int attempt = 0; attempt < 100; ++attempt) {
            const fs::path folder = fs::temp_directory_path() / ("verity-client-tests-" + std::to_string(random()));
            if (fs::create_directory(folder)) {
                return folder;
            }
        }
        throw std::runtime_error("cannot make a temporary folder");
    }

    int buildAndTest(const std::string& platform, bool sanitize) const
    {
        for (const auto& [client, programs] : TestPrograms()) {
            std::vector<std::string> args = {platform, "--client", client};
            if (sanitize) {
                args.emplace_back("--sanitize");
            }
            if (const int code = buildClient(args)) {
                return code;
            }
            std::string suffix = sanitize ? "-san" : "";
            if (client != "0.0.28") {
                suffix.append("-").append(client);
            }
            std::string buildName = "client-";
            buildName.append(platform).append("-debug").append(suffix);
            const fs::path buildDir = repo_ / "build" / buildName;
            // The game-unit tests write the folders the game writes (pub/, data/) where they run: a folder of their
            // own, so nothing lands in the repository, and what they leave is named.
            const fs::path work = NewWorkFolder();
            int code = 0;
            try {
                code = runTests(platform, sanitize, client, programs, buildDir, work);
            } catch (...) {
                fs::remove_all(work);
                throw;
            }
            std::vector<std::string> left;
            for (const auto& entry : fs::directory_iterator(work)) {
                left.push_back(Text(entry.path().filename()));
            }
            std::sort(left.begin(), left.end());
            if (!left.empty()) {
                std::string names;
                for (const std::string& name : left) {
                    names += (names.empty() ? "" : ", ") + name;
                }
                Print("check: the game-unit tests wrote " + names +
                      " in their working folder, as the game does (removed)\n");
            }
            std::error_code ignored;
            fs::remove_all(work, ignored);
            if (code != 0) {
                return code;
            }
        }
        return 0;
    }

    int runTests(const std::string& platform, bool sanitize, const std::string& client,
                 const std::vector<std::string>& programs, const fs::path& buildDir, const fs::path& work) const
    {
        if (platform == "native") {
            tools::Environment env = env_;
            // The build lists the folders the tree's programs need on PATH (the ASan runtime DLL).
            std::string extra;
            for (const std::string& line : tools::SplitLines(tools::ReadFile(buildDir / "runtime_path.txt"))) {
                if (!line.empty()) {
                    extra += line + kPathSeparator;
                }
            }
            env["PATH"] = extra + Env(env_, "PATH");
            const std::string exe = kWindows ? ".exe" : "";
            for (const std::string& name : programs) {
                if (const int code =
                        run({Text(fs::path(buildDir / "tests" / (name + exe)).make_preferred())}, work, &env)) {
                    return code;
                }
            }
            if (sanitize || !kWindows || client != "0.0.28") {
                return 0;
            }
            // The GDI rules against this machine's GDI (SEMANTICS.md #17, #23).
            return run({Text(fs::path(buildDir / "tests" / "client_gdi_oracle.exe").make_preferred())}, work, &env);
        }
        // Node 24 (V8 13.6) ships JSPI behind a flag; browsers from Chrome 137 have it on.
        for (const std::string& name : programs) {
            if (const int code = run({"node", "--experimental-wasm-jspi",
                                      Text(fs::path(buildDir / "tests" / (name + ".js")).make_preferred())},
                                     work)) {
                return code;
            }
        }
        return 0;
    }

    int present() const
    {
        // The Release test build, the page as shipped: the Debug build's runtime assertions refuse the iPhone's
        // Safari user agent before the game starts.
        if (const int code = buildClient({"web", "--config", "Release"})) {
            return code;
        }
        const fs::path e2e = repo_ / "tests" / "e2e";
        const std::string page = Text(repo_ / "build" / "client-web-release");
        if (const int code =
                run({"node", "present.mjs", page, "--quick", "--out", Text(repo_ / "out" / "check-present")}, e2e)) {
            return code;
        }
        if (const int code = run({"node", "unsupported.mjs", page}, e2e)) {
            return code;
        }
        // A browser from before the EO Verity rename: its storage moves to the new names (ADAPTATIONS.md).
        return run({"node", "storage-rename.mjs", page}, e2e);
    }

    int compat()
    {
        if (!inputs_.release) {
            return skip("compat", kNeedsRelease);
        }
        if (!fs::is_directory(FromText(*inputs_.release))) {
            Print("compat: the 1.0.0 release's packages not found: " + *inputs_.release + "\n");
            return 2;
        }
        if (const int code = buildClient({"web", "--config", "Release"})) {
            return code;
        }
        return run({"node", "compat-1.0.0.mjs", Text(repo_ / "build" / "client-web-release"), "--release",
                    *inputs_.release, "--out", Text(repo_ / "out" / "check-compat")},
                   repo_ / "tests" / "e2e");
    }

    fs::path repo_;
    Inputs inputs_;
    tools::Environment env_;
    fs::path llvm_;
    std::vector<std::string> skipped_;
};

std::vector<std::string> List(const std::string& text)
{
    std::vector<std::string> items;
    for (std::size_t from = 0;;) {
        const std::size_t comma = text.find(',', from);
        std::string item = text.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
        if (!item.empty()) {
            items.push_back(std::move(item));
        }
        if (comma == std::string::npos) {
            return items;
        }
        from = comma + 1;
    }
}

std::optional<std::string> NonEmpty(const std::string& value)
{
    return value.empty() ? std::nullopt : std::optional(value);
}

} // namespace

const std::vector<std::string>& Stages()
{
    static const std::vector<std::string> stages = {"format", "inventory",    "ledger", "native",  "sanitize",
                                                    "web",    "web_sanitize", "probe",  "present", "compat"};
    return stages;
}

int Command(const std::vector<std::string>& args, const fs::path& repo)
{
    const tools::Environment env = tools::CurrentEnvironment();
    const Arguments parsed(
        args,
        {{"--archive", true}, {"--archive-03", true}, {"--release-1.0.0", true}, {"--only", true}, {"--skip", true}},
        0);
    Inputs inputs;
    const std::string gameData = Env(env, "VERITY_GAME_DATA");
    std::optional<std::string> archiveDefault = NonEmpty(Env(env, "VERITY_ARCHIVE"));
    if (!archiveDefault && !gameData.empty()) {
        archiveDefault = Text(FromText(gameData) / "GameClient" / "src");
    }
    inputs.archive = parsed.has("--archive") ? NonEmpty(parsed.value("--archive").value_or("")) : archiveDefault;
    inputs.archive03 = parsed.has("--archive-03") ? NonEmpty(parsed.value("--archive-03").value_or(""))
                                                  : NonEmpty(Env(env, "VERITY_ARCHIVE_03"));
    inputs.release = parsed.has("--release-1.0.0") ? NonEmpty(parsed.value("--release-1.0.0").value_or(""))
                                                   : NonEmpty(Env(env, "VERITY_RELEASE_1_0_0"));
    const std::vector<std::string> only = List(parsed.value("--only").value_or(""));
    const std::vector<std::string> skip = List(parsed.value("--skip").value_or(""));
    // A name that is no stage is refused before any stage runs, never taken as a run of nothing.
    const auto refuseUnknown = [](const std::string& option, const std::vector<std::string>& names) {
        for (const std::string& name : names) {
            if (std::find(Stages().begin(), Stages().end(), name) == Stages().end()) {
                std::string known;
                for (const std::string& stage : Stages()) {
                    known += known.empty() ? "" : ", ";
                    known += stage;
                }
                std::string message = option;
                message.append(": no stage ").append(name).append(" (the stages: ").append(known).append(")");
                throw UsageError(message);
            }
        }
    };
    refuseUnknown("--only", only);
    refuseUnknown("--skip", skip);
    std::vector<std::string> selected;
    for (const std::string& stage : Stages()) {
        const bool chosen = only.empty() || std::find(only.begin(), only.end(), stage) != only.end();
        if (chosen && std::find(skip.begin(), skip.end(), stage) == skip.end()) {
            selected.push_back(stage);
        }
    }
    Gate gate(fs::absolute(repo), inputs);
    for (const std::string& stage : selected) {
        Print("== check: " + stage + "\n");
        if (const int code = gate.stage(stage)) {
            Print("== check FAILED at " + stage + " (exit " + std::to_string(code) + ")\n");
            return 1;
        }
    }
    const auto joined = [](const std::vector<std::string>& items) {
        std::string text;
        for (const std::string& item : items) {
            text += (text.empty() ? "" : ", ") + item;
        }
        return text;
    };
    if (!gate.skipped().empty()) {
        Print("== check passed, except what was SKIPPED for want of an input from outside the repository: " +
              joined(gate.skipped()) + "\n");
        return 0;
    }
    Print("== check passed: " + joined(selected) + "\n");
    return 0;
}

} // namespace verity::clientdev::gate
