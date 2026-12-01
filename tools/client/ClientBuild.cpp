#include "ClientBuild.h"

#include "Arguments.h"

#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <stdexcept>
#include <thread>

namespace verity::clientdev::build {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr bool kWindows = true;
constexpr char kPathSeparator = ';';
#else
constexpr bool kWindows = false;
constexpr char kPathSeparator = ':';
#endif

// The web Release build's optimisation level: -Oz (21% less wasm, 10% less with brotli, than -O3; the frame costs in
// play measured the same: docs/client/ARCHITECTURE.md, build).
constexpr std::string_view kWebReleaseOpt = "Oz";

const std::vector<std::string>& VcvarsCandidates()
{
    static const std::vector<std::string> vcvarsCandidates = {
        "C:/Program Files/Microsoft Visual Studio/18/Community/VC/Auxiliary/Build/vcvars32.bat",
        "C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Auxiliary/Build/vcvars32.bat",
    };
    return vcvarsCandidates;
}
constexpr std::string_view kNativeTarget = "i686-pc-windows-msvc";
constexpr std::string_view kAsanDll = "clang_rt.asan_dynamic-i386.dll";

std::string Text(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

fs::path FromText(const std::string& text)
{
    return fs::path(std::u8string(text.begin(), text.end()));
}

std::string Env(const tools::Environment& env, const std::string& name, const std::string& otherwise = {})
{
    const auto found = env.find(name);
    return found == env.end() ? otherwise : found->second;
}

std::vector<std::string> Split(const std::string& text, char separator)
{
    std::vector<std::string> parts;
    for (std::size_t from = 0;;) {
        const std::size_t at = text.find(separator, from);
        parts.push_back(text.substr(from, at == std::string::npos ? std::string::npos : at - from));
        if (at == std::string::npos) {
            return parts;
        }
        from = at + 1;
    }
}

std::string Lower(std::string text)
{
    return tools::Lower(std::move(text));
}

std::string NativeSanitize(const tools::Environment& env)
{
    return Env(env, "VERITY_NATIVE_SANITIZE", "undefined");
}

tools::Environment WebEnvironment(tools::Environment env)
{
    const fs::path emsdk = FromText(Env(env, "VERITY_EMSDK", "C:/Tools/emsdk"));
    std::vector<std::string> folders = {Text(emsdk / "upstream" / "emscripten")};
    std::vector<std::string> nodes;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(emsdk / "node", error)) {
        nodes.push_back(Text(entry.path().filename()));
    }
    if (error) {
        throw std::runtime_error(Text(emsdk / "node") + ": not found (set VERITY_EMSDK to an emsdk 7.0.1 checkout)");
    }
    std::sort(nodes.begin(), nodes.end());
    for (const std::string& node : nodes) {
        folders.push_back(Text(emsdk / "node" / FromText(node) / "bin"));
    }
    env["EMSDK"] = Text(emsdk);
    env["EM_CONFIG"] = Text(emsdk / ".emscripten");
    // Port downloads (SDL3) through the system curl: emsdk's own downloader has no access to the Windows certificate
    // store, so it fails certificate checks on this machine. The port's SHA-512 is still checked.
    if (!env.contains("EMCC_USE_CURL")) {
        env["EMCC_USE_CURL"] = "1";
    }
    std::string path;
    for (const std::string& folder : folders) {
        path += folder + kPathSeparator;
    }
    env["PATH"] = path + Env(env, "PATH");
    return env;
}

// True when the MSVC toolset has its AddressSanitizer component (stl_asan.lib), which ASan links.
bool HasAsanStl(const tools::Environment& env)
{
    for (const std::string& folder : Split(Env(env, "LIB"), kPathSeparator)) {
        if (!folder.empty() && fs::is_regular_file(FromText(folder) / "stl_asan.lib")) {
            return true;
        }
    }
    return false;
}

// The environment vcvars32.bat sets up (MSVC headers and libraries for clang-cl). A sanitizer build takes the first
// installed toolset that has the ASan component.
tools::Environment MsvcEnvironment(const tools::Environment& env, bool needAsan)
{
    std::vector<std::string> candidates;
    if (const std::string chosen = Env(env, "VERITY_VCVARS"); !chosen.empty()) {
        candidates.push_back(chosen);
    } else {
        std::copy_if(VcvarsCandidates().begin(), VcvarsCandidates().end(), std::back_inserter(candidates),
                     [](const std::string& path) { return fs::is_regular_file(FromText(path)); });
    }
    if (candidates.empty()) {
        throw std::runtime_error("no vcvars32.bat found; set VERITY_VCVARS");
    }
    for (const std::string& vcvars : candidates) {
        tools::Environment loaded = tools::VcvarsEnvironment(FromText(vcvars), env);
        if (!needAsan || HasAsanStl(loaded)) {
            return loaded;
        }
    }
    throw std::runtime_error("no MSVC toolset with the AddressSanitizer component (stl_asan.lib); install it or set "
                             "VERITY_VCVARS");
}

tools::Environment NativeEnvironment(const tools::Environment& env, bool needAsan)
{
    tools::Environment native = kWindows ? MsvcEnvironment(env, needAsan) : env;
    native["PATH"] =
        Text(FromText(Env(env, "VERITY_LLVM", "C:/Tools/llvm-23.1.5")) / "bin") + kPathSeparator + Env(native, "PATH");
    return native;
}

// Folders a native program of this build needs on PATH: the x86 ASan runtime DLL, which the MSVC toolset ships
// (LLVM's Windows package has the x86_64 one only).
std::vector<std::string> RuntimeFolders(const tools::Environment& env, bool sanitize)
{
    if (!sanitize || NativeSanitize(env).find("address") == std::string::npos) {
        return {};
    }
    for (const std::string& folder : Split(Env(env, "PATH"), kPathSeparator)) {
        if (!folder.empty() && fs::is_regular_file(FromText(folder) / std::string(kAsanDll))) {
            return {folder};
        }
    }
    throw std::runtime_error(std::string(kAsanDll) + " not found on the MSVC toolset's PATH");
}

std::string DefaultOpt(const Options& options)
{
    return options.platform == "web" && options.config == "Release" ? std::string(kWebReleaseOpt) : std::string();
}

void Run(const std::vector<std::string>& command, const tools::Environment& env,
         const std::function<void(std::string_view)>& print)
{
    std::string shown = "+";
    for (const std::string& argument : command) {
        shown += " " + argument;
    }
    print(shown + "\n");
    tools::RunOptions options;
    options.environment = &env;
    options.out = print;
    // The program is the one on this process's PATH, the cmake the developer runs: the build's environment puts
    // emsdk's or the MSVC toolset's folders first, and Visual Studio's own CMake is among the latter.
    std::vector<std::string> resolved = command;
    if (const auto program = tools::FindProgram(command[0], tools::CurrentEnvironment())) {
        resolved[0] = Text(*program);
    }
    // The output comes through as it is written, so a long build shows its progress.
    if (const int code = tools::RunProcess(resolved, options); code != 0) {
        throw std::runtime_error("command failed with exit code " + std::to_string(code) + ": " + command[0]);
    }
}

void Print(std::string_view text)
{
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
}

} // namespace

Options ParseOptions(const std::vector<std::string>& args, const tools::Environment& env)
{
    const Arguments parsed(args,
                           {{"--config", true},
                            {"--sanitize"},
                            {"--target", true, true},
                            {"--play-lan"},
                            {"--operator"},
                            {"--desktop"},
                            {"--client", true},
                            {"--tests-only"},
                            {"--jobs", true},
                            {"--keep-going"},
                            {"--probe", true, false, true},
                            {"--opt", true}},
                           1);
    const auto oneOf = [](const std::string& value, const std::set<std::string>& choices, const std::string& what) {
        if (!choices.contains(value)) {
            throw UsageError(what + ": invalid choice: " + value);
        }
        return value;
    };
    Options options;
    if (parsed.positional().empty()) {
        throw UsageError("the platform is required: web or native");
    }
    options.platform = oneOf(parsed.positional()[0], {"web", "native"}, "platform");
    options.config =
        oneOf(parsed.value("--config").value_or("Debug"), {"Debug", "Release", "RelWithDebInfo"}, "--config");
    options.sanitize = parsed.has("--sanitize");
    options.targets = parsed.values("--target");
    options.playLan = parsed.has("--play-lan");
    options.operatorBuild = parsed.has("--operator");
    options.desktop = parsed.has("--desktop");
    options.client = oneOf(parsed.value("--client").value_or("0.0.28"), {"0.0.28", "0.3.29k", "both"}, "--client");
    options.testsOnly = parsed.has("--tests-only");
    if (const auto jobs = parsed.value("--jobs")) {
        options.jobs = WholeNumber(*jobs, "--jobs");
    } else {
        const std::string fromEnv = Env(env, "VERITY_BUILD_JOBS", "0");
        const int chosen = fromEnv.empty() ? 0 : WholeNumber(fromEnv, "VERITY_BUILD_JOBS");
        options.jobs = chosen != 0 ? chosen : static_cast<int>(std::max(1U, std::thread::hardware_concurrency()));
    }
    options.keepGoing = parsed.has("--keep-going");
    if (parsed.has("--probe")) {
        const std::string probe = parsed.value("--probe").value_or("");
        options.probe = probe.empty() ? "both" : oneOf(probe, {"stack", "heap", "both"}, "--probe");
    }
    if (const auto opt = parsed.value("--opt")) {
        options.opt = oneOf(*opt, {"O3", "Os", "Oz"}, "--opt");
    }
    if (!options.opt.empty() && options.config != "Release") {
        throw UsageError("--opt is for --config Release");
    }
    if (!options.probe.empty() && options.playLan) {
        throw UsageError("--probe is never a play build");
    }
    if (options.operatorBuild && (options.platform != "web" || options.config != "Release")) {
        throw UsageError("--operator is a web Release build");
    }
    if (options.operatorBuild && (options.playLan || !options.probe.empty() || options.sanitize)) {
        throw UsageError("--operator is its own build: no --play-lan, --probe or --sanitize");
    }
    if (options.desktop && (options.platform != "native" || options.config != "Release")) {
        throw UsageError("--desktop is a native Release build");
    }
    if (options.desktop &&
        (options.operatorBuild || options.playLan || !options.probe.empty() || options.sanitize || options.testsOnly)) {
        throw UsageError("--desktop is its own build: no --operator, --play-lan, --probe, --sanitize or --tests-only");
    }
    return options;
}

std::string FolderName(const Options& options)
{
    const std::string defaultOpt = DefaultOpt(options);
    const std::string opt = options.opt.empty() ? defaultOpt : options.opt;
    std::string suffix;
    suffix += options.sanitize ? "-san" : "";
    suffix += options.playLan ? "-play" : "";
    suffix += options.operatorBuild ? "-operator" : "";
    suffix += options.desktop ? "-desktop" : "";
    suffix += !opt.empty() && opt != defaultOpt ? "-" + Lower(opt) : "";
    suffix += options.probe.empty() ? "" : options.probe == "both" ? "-probe" : "-probe-" + options.probe;
    suffix += options.client == "0.0.28" ? "" : "-" + options.client;
    suffix += options.testsOnly ? "-tests" : "";
    return "client-" + options.platform + "-" + Lower(options.config) + suffix;
}

std::vector<std::string> ConfigureCommand(const Options& options, const fs::path& repo, const tools::Environment& env,
                                          const fs::path& tool)
{
    const fs::path buildDir = repo / "build" / FolderName(options);
    std::vector<std::string> configure = {"cmake",
                                          "-S",
                                          Text(repo / "client"),
                                          "-B",
                                          Text(buildDir),
                                          "-G",
                                          "Ninja",
                                          "-DCMAKE_BUILD_TYPE=" + options.config};
    if (options.platform == "web") {
        const fs::path emsdk = FromText(Env(env, "VERITY_EMSDK", "C:/Tools/emsdk"));
        configure.push_back("-DCMAKE_TOOLCHAIN_FILE=" + Text(emsdk / "upstream" / "emscripten" / "cmake" / "Modules" /
                                                             "Platform" / "Emscripten.cmake"));
        if (options.sanitize) {
            configure.emplace_back("-DVERITY_SANITIZE=address;undefined");
        }
    } else {
        configure.insert(configure.end(), {"-DCMAKE_C_COMPILER=clang-cl", "-DCMAKE_CXX_COMPILER=clang-cl",
                                           "-DCMAKE_C_COMPILER_TARGET=" + std::string(kNativeTarget),
                                           "-DCMAKE_CXX_COMPILER_TARGET=" + std::string(kNativeTarget)});
        if (options.sanitize) {
            configure.push_back("-DVERITY_SANITIZE=" + NativeSanitize(env));
        }
    }
    const std::string probe = options.probe == "both" ? "stack;heap" : options.probe;
    configure.push_back("-DVERITY_UNINIT_PROBE=" + probe);
    configure.push_back(std::string("-DVERITY_GUARD_ALLOW_LAN=") + (options.playLan ? "ON" : "OFF"));
    // The desktop client dials what the player's setup.ini names, as the operator's page does (ConnectionGuard.h).
    const bool operatorGuard = options.operatorBuild || options.desktop;
    configure.push_back(std::string("-DVERITY_OPERATOR_BUILD=") + (operatorGuard ? "ON" : "OFF"));
    configure.push_back(std::string("-DVERITY_DESKTOP_CLIENT=") + (options.desktop ? "ON" : "OFF"));
    // The play, operator and desktop builds keep no test hooks (the logs and stats only the e2e tests read).
    configure.push_back(std::string("-DVERITY_TEST_HOOKS=") + (options.playLan || operatorGuard ? "OFF" : "ON"));
    // Which game tree the build makes (client/CMakeLists.txt): 0.0.28's by default, as every 1.0.0 build did.
    const bool game0028 = options.client == "0.0.28" || options.client == "both";
    const bool game0329k = options.client == "0.3.29k" || options.client == "both";
    configure.push_back(std::string("-DVERITY_CLIENT_GAME=") + (game0028 ? "ON" : "OFF"));
    configure.push_back(std::string("-DVERITY_CLIENT_GAME_0329K=") + (game0329k ? "ON" : "OFF"));
    configure.push_back(std::string("-DVERITY_SDL3=") + (options.testsOnly ? "OFF" : "ON"));
    const std::string opt = options.opt.empty() ? DefaultOpt(options) : options.opt;
    if (!opt.empty()) {
        // CMake passes the configuration's flags to the link step too, where emcc runs wasm-opt at the same level.
        configure.push_back("-DCMAKE_C_FLAGS_RELEASE=-" + opt + " -DNDEBUG");
        configure.push_back("-DCMAKE_CXX_FLAGS_RELEASE=-" + opt + " -DNDEBUG");
    }
    configure.push_back("-DVERITY_CLIENT_TOOL=" + Text(tool));
    return configure;
}

std::vector<std::string> BuildCommand(const Options& options, const fs::path& repo)
{
    std::vector<std::string> build = {"cmake", "--build", Text(repo / "build" / FolderName(options)), "--parallel",
                                      std::to_string(std::max(1, options.jobs))};
    if (!options.targets.empty()) {
        build.emplace_back("--target");
        build.insert(build.end(), options.targets.begin(), options.targets.end());
    }
    if (options.keepGoing) {
        build.insert(build.end(), {"--", "-k", "0"});
    }
    return build;
}

void Build(const Options& options, const fs::path& repo, const std::function<void(std::string_view)>& print)
{
    const tools::Environment current = tools::CurrentEnvironment();
    const tools::Environment env =
        options.platform == "web" ? WebEnvironment(current) : NativeEnvironment(current, options.sanitize);
    // Configure every time: cheap on a configured tree, and it picks up new CMakeLists before a targeted build.
    Run(ConfigureCommand(options, repo, current, tools::ProgramPath()), env, print);
    Run(BuildCommand(options, repo), env, print);
    if (options.platform == "native") {
        std::string listed;
        for (const std::string& folder : RuntimeFolders(env, options.sanitize)) {
            listed += (listed.empty() ? "" : "\n") + folder;
        }
        tools::WriteFile(repo / "build" / FolderName(options) / "runtime_path.txt", listed);
    }
}

int Command(const std::vector<std::string>& args, const fs::path& repo)
{
    tools::LowerOwnPriority();
    const Options options = ParseOptions(args, tools::CurrentEnvironment());
    Build(options, fs::absolute(repo), Print);
    return 0;
}

} // namespace verity::clientdev::build
