#include "Release.h"

#include "Fonts.h"

#include "verity/tools/Fingerprint.h"
#include "verity/tools/Json.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <sstream>
#include <utility>

namespace verity::release {

namespace {

using tools::ReadFile;
using tools::Sha256Hex;
using tools::WriteFile;
using Names = std::vector<std::string>;

#ifdef _WIN32
constexpr bool kWindows = true;
#else
constexpr bool kWindows = false;
#endif

Names Joined(std::initializer_list<Names> lists)
{
    Names out;
    for (const Names& list : lists) {
        out.insert(out.end(), list.begin(), list.end());
    }
    return out;
}

// dict.update: `more` into `files`, its files replacing any of the same path.
void Update(Files& files, Files more)
{
    for (auto& [path, data] : more) {
        files[path] = std::move(data);
    }
}

Names Under(const std::string& folder, const Names& names)
{
    Names out;
    for (const std::string& name : names) {
        std::string path = folder;
        path.append("/").append(name);
        out.push_back(std::move(path));
    }
    return out;
}

// Nothing licensed or private ever goes in a package, wherever it sits. Extensions: the 0.0.28 data files (graphics,
// maps, pub files, quests, sounds, music), fonts, sound banks, databases, certificates and keys, debug files.
const std::set<std::string>& DeniedSuffixes()
{
    static const std::set<std::string> deniedSuffixes = {
        ".egf",  ".emf", ".eif",  ".enf",   ".esf", ".ecf",    ".edf",     ".eqf", ".ems", ".mid",
        ".midi", ".wav", ".mp3",  ".ogg",   ".dls", ".sf2",    ".sf3",     ".ttf", ".otf", ".ttc",
        ".fon",  ".fnt", ".woff", ".woff2", ".bmp", ".sqlite", ".sqlite3", ".db",  ".pem", ".key",
        ".crt",  ".p12", ".pfx",  ".pdb",   ".ilk", ".idb",    ".map",     ".pw",
    };
    return deniedSuffixes;
}
// Folder names the game data and the asset step use, and the TDx library's.
const std::set<std::string>& DeniedFolders()
{
    static const std::set<std::string> deniedFolders = {"assets", "gfx",     "sfx",  "mfx",    "jbox", "maps",
                                                        "pub",    "quests",  "help", "screen", "data", "music",
                                                        "egf",    "startup", "logs", "tdx"};
    return deniedFolders;
}
// File names, matched without case: the music bank and anything derived from it, the TDx library, a live server
// config (it can hold a database password), environment files.
const Names& DeniedNames()
{
    static const Names deniedNames = {"*gm.dls*", "gm-*",     "tdx*",       "verity.ini", "server.ini",
                                      ".env*",    "*.sqlite", "*.sqlite-*", "*.db-*"};
    return deniedNames;
}
// Text that has no business in a package.
const Names& DeniedText()
{
    static const Names deniedText = {"PRIVATE KEY-----"};
    return deniedText;
}
// The root files copied into every package when they exist (the licence and the notices).
const Names& RootNotices()
{
    static const Names rootNotices = {"LICENSE*", "NOTICE*", "THIRD_PARTY_NOTICES*", "COPYING*"};
    return rootNotices;
}

const Names& CommonAllowed()
{
    static const Names commonAllowed = {kManifest,  "QUICKSTART.md", "CHANGELOG.md",         "VERSION",
                                        "LICENSE*", "NOTICE*",       "THIRD_PARTY_NOTICES*", "COPYING*"};
    return commonAllowed;
}
// The licence and the third-party notices at the repository's root: a package without them is not packed.
const Names& CommonRequired()
{
    static const Names commonRequired = {kManifest, "QUICKSTART.md", "CHANGELOG.md",
                                         "VERSION", "LICENSE",       "THIRD_PARTY_NOTICES.md"};
    return commonRequired;
}
const Names& ServerExtras()
{
    static const Names serverExtras = {"config/verity.example.ini", "sql/schema.sqlite.sql", "sql/schema.mysql.sql"};
    return serverExtras;
}
// The Wine face's corresponding source (LGPL 2.1 section 4) and the conversion programs (Fonts.h).
const Names& FontSource()
{
    static const Names fontSource =
        Under("fonts/source",
              {"README.txt", "ms_sans_serif.sfd", "debian-fstype.patch", "genttf.ff", "sfnt2fon.c",
               "sfnt2fon-Makefile.in", "Wine-LICENSE", "Wine-AUTHORS", "verity-Fonts.cpp", "verity-FontGen.cpp"});
    return fontSource;
}
// The programs each tools package holds, built for its OS (".exe" on Windows): the world tool
// (docs/server/EOSERV_IMPORT.md), and the asset step with its music bank and its 0.3 graphics updates.
const Names& ToolProgramNames()
{
    static const Names toolProgramNames = {"verity-worldtool", "verity-assets", "verity-soundfont", "verity-egfpatch"};
    return toolProgramNames;
}
// The desktop clients, from 1.3.0 (".exe" on Windows): both game versions, 32-bit x86 on Windows and Linux and 64-bit
// arm64 on macOS (docs/client/ADAPTATIONS.md, "The desktop client"), with the setup.ini a player fills in and each
// version's preset.
const Names& ClientProgramNames()
{
    static const Names clientProgramNames = {"verity_client", "verity_client-0.3.29k"};
    return clientProgramNames;
}
const Names& ClientExtras()
{
    static const Names clientExtras = {"examples/setup.ini", "presets/*/setup.ini", "presets/*/README.txt"};
    return clientExtras;
}
// The Linux package's desktop entry and its icon.
const Names& ClientLinuxDesktop()
{
    static const Names clientLinuxDesktop = {"verity-client.desktop", "verity-client.png"};
    return clientLinuxDesktop;
}
// The program both server packages hold beside the server and the dbtool, from 1.3.0: an operator moving a server
// starts from either package.
constexpr const char* kWorldTool = "verity-worldtool";
// 1.3.0: the migration guide (docs/MIGRATING_FROM_EOSERV.md), in the tools package and in both server packages: an
// operator moving a server starts from either.
const Names& GuideSince1_3()
{
    static const Names guideSince1_3 = {kGuide};
    return guideSince1_3;
}
Names DockerSince1_3()
{
    Names out;
    for (const auto& entry : DockerLayout()) {
        out.push_back(entry.first);
    }
    return out;
}
const Names& WebIconsSince1_3()
{
    static const Names webIconsSince1_3 =
        Joined({Names(Under("site", PageIcons())), Names(Under(kSite0329k, PageIcons()))});
    return webIconsSince1_3;
}
// 1.2.0: the 0.3.29K client with its fixes on and the server's 0.3 extras (presets/0.3.29k-extended/README.txt).
const std::set<std::string>& PresetsSince1_2()
{
    static const std::set<std::string> presetsSince1_2 = {"0.3.29k-extended"};
    return presetsSince1_2;
}
const Names& PresetSite()
{
    static const Names presetSite = {"setup.ini", "verity-site.json"};
    return presetSite;
}
const Names& PresetServer()
{
    static const Names presetServer = {"verity.ini.fragment"};
    return presetServer;
}
// Each preset's README (what the preset is and how to use it) goes in every package that ships the preset.
constexpr const char* kPresetReadme = "README.txt";

Names PresetPaths(bool since1_2, const Names& names)
{
    Names out;
    for (const std::string& version : PresetVersions()) {
        if (PresetsSince1_2().contains(version) != since1_2) {
            continue;
        }
        for (const std::string& name : names) {
            std::string path = "presets/";
            path.append(version).append("/").append(name);
            out.push_back(std::move(path));
        }
    }
    return out;
}

const Names& ServerPresetNames()
{
    static const Names serverPresetNames = Joined({PresetServer(), Names{kPresetReadme}});
    return serverPresetNames;
}

// 1.3.0: the LXC container template (docs/server/LXC.md). EO Verity's files in it are the Linux server package's
// (without its Docker files) at the Docker image's places, with the template's own QUICKSTART.md, the unit and the
// manifest (LxcPath).
constexpr const char* kLxcBin = "usr/local/bin/";
const std::string& LxcManifest()
{
    static const std::string manifest = std::string(kLxcShare) + "/" + kManifest;
    return manifest;
}
// What else a Proxmox VE CT template and an Incus image need of the system: Debian's os-release (Proxmox VE reads
// etc/debian_version for the container's type), systemd, and the network, host name and hosts files the host
// rewrites.
const Names& LxcSystem()
{
    static const Names system = {"usr/lib/os-release",     "etc/debian_version", "etc/passwd",
                                 "etc/network/interfaces", "etc/hostname",       "etc/hosts",
                                 "usr/lib/systemd/systemd"};
    return system;
}
// Where the system's files may be. Nothing else is checked by name: the deny-list still runs on every file.
const Names& LxcAllowed()
{
    static const Names allowed = {"etc/*", "usr/*", "var/*", "root/*"};
    return allowed;
}
// Folders the container's runtime fills: the template holds none of their contents.
const Names& LxcRuntimeFolders()
{
    static const Names folders = {"dev/", "proc/", "sys/", "run/", "tmp/", "var/tmp/"};
    return folders;
}
const Names& IncusFiles()
{
    static const Names files = {"metadata.yaml", "templates/hostname.tpl"};
    return files;
}
constexpr unsigned kServerUid = 10001; // the server's user, as in the Docker image

Names ToolPrograms(bool windows)
{
    Names out;
    for (const std::string& program : ToolProgramNames()) {
        out.push_back(windows ? program + ".exe" : program);
    }
    return out;
}

Names ClientPrograms(bool windows)
{
    Names out;
    for (const std::string& program : ClientProgramNames()) {
        out.push_back(windows ? program + ".exe" : program);
    }
    return out;
}

std::vector<Package> MakePackages()
{
    const Names docker = DockerSince1_3();
    const Names serverAllowed = {"presets/*/verity.ini.fragment", "presets/*/README.txt", kGuide};
    const std::string worldExe = std::string(kWorldTool) + ".exe";
    std::vector<Package> packages;
    packages.push_back({"windows",
                        "server-windows-x64",
                        "zip",
                        Joined({CommonAllowed(), ServerExtras(),
                                Names{"verity-server.exe", "verity-dbtool.exe", worldExe}, serverAllowed}),
                        Joined({CommonRequired(), ServerExtras(), Names{"verity-server.exe", "verity-dbtool.exe"}}),
                        {{"1.1.0", ServerPresets()},
                         {"1.2.0", ServerPresets1_2()},
                         {"1.3.0", Joined({GuideSince1_3(), Names{worldExe}})}}});
    packages.push_back({"linux",
                        "server-linux-x64",
                        "tar.gz",
                        Joined({CommonAllowed(), ServerExtras(), Names{"verity-server", "verity-dbtool", kWorldTool},
                                serverAllowed, docker}),
                        Joined({CommonRequired(), ServerExtras(), Names{"verity-server", "verity-dbtool"}}),
                        {{"1.1.0", ServerPresets()},
                         {"1.2.0", ServerPresets1_2()},
                         {"1.3.0", Joined({GuideSince1_3(), docker, Names{kWorldTool}})}}});
    const std::string site0329kScripts = std::string(kSite0329k) + "/verity-*.js";
    packages.push_back({"web",
                        "web",
                        "zip",
                        Joined({CommonAllowed(), WebSite(), WebSite0329k(), WebIconsSince1_3(),
                                Names{"site/verity-*.js", site0329kScripts, "examples/setup.ini", "presets/*/setup.ini",
                                      "presets/*/verity-site.json", "presets/*/README.txt"}}),
                        Joined({CommonRequired(), WebSite(), Names{"examples/setup.ini"}}),
                        {{"1.1.0", Joined({WebPresets(), WebSite0329k()})},
                         {"1.2.0", WebPresets1_2()},
                         {"1.3.0", WebIconsSince1_3()}}});
    // The tools packages, one per OS.
    const Names faces = {"fonts/MS_Sans_Serif-*.eofont", "fonts/Arial-*.eofont"};
    const Names requiredFaces = {"fonts/MS_Sans_Serif-8.eofont", "fonts/Arial-7.eofont"};
    for (const bool windows : {true, false}) {
        const Names programs = ToolPrograms(windows);
        packages.push_back({windows ? "tools-windows" : "tools-linux",
                            windows ? "tools-windows-x64" : "tools-linux-x64",
                            windows ? "zip" : "tar.gz",
                            Joined({CommonAllowed(), ToolsFiles(), programs, faces}),
                            Joined({CommonRequired(), ToolsFiles(), programs, requiredFaces}),
                            {}});
    }
    // The desktop clients, one per OS, from 1.3.0.
    for (const bool windows : {true, false}) {
        const Names clients = ClientPrograms(windows);
        const Names desktop = windows ? Names{} : ClientLinuxDesktop();
        packages.push_back({windows ? "client-windows" : "client-linux",
                            windows ? "client-windows-x86" : "client-linux-x86",
                            windows ? "zip" : "tar.gz",
                            Joined({CommonAllowed(), clients, ClientExtras(), desktop}),
                            Joined({CommonRequired(), clients, Names{"examples/setup.ini"}, desktop}),
                            {}});
    }
    // The LXC template and its Incus metadata, from 1.3.0 (no earlier release has them).
    packages.push_back({"lxc", "lxc-amd64", "tar.xz", LxcAllowed(), Joined({LxcFiles(), LxcSystem()}), {}, true});
    packages.push_back({"lxc-incus", "lxc-incus-metadata", "tar.xz", IncusFiles(), IncusFiles(), {}, true});
    // The macOS packages (1.3.0 on): the Linux tarballs' files but Docker's, with the programs built for macOS; the
    // desktop clients' package is the Linux one's without its desktop entry.
    packages.push_back(
        {"macos",
         "server-macos-arm64",
         "tar.gz",
         Joined({CommonAllowed(), ServerExtras(), Names{"verity-server", "verity-dbtool", kWorldTool}, serverAllowed}),
         Joined({CommonRequired(), ServerExtras(), ServerPresets1_2(), GuideSince1_3(),
                 Names{"verity-server", "verity-dbtool", kWorldTool}}),
         {}});
    const Names programs = ToolPrograms(false);
    packages.push_back({"tools-macos",
                        "tools-macos-arm64",
                        "tar.gz",
                        Joined({CommonAllowed(), ToolsFiles(), programs, faces}),
                        Joined({CommonRequired(), ToolsFiles(), programs, requiredFaces}),
                        {}});
    const Names clients = ClientPrograms(false);
    packages.push_back({"client-macos",
                        "client-macos-arm64",
                        "tar.gz",
                        Joined({CommonAllowed(), clients, ClientExtras()}),
                        Joined({CommonRequired(), clients, Names{"examples/setup.ini"}}),
                        {}});
    return packages;
}

std::string Indented(const std::vector<std::string>& lines)
{
    std::string text;
    for (const std::string& line : lines) {
        text += "\n  " + line;
    }
    return text;
}

void Append(std::vector<std::string>& problems, std::vector<std::string> more)
{
    for (std::string& problem : more) {
        problems.push_back(std::move(problem));
    }
}

bool AtLeast(const std::string& version, const std::string& since)
{
    return VersionKey(version) >= VersionKey(since);
}

// The path's parts, as PurePosixPath gives them: no empty or "." parts.
Names PartsOf(const std::string& path)
{
    Names parts;
    std::size_t at = 0;
    if (!path.empty() && path[0] == '/') {
        parts.emplace_back("/");
    }
    while (at <= path.size()) {
        const std::size_t slash = std::min(path.find('/', at), path.size());
        const std::string part = path.substr(at, slash - at);
        if (!part.empty() && part != ".") {
            parts.push_back(part);
        }
        at = slash + 1;
    }
    return parts;
}

// The names in `folder` matching `pattern`, sorted (without case on Windows).
Names Glob(const fs::path& folder, const std::string& pattern)
{
    Names out;
    std::error_code error;
    if (!fs::is_directory(folder, error)) {
        return out;
    }
    for (const auto& entry : fs::directory_iterator(folder, error)) {
        const std::string name = reinterpret_cast<const char*>(entry.path().filename().u8string().c_str());
        const bool matches =
            kWindows ? NameMatches(tools::Lower(name), tools::Lower(pattern)) : NameMatches(name, pattern);
        if (matches) {
            out.push_back(name);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// A path for a message, with the system's separators (a name joined with '/' shows '\' on Windows).
std::string PathText(const fs::path& path)
{
    const std::u8string text = fs::path(path).make_preferred().u8string();
    return std::string(text.begin(), text.end());
}

std::string Read(const fs::path& path)
{
    std::error_code error;
    if (!fs::is_regular_file(path, error)) {
        throw ReleaseError(PathText(path) + ": not built (run without --no-build)");
    }
    return ReadFile(path);
}

// A JSON member read back, as a message shows it: a string in single quotes, a missing one as None.
std::string ReprOf(const tools::JsonValue* value)
{
    if (value == nullptr) {
        return "None";
    }
    if (value->kind == tools::JsonValue::Kind::String) {
        return "'" + value->text + "'";
    }
    return tools::WriteJson(*value);
}

tools::JsonValue ReadJson(const std::string& text)
{
    tools::JsonReading reading;
    reading.wholeNumbersOnly = false;
    reading.repeatedMembers = true;
    return tools::ParseJson(text, reading);
}

void Say(const std::function<void(const std::string&)>& say, const std::string& line)
{
    if (say) {
        say(line);
    }
}

void Run(const Layout& layout, const std::vector<std::string>& command, const tools::Environment& env,
         const std::function<void(const std::string&)>& say)
{
    Say(say, "$ " + tools::ShownCommand(command));
    tools::RunOptions options;
    options.folder = layout.repo;
    options.environment = &env;
    options.out = [](std::string_view piece) {
        std::fwrite(piece.data(), 1, piece.size(), stdout);
        std::fflush(stdout);
    };
    int code = 0;
    try {
        code = tools::RunProcess(command, options);
    } catch (const std::runtime_error& e) {
        throw ReleaseError(e.what());
    }
    if (code != 0) {
        throw ReleaseError("failed (" + std::to_string(code) + "): " + tools::ShownCommand(command));
    }
}

std::string JoinedNames(const Names& names)
{
    std::string out;
    for (const std::string& name : names) {
        out += (out.empty() ? "" : ", ") + name;
    }
    return out;
}

void BuildWindows(const Layout& layout, const std::function<void(const std::string&)>& say)
{
    tools::Environment env;
    try {
        env = tools::WithMsvcEnvironment(tools::CurrentEnvironment());
    } catch (const std::runtime_error& e) {
        throw ReleaseError(e.what());
    }
    Run(layout, {"cmake", "--preset", "windows-clang-release"}, env, say);
    // Every program the packages hold must have its target: a missing one stops the release before any build.
    tools::RunOptions options;
    options.folder = layout.repo;
    options.environment = &env;
    const tools::ProcessOutput help =
        tools::CaptureProcess({"cmake", "--build", "--preset", "windows-clang-release", "--target", "help"}, options);
    Names missing;
    for (const std::string& target : ToolProgramNames()) {
        if (help.output.find("\n" + target + ": ") == std::string::npos) { // Ninja's "NAME: phony" lines
            missing.push_back(target);
        }
    }
    if (help.code != 0 || !missing.empty()) {
        throw ReleaseError("no CMake target " + JoinedNames(missing) +
                           ": the tools packages (and the server packages, verity-worldtool) need them");
    }
    std::vector<std::string> build = {"cmake",    "--build",       "--preset",     "windows-clang-release",
                                      "--target", "verity-server", "verity-dbtool"};
    build.insert(build.end(), ToolProgramNames().begin(), ToolProgramNames().end());
    Run(layout, build, env, say);
}

void BuildWeb(const Layout& layout, const std::function<void(const std::string&)>& say)
{
    const tools::Environment env = tools::CurrentEnvironment();
    for (const char* client : {"0.0.28", "0.3.29k"}) {
        Run(layout, {VERITY_CLIENTDEV_PROGRAM, "build", "web", "--config", "Release", "--operator", "--client", client},
            env, say);
    }
}

void BuildFontgen(const Layout& layout, const std::function<void(const std::string&)>& say)
{
    const tools::Environment env = tools::CurrentEnvironment();
    Run(layout, {VERITY_CLIENTDEV_PROGRAM, "build", "native", "--config", "Release", "--target", "verity_fontgen"}, env,
        say);
}

void BuildLinux(const Layout& layout, const std::function<void(const std::string&)>& say)
{
    const tools::Environment env = tools::CurrentEnvironment();
    if (!tools::FindProgram("docker", env)) {
        throw ReleaseError("docker not found: install Docker for the Linux package, or pass --no-linux");
    }
    fs::remove_all(layout.linuxBuild);
    Run(layout,
        {"docker", "build", "-f", "server/docker/Dockerfile", "--build-arg", "JOBS=2", "--target", "release-bin",
         "--output", "type=local,dest=" + PathText(layout.linuxBuild), "."},
        env, say);
}

// The desktop clients for Windows (verity-clientdev build native --desktop, both game versions).
void BuildDesktop(const Layout& layout, const std::function<void(const std::string&)>& say)
{
    const tools::Environment env = tools::CurrentEnvironment();
    Run(layout, {VERITY_CLIENTDEV_PROGRAM, "build", "native", "--config", "Release", "--desktop", "--client", "both"},
        env, say);
}

// The desktop clients for Linux, built in Docker (client/docker) into out/release-linux-client-bin.
void BuildLinuxClient(const Layout& layout, const std::function<void(const std::string&)>& say)
{
    const tools::Environment env = tools::CurrentEnvironment();
    if (!tools::FindProgram("docker", env)) {
        throw ReleaseError("docker not found: install Docker for the Linux packages, or pass --no-linux");
    }
    fs::remove_all(layout.linuxClient);
    fs::create_directories(layout.linuxClient);
    Run(layout, {"docker", "build", "--target", "build", "-t", "verity-client-linux", "client/docker"}, env, say);
    Run(layout,
        {"docker", "run", "--rm", "--cpus=2", "-v", PathText(layout.repo) + ":/src:ro", "-v",
         PathText(layout.linuxClient) + ":/out", "verity-client-linux", "sh", "/src/client/docker/linux-client.sh",
         "clang", "desktop"},
        env, say);
}

// Each client program carries "EO Verity client VERSION" (platform/src/legacy/Entry.cpp, --version).
void CheckClientVersion(const std::map<std::string, fs::path>& programs, const std::string& version)
{
    std::string stamp = "EO Verity client ";
    stamp.append(version).push_back('\0');
    for (const auto& [name, path] : programs) {
        if (Read(path).find(stamp) == std::string::npos) {
            std::string problem = name;
            problem.append(" does not carry the version ").append(version).append(": rebuild it");
            throw ReleaseError(problem);
        }
    }
}

void CheckWindowsVersion(const Layout& layout, const std::string& version)
{
    for (const std::string exe : {"verity-server.exe", "verity-dbtool.exe"}) {
        const std::string program = exe.substr(0, exe.size() - 4);
        tools::ProcessOutput result;
        try {
            result = tools::CaptureProcess({PathText(layout.windowsBuild / exe), "--version"});
        } catch (const std::runtime_error& e) {
            throw ReleaseError(e.what());
        }
        const std::string printed = tools::StripBlanks(result.output);
        std::string expected = program;
        expected.append(" ").append(version);
        if (printed != expected) {
            std::string problem = exe;
            problem.append(" --version printed '").append(printed).append("', not ").append(expected);
            problem += ": rebuild it";
            throw ReleaseError(problem);
        }
    }
}

void BuildMacos(const Layout& layout, const std::function<void(const std::string&)>& say)
{
    const tools::Environment env = tools::CurrentEnvironment();
    Run(layout, {"cmake", "--preset", "macos-clang-release"}, env, say);
    std::vector<std::string> build = {"cmake",    "--build",       "--preset",      "macos-clang-release",
                                      "--target", "verity-server", "verity-dbtool", "verity-clientdev"};
    build.insert(build.end(), ToolProgramNames().begin(), ToolProgramNames().end());
    Run(layout, build, env, say);
}

// The desktop clients for macOS, 64-bit arm64 (docs/client/SEMANTICS.md #21), into build/client-macos-desktop: the
// desktop build the other systems make (Release, the operator guard, no test hooks), for the oldest macOS the server
// packages run on, with the macos-clang-release build's verity-clientdev generating each tree's form code. The
// release workflow (.github/workflows/release-macos.yml) runs the same commands before it signs the programs.
void BuildMacosClient(const Layout& layout, const std::function<void(const std::string&)>& say)
{
    const tools::Environment env = tools::CurrentEnvironment();
    const fs::path tool = BuiltProgramsUnder(layout.macosRoot, {"verity-clientdev"}).at("verity-clientdev");
    Run(layout,
        {"cmake", "-S", PathText(layout.repo / "client"), "-B", PathText(layout.macosClient), "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=13.3",
         "-DVERITY_OPERATOR_BUILD=ON", "-DVERITY_DESKTOP_CLIENT=ON", "-DVERITY_TEST_HOOKS=OFF",
         "-DVERITY_CLIENT_TESTS=OFF", "-DVERITY_CLIENT_PROBE=OFF", "-DVERITY_CLIENT_GAME=ON",
         "-DVERITY_CLIENT_GAME_0329K=ON", "-DVERITY_CLIENT_TOOL=" + PathText(tool)},
        env, say);
    std::vector<std::string> build = {"cmake", "--build", PathText(layout.macosClient), "--target"};
    build.insert(build.end(), ClientProgramNames().begin(), ClientProgramNames().end());
    Run(layout, build, env, say);
    for (const std::string& program : ClientProgramNames()) {
        Run(layout, {"strip", PathText(layout.macosClient / program)}, env, say);
    }
}

void CheckMacosVersion(const Layout& layout, const std::string& version)
{
    for (const std::string program : {"verity-server", "verity-dbtool"}) {
        tools::ProcessOutput result;
        try {
            result = tools::CaptureProcess({PathText(layout.macosBuild / program), "--version"});
        } catch (const std::runtime_error& e) {
            throw ReleaseError(e.what());
        }
        const std::string printed = tools::StripBlanks(result.output);
        std::string expected = program;
        expected.append(" ").append(version);
        if (printed != expected) {
            std::string problem = program;
            problem.append(" --version printed '").append(printed).append("', not ").append(expected);
            problem += ": rebuild it";
            throw ReleaseError(problem);
        }
    }
}

// The macOS packages alone (--macos): built on macOS, into out/release-macos unless --out says otherwise.
int ReleaseMacos(const Options& options, const Layout& layout, const std::string& version,
                 const std::function<void(const std::string&)>& say)
{
    if (!options.noBuild) {
        BuildMacos(layout, say);
        BuildMacosClient(layout, say);
    }
    CheckMacosVersion(layout, version);
    const auto programs = BuiltProgramsUnder(layout.macosRoot, ToolPrograms(false));
    // the clients, found and checked (or every missing one named) before anything is packed
    const auto clients = ClientBuilt(layout, ClientOs::Macos);
    CheckClientVersion(clients, version);
    Files clientBytes;
    for (const auto& [name, path] : clients) {
        clientBytes[name] = Read(path);
    }
    if (const auto problems = CheckMacosClient(clientBytes); !problems.empty()) {
        throw ReleaseError(JoinedNames(problems));
    }
    const Files drawn = !options.facesFrom.empty()   ? FacesIn(options.facesFrom)
                        : !options.fontsFrom.empty() ? FacesFrom(options.fontsFrom)
                                                     : Files{};
    const std::int64_t when = SourceDate(layout, tools::CurrentEnvironment());
    const fs::path out = options.out.empty() ? layout.repo / "out" / "release-macos" : options.out;
    fs::create_directories(out);
    for (const std::string& stale : Glob(out, std::string(kProject) + "-*")) {
        fs::remove(out / stale);
    }
    std::vector<fs::path> targets;
    targets.push_back(Pack(out, version, "macos",
                           ServerFiles(layout, version,
                                       {{"verity-server", layout.macosBuild / "verity-server"},
                                        {"verity-dbtool", layout.macosBuild / "verity-dbtool"},
                                        {kWorldTool, programs.at(kWorldTool)}}),
                           when, {}, say));
    if (drawn.empty()) {
        Say(say, "tools-macos: not packed: its faces are drawn on Windows (verity_fontgen); give them with "
                 "--faces-from (verity-release fonts' folder) or --fonts-from (a tools package)");
    } else {
        Say(say, "tools-macos: faces from " +
                     PathText(options.facesFrom.empty() ? options.fontsFrom.filename() : options.facesFrom));
        targets.push_back(Pack(out, version, "tools-macos",
                               ToolsPackageFiles(layout, version, programs, drawn, MusicLicence(layout)), when, drawn,
                               say));
    }
    targets.push_back(
        Pack(out, version, "client-macos", ClientFiles(layout, version, ClientOs::Macos, clients), when, {}, say));
    WriteSums(out, targets);
    Say(say, "release: " + version + " (macOS) in " + PathText(out));
    return 0;
}

void CheckLinuxVersion(const Layout& layout, const std::string& version)
{
    for (const std::string name : {"verity-server", "verity-dbtool"}) {
        if (Read(layout.linuxBuild / name).find(version + std::string(1, '\0')) == std::string::npos) {
            std::string problem = name;
            problem.append(" (Linux) does not carry the version ").append(version).append(": rebuild it");
            throw ReleaseError(problem);
        }
    }
}

// The faces drawn afresh into out/release-fonts (Fonts.h), as the tools package's fonts/.
Files DrawFonts(const Layout& layout, const std::function<void(const std::string&)>& say)
{
    fonts::Make(layout.freeFonts, layout.fontgen, layout.repo, [](std::string_view piece) {
        std::fwrite(piece.data(), 1, piece.size(), stdout);
        std::fflush(stdout);
    });
    const Files files = FacesIn(layout.freeFonts);
    Say(say, "fonts: " + std::to_string(FaceCount(files)) + " faces in " + PathText(layout.freeFonts));
    return files;
}

} // namespace

std::vector<std::string> Package::RequiredFor(const std::optional<std::string>& version) const
{
    std::vector<std::string> files = required;
    for (const Since& since : requiredSince) {
        if (!version || AtLeast(*version, since.version)) {
            files.insert(files.end(), since.files.begin(), since.files.end());
        }
    }
    return files;
}

const std::vector<Package>& Packages()
{
    static const std::vector<Package> packages = MakePackages();
    return packages;
}

const Package& PackageOf(const std::string& key)
{
    for (const Package& package : Packages()) {
        if (package.key == key) {
            return package;
        }
    }
    throw std::out_of_range("no package " + key);
}

const std::vector<std::string>& ServerPresets()
{
    static const Names serverPresets = PresetPaths(false, ServerPresetNames());
    return serverPresets;
}
const std::vector<std::string>& ServerPresets1_2()
{
    static const Names serverPresets1_2 = PresetPaths(true, ServerPresetNames());
    return serverPresets1_2;
}
const std::vector<std::string>& WebPresets()
{
    static const Names webPresets = PresetPaths(false, PresetSite());
    return webPresets;
}
const std::vector<std::string>& WebPresets1_2()
{
    static const Names webPresets1_2 = PresetPaths(true, PresetSite());
    return webPresets1_2;
}
const std::vector<std::string>& WebSite()
{
    static const Names webSite = {"site/index.html",         "site/verity_client.js", "site/verity_client.wasm",
                                  "site/verity-loader.js",   "site/verity-build.js",  "site/verity-site.json",
                                  "site/verity-version.json"};
    return webSite;
}
const std::vector<std::string>& WebSite0329k()
{
    // 1.1.0: the 0.3.29K client's page beside the 0.0.28 one, a whole page of its own: one page serves one client, and
    // each page's verity-version.json is its own build's.
    static const Names webSite0329k =
        Under(kSite0329k, {"index.html", "verity_client-0.3.29k.js", "verity_client-0.3.29k.wasm", "verity-loader.js",
                           "verity-build.js", "verity-site.json", "verity-version.json"});
    return webSite0329k;
}
const std::vector<std::string>& PageIcons()
{
    // 1.3.0: each page's icons and web app manifest (branding/README.md), as client/web holds them.
    static const Names pageIcons = {"verity.webmanifest",
                                    "icons/favicon.svg",
                                    "icons/favicon-16.png",
                                    "icons/favicon-32.png",
                                    "icons/apple-touch-icon-180.png",
                                    "icons/icon-192.png",
                                    "icons/icon-512.png",
                                    "icons/icon-maskable-512.png"};
    return pageIcons;
}
const std::vector<std::string>& ToolsFiles()
{
    // The asset step's data and the faces' licences and sources, in both tools packages.
    static const Names toolsFiles =
        Joined({Names{"startup-assets.json", "startup-assets-0.3.29k.json", "LICENSE-GeneralUser-GS.txt",
                      "fonts/README.txt", "fonts/LICENSE-Wine-fonts.txt", "fonts/LICENSE-Liberation.txt", kGuide},
                FontSource()});
    return toolsFiles;
}
std::vector<std::string> ToolProgramFiles(bool windows)
{
    return ToolPrograms(windows);
}
std::vector<std::string> ClientProgramFiles(bool windows)
{
    return ClientPrograms(windows);
}
const std::vector<std::string>& PresetVersions()
{
    static const Names presetVersions = {"0.0.28", "0.3.29k", "0.3.29k-extended"};
    return presetVersions;
}
const std::vector<std::pair<std::string, std::string>>& DockerLayout()
{
    // 1.3.0: the Compose stack that runs a release's Linux programs (docs/server/DOCKER.md), copied unchanged from
    // server/docker/ into the Linux tarball. The one list to change. compose.release.yml builds with the package folder
    // as its context, so the folder's .dockerignore keeps docker/secrets/ out of the build.
    static const std::vector<std::pair<std::string, std::string>> dockerLayout = {
        {".dockerignore", "release-root.dockerignore"},
        {"docker/compose.yml", "compose.yml"},
        {"docker/compose.release.yml", "compose.release.yml"},
        {"docker/Dockerfile.release", "Dockerfile.release"},
        {"docker/Dockerfile.release.dockerignore", "Dockerfile.release.dockerignore"},
    };
    return dockerLayout;
}

Layout::Layout(fs::path root)
    : repo(std::move(root)), windowsRoot(repo / "build" / "windows-clang-release"),
      windowsBuild(windowsRoot / "server"), webBuild(repo / "build" / "client-web-release-operator"),
      webBuild0329k(repo / "build" / "client-web-release-operator-0.3.29k"),
      linuxBuild(repo / "out" / "release-linux-bin"),
      fontgen(repo / "build" / "client-native-release" / "verity_fontgen.exe"),
      freeFonts(repo / "out" / "release-fonts"), cache(repo / "out" / "release-cache"),
      dockerSource(repo / "server" / "docker"), lxcSource(repo / "server" / "lxc"),
      lxcWork(repo / "out" / "release-lxc"), presets(repo / "presets"),
      desktopBuild(repo / "build" / "client-native-release-desktop-both"),
      linuxClient(repo / "out" / "release-linux-client-bin"), macosRoot(repo / "build" / "macos-clang-release"),
      macosBuild(macosRoot / "server"), macosClient(repo / "build" / "client-macos-desktop")
{
}

std::string LxcPath(const std::string& packaged)
{
    if (IsExecutable(packaged)) {
        return kLxcBin + packaged;
    }
    if (packaged == "config/verity.example.ini") {
        return std::string(kLxcShare) + "/verity.example.ini";
    }
    return std::string(kLxcShare) + "/" + packaged;
}

const std::vector<std::string>& LxcFiles()
{
    static const Names files = [] {
        Names out;
        for (const std::string& path :
             Joined({CommonRequired(), ServerExtras(), Names{kGuide}, ServerPresets(), ServerPresets1_2(),
                     Names{"verity-server", "verity-dbtool", kWorldTool}})) {
            out.push_back(LxcPath(path));
        }
        out.emplace_back(kLxcUnit);
        return out;
    }();
    return files;
}

std::vector<int> VersionKey(const std::string& version)
{
    std::vector<int> key;
    std::size_t at = 0;
    while (true) {
        const std::size_t dot = std::min(version.find('.', at), version.size());
        const std::string part = version.substr(at, dot - at);
        if (part.empty() || part.size() > 9 || part.find_first_not_of("0123456789") != std::string::npos) {
            throw ReleaseError("'" + version + "' is not a version of numbers");
        }
        key.push_back(std::stoi(part));
        if (dot == version.size()) {
            return key;
        }
        at = dot + 1;
    }
}

bool NameMatches(const std::string& name, const std::string& pattern)
{
    // Backtracking over the last '*': each other item matches one character.
    std::size_t n = 0;
    std::size_t p = 0;
    std::size_t starAt = std::string::npos;
    std::size_t resumeAt = 0;
    auto oneMatches = [&](std::size_t& at, char ch) {
        // at: the item's start in the pattern; moved past it. A '[' with no closing ']' is a plain '['.
        const auto c = static_cast<unsigned char>(ch);
        auto patternAt = [&](std::size_t i) { return static_cast<unsigned char>(pattern[i]); };
        if (pattern[at] == '?') {
            ++at;
            return true;
        }
        if (pattern[at] == '[') {
            std::size_t end = at + 1;
            if (end < pattern.size() && pattern[end] == '!') {
                ++end;
            }
            if (end < pattern.size() && pattern[end] == ']') {
                ++end;
            }
            end = pattern.find(']', end);
            if (end != std::string::npos) {
                std::size_t i = at + 1;
                const bool negated = pattern[i] == '!';
                if (negated) {
                    ++i;
                }
                bool found = false;
                while (i < end) {
                    if (i + 2 < end && pattern[i + 1] == '-') {
                        found = found || (patternAt(i) <= c && c <= patternAt(i + 2));
                        i += 3;
                    } else {
                        found = found || patternAt(i) == c;
                        ++i;
                    }
                }
                at = end + 1;
                return found != negated;
            }
        }
        return patternAt(at++) == c;
    };
    while (n < name.size()) {
        if (p < pattern.size() && pattern[p] == '*') {
            starAt = ++p;
            resumeAt = n;
            continue;
        }
        std::size_t next = p;
        if (p < pattern.size() && oneMatches(next, name[n])) {
            p = next;
            ++n;
            continue;
        }
        if (starAt == std::string::npos) {
            return false;
        }
        p = starAt;
        n = ++resumeAt;
    }
    while (p < pattern.size() && pattern[p] == '*') {
        ++p;
    }
    return p == pattern.size();
}

std::string Version(const Layout& layout)
{
    const std::string text = tools::StripBlanks(ReadFile(layout.repo / "VERSION"));
    const Names parts = [&] {
        Names out;
        std::istringstream in(text);
        for (std::string part; std::getline(in, part, '.');) {
            out.push_back(part);
        }
        if (!text.empty() && text.back() == '.') {
            out.emplace_back();
        }
        return out;
    }();
    const bool numbers = std::all_of(parts.begin(), parts.end(), [](const std::string& part) {
        return !part.empty() && part.find_first_not_of("0123456789") == std::string::npos;
    });
    if (parts.size() != 3 || !numbers) {
        throw ReleaseError("VERSION is '" + text + "', not MAJOR.MINOR.PATCH");
    }
    return text;
}

std::string PackageStem(const std::string& version, const Package& package)
{
    return std::string(kProject) + "-" + version + "-" + package.name;
}

std::string PackageFile(const std::string& version, const Package& package)
{
    return PackageStem(version, package) + "." + package.archive;
}

std::optional<std::string> DeniedReason(const std::string& path, const std::string* data)
{
    const Names parts = PartsOf(path);
    const std::string base = parts.empty() ? std::string() : parts.back();
    const std::string name = tools::Lower(base);
    const std::size_t dot = base.rfind('.');
    const std::string suffix = dot != std::string::npos && dot > 0 && dot + 1 < base.size() ? base.substr(dot) : "";
    if (DeniedSuffixes().contains(tools::Lower(suffix))) {
        return "its type (" + suffix + ") is game data, a font, a sound bank, a database, a key or a debug file";
    }
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        const std::string folder = tools::Lower(parts[i]);
        if (DeniedFolders().contains(folder) || folder.rfind("tdx", 0) == 0) {
            return "it is under " + parts[i] + "/, a game data or library folder";
        }
    }
    for (const std::string& pattern : DeniedNames()) {
        if (NameMatches(name, pattern)) {
            return "its name matches " + pattern;
        }
    }
    if (data != nullptr) {
        for (const std::string& text : DeniedText()) {
            if (data->find(text) != std::string::npos) {
                return "it contains " + text;
            }
        }
    }
    return std::nullopt;
}

std::vector<std::string> CheckFiles(const Package& package, const Files& files,
                                    const std::optional<std::string>& version)
{
    std::vector<std::string> problems;
    for (const auto& [path, data] : files) {
        if (const auto reason = DeniedReason(path, &data)) {
            problems.push_back(path + ": denied: " + *reason);
        } else if (std::none_of(package.allowed.begin(), package.allowed.end(),
                                [&](const std::string& pattern) { return NameMatches(path, pattern); })) {
            problems.push_back(path + ": not on the " + package.name + " allow-list");
        }
    }
    for (const std::string& path : package.RequiredFor(version)) {
        if (!files.contains(path)) {
            problems.push_back(path + ": required and missing");
        }
    }
    return problems;
}

std::string ManifestText(const Files& files)
{
    std::string text;
    for (const auto& [path, data] : files) {
        if (path != kManifest) {
            text += (text.empty() ? "" : "\n") + Sha256Hex(data) + "  " + path;
        }
    }
    return text + "\n";
}

std::vector<std::string> CheckManifest(const Files& files)
{
    const auto manifest = files.find(kManifest);
    if (manifest == files.end()) {
        return {std::string(kManifest) + ": missing"};
    }
    std::map<std::string, std::string> listed;
    for (const std::string& line : tools::SplitLines(manifest->second)) {
        const std::size_t gap = line.find("  ");
        if (gap == std::string::npos) {
            listed[""] = line;
        } else {
            listed[line.substr(gap + 2)] = line.substr(0, gap);
        }
    }
    std::vector<std::string> problems;
    for (const auto& entry : files) {
        if (entry.first != kManifest && !listed.contains(entry.first)) {
            problems.push_back(entry.first + ": in the package, not in " + kManifest);
        }
    }
    for (const auto& entry : listed) {
        if (!files.contains(entry.first)) {
            problems.push_back(entry.first + ": in " + kManifest + ", not in the package");
        }
    }
    for (const auto& [path, digest] : listed) {
        const auto file = files.find(path);
        if (file != files.end() && Sha256Hex(file->second) != digest) {
            problems.push_back(path + ": its SHA-256 differs from " + kManifest);
        }
    }
    return problems;
}

std::vector<std::string> CheckFonts(const Files& files, const Files& drawn)
{
    std::vector<std::string> problems;
    for (const auto& [path, data] : files) {
        if (path.ends_with(".eofont")) {
            const auto face = drawn.find(path);
            if (face == drawn.end() || face->second != data) {
                problems.push_back(path + ": a font this run did not draw from the free fonts");
            }
        }
    }
    return problems;
}

std::int64_t SourceDate(const Layout& layout, const tools::Environment& env)
{
    constexpr std::int64_t kFirstZipTime = 315532800; // 1980-01-01, the earliest time a zip holds
    const auto epoch = env.find("SOURCE_DATE_EPOCH");
    if (epoch != env.end() && !epoch->second.empty()) {
        const std::string digits = tools::StripBlanks(epoch->second);
        const std::size_t first = !digits.empty() && (digits[0] == '-' || digits[0] == '+') ? 1 : 0;
        if (digits.size() == first || digits.size() > 18 ||
            digits.find_first_not_of("0123456789", first) != std::string::npos) {
            throw ReleaseError("SOURCE_DATE_EPOCH is '" + epoch->second + "', not a whole number of seconds");
        }
        return std::stoll(digits);
    }
    try {
        tools::RunOptions options;
        options.folder = layout.repo;
        const tools::ProcessOutput git = tools::CaptureProcess({"git", "log", "-1", "--format=%ct"}, options);
        const Names lines = tools::SplitLines(git.output);
        const std::string last = lines.empty() ? std::string() : tools::StripBlanks(lines.back());
        if (git.code == 0 && !last.empty() && last.size() <= 18 &&
            last.find_first_not_of("0123456789") == std::string::npos) {
            return std::stoll(last);
        }
    } catch (const std::runtime_error&) {
        return kFirstZipTime; // no git: the earliest time
    }
    return kFirstZipTime;
}

bool IsExecutable(const std::string& path)
{
    return path == "verity-server" || path == "verity-dbtool" ||
           std::find(ToolProgramNames().begin(), ToolProgramNames().end(), path) != ToolProgramNames().end() ||
           std::find(ClientProgramNames().begin(), ClientProgramNames().end(), path) != ClientProgramNames().end();
}

namespace {

// A little-endian field of a PE image; one that would run past the end is not a PE image.
std::uint32_t PeField(std::string_view image, std::size_t at, std::size_t size)
{
    if (at > image.size() || size > image.size() - at) {
        throw ReleaseError("not a Windows program: cut short");
    }
    std::uint32_t value = 0;
    for (std::size_t i = size; i > 0; --i) {
        value = (value << 8U) | static_cast<unsigned char>(image[at + i - 1]);
    }
    return value;
}

struct PeSection {
    std::uint32_t address = 0; // its RVA
    std::uint32_t size = 0;    // the larger of its virtual and raw sizes
    std::uint32_t offset = 0;  // where its bytes start in the file
};

// The file offset of an RVA, through the section that holds it.
std::size_t PeOffset(const std::vector<PeSection>& sections, std::uint32_t rva)
{
    for (const PeSection& section : sections) {
        if (rva >= section.address && rva - section.address < section.size) {
            return std::size_t{section.offset} + (rva - section.address);
        }
    }
    throw ReleaseError("not a Windows program: an import table outside its sections");
}

std::string PeName(std::string_view image, std::size_t at)
{
    const std::size_t end = image.find('\0', at);
    if (end == std::string_view::npos) {
        throw ReleaseError("not a Windows program: an imported DLL's name runs past the end");
    }
    return std::string(image.substr(at, end - at));
}

bool StartsWithNoCase(std::string_view text, std::string_view prefix)
{
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return text.size() >= prefix.size() &&
           std::equal(prefix.begin(), prefix.end(), text.begin(), [&](char a, char b) { return lower(a) == lower(b); });
}

} // namespace

std::vector<std::string> ImportedDlls(std::string_view image)
{
    constexpr std::uint32_t kPeSignature = 0x00004550U; // "PE\0\0"
    constexpr std::uint32_t kPe32 = 0x10BU;
    constexpr std::uint32_t kPe32Plus = 0x20BU;
    constexpr std::size_t kImportDirectory = 1;
    constexpr std::size_t kDelayImportDirectory = 13;
    if (PeField(image, 0, 2) != 0x5A4DU) { // "MZ"
        throw ReleaseError("not a Windows program: no MZ header");
    }
    const std::size_t pe = PeField(image, 0x3C, 4);
    if (PeField(image, pe, 4) != kPeSignature) {
        throw ReleaseError("not a Windows program: no PE header");
    }
    const std::size_t sectionCount = PeField(image, pe + 6, 2);
    const std::size_t optional = pe + 24;
    const std::size_t optionalSize = PeField(image, pe + 20, 2);
    const std::uint32_t magic = PeField(image, optional, 2);
    if (magic != kPe32 && magic != kPe32Plus) {
        throw ReleaseError("not a Windows program: an unknown optional header");
    }
    const std::size_t directories = optional + (magic == kPe32 ? 96U : 112U);
    const std::size_t directoryCount = PeField(image, directories - 4, 4);
    std::vector<PeSection> sections;
    for (std::size_t i = 0; i < sectionCount; ++i) {
        const std::size_t header = optional + optionalSize + (i * 40);
        sections.push_back({PeField(image, header + 12, 4),
                            std::max(PeField(image, header + 8, 4), PeField(image, header + 16, 4)),
                            PeField(image, header + 20, 4)});
    }
    std::vector<std::string> dlls;
    // the import table's descriptors are 20 bytes with the name's RVA at 12; the delay-load table's are 32 bytes with
    // it at 4; each table ends with a descriptor whose name is 0
    const auto readTable = [&](std::size_t directory, std::size_t entrySize, std::size_t nameAt) {
        if (directory >= directoryCount) {
            return;
        }
        const std::uint32_t rva = PeField(image, directories + (directory * 8), 4);
        if (rva == 0) {
            return;
        }
        for (std::size_t at = PeOffset(sections, rva);; at += entrySize) {
            const std::uint32_t name = PeField(image, at + nameAt, 4);
            if (name == 0) {
                break;
            }
            dlls.push_back(PeName(image, PeOffset(sections, name)));
        }
    };
    readTable(kImportDirectory, 20, 12);
    readTable(kDelayImportDirectory, 32, 4);
    return dlls;
}

bool IsRuntimeDll(std::string_view dll)
{
    return StartsWithNoCase(dll, "msvcp") || StartsWithNoCase(dll, "vcruntime") ||
           StartsWithNoCase(dll, "api-ms-win-crt-");
}

std::vector<std::string> CheckClientImports(const Files& files)
{
    std::vector<std::string> problems;
    for (const std::string& program : ClientPrograms(true)) {
        const auto found = files.find(program);
        if (found == files.end()) {
            continue;
        }
        std::string runtime;
        try {
            for (const std::string& dll : ImportedDlls(found->second)) {
                if (IsRuntimeDll(dll)) {
                    runtime.append(runtime.empty() ? "" : ", ").append(dll);
                }
            }
        } catch (const ReleaseError& error) {
            std::string problem = program;
            problem.append(": ").append(error.what());
            problems.push_back(problem);
            continue;
        }
        if (!runtime.empty()) {
            std::string problem = program;
            problem.append(": imports ")
                .append(runtime)
                .append(", the Visual C++ runtime a player would have to install: build it with the static CRT");
            problems.push_back(problem);
        }
    }
    return problems;
}

namespace {

// A little-endian field of a Mach-O image; one that would run past the end is not a macOS program.
std::uint32_t MachOField(std::string_view image, std::size_t at)
{
    if (at > image.size() || image.size() - at < 4) {
        throw ReleaseError("not a macOS program: cut short");
    }
    std::uint32_t value = 0;
    for (std::size_t i = 4; i > 0; --i) {
        value = (value << 8U) | static_cast<unsigned char>(image[at + i - 1]);
    }
    return value;
}

} // namespace

MachO ReadMachO(std::string_view image)
{
    constexpr std::uint32_t kMagic64 = 0xFEEDFACFU;         // MH_MAGIC_64, little-endian (arm64 and x86_64)
    constexpr std::uint32_t kFatMagic = 0xBEBAFECAU;        // FAT_MAGIC (big-endian) as read little-endian
    constexpr std::uint32_t kFatMagic64 = 0xBFBAFECAU;      // FAT_MAGIC_64
    constexpr std::size_t kHeader = 32;                     // mach_header_64
    constexpr std::uint32_t kLoadDylib = 0xCU;              // LC_LOAD_DYLIB
    constexpr std::uint32_t kLoadWeakDylib = 0x80000018U;   // LC_LOAD_WEAK_DYLIB
    constexpr std::uint32_t kReexportDylib = 0x8000001FU;   // LC_REEXPORT_DYLIB
    constexpr std::uint32_t kLazyLoadDylib = 0x20U;         // LC_LAZY_LOAD_DYLIB
    constexpr std::uint32_t kLoadUpwardDylib = 0x80000023U; // LC_LOAD_UPWARD_DYLIB
    const std::uint32_t magic = MachOField(image, 0);
    if (magic == kFatMagic || magic == kFatMagic64) {
        throw ReleaseError("not a thin macOS program: a universal binary");
    }
    if (magic != kMagic64) {
        throw ReleaseError("not a 64-bit macOS program: no Mach-O header");
    }
    MachO macho;
    macho.cpuType = MachOField(image, 4);
    macho.fileType = MachOField(image, 12);
    const std::uint32_t count = MachOField(image, 16);
    std::size_t at = kHeader;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t command = MachOField(image, at);
        const std::uint32_t size = MachOField(image, at + 4);
        if (size < 8 || size > image.size() - at) {
            throw ReleaseError("not a macOS program: a load command runs past the end");
        }
        if (command == kLoadDylib || command == kLoadWeakDylib || command == kReexportDylib ||
            command == kLazyLoadDylib || command == kLoadUpwardDylib) {
            // dylib_command: cmd, cmdsize, then the dylib's name as an offset from the command's start
            const std::uint32_t name = MachOField(image, at + 8);
            const std::string_view text = image.substr(at, size);
            const std::size_t end = name < size ? text.find('\0', name) : std::string_view::npos;
            if (end == std::string_view::npos) {
                throw ReleaseError("not a macOS program: a linked library's name runs past its load command");
            }
            macho.dylibs.emplace_back(text.substr(name, end - name));
        }
        at += size;
    }
    return macho;
}

bool IsSystemLibrary(std::string_view dylib)
{
    return dylib.starts_with("/usr/lib/") || dylib.starts_with("/System/Library/");
}

std::vector<std::string> CheckMacosClient(const Files& files)
{
    constexpr std::uint32_t kCpuArm64 = 0x0100000CU; // CPU_TYPE_ARM64
    constexpr std::uint32_t kExecute = 2;            // MH_EXECUTE
    std::vector<std::string> problems;
    for (const std::string& program : ClientPrograms(false)) {
        const auto found = files.find(program);
        if (found == files.end()) {
            continue;
        }
        std::string problem = program + ": ";
        try {
            const MachO macho = ReadMachO(found->second);
            std::string foreign;
            for (const std::string& dylib : macho.dylibs) {
                if (!IsSystemLibrary(dylib)) {
                    foreign.append(foreign.empty() ? "" : ", ").append(dylib);
                }
            }
            if (macho.cpuType != kCpuArm64) {
                problems.push_back(problem + "not an arm64 program");
            } else if (macho.fileType != kExecute) {
                problems.push_back(problem + "not an executable");
            } else if (!foreign.empty()) {
                problems.push_back(problem + "links " + foreign +
                                   ", which a player's Mac does not have: link it statically");
            }
        } catch (const ReleaseError& error) {
            problems.push_back(problem + error.what());
        }
    }
    return problems;
}

void WriteArchive(const fs::path& target, const std::string& stem, const std::string& kind, const Files& files,
                  std::int64_t when)
{
    WriteFile(target, kind == "zip" ? WriteZip(stem, files, when) : Gzip(WriteTar(stem, files, when, IsExecutable)));
}

void CheckEntry(const std::string& name, const std::string& stem)
{
    const Names parts = PartsOf(name);
    if (parts.empty() || parts[0] == "/" || std::find(parts.begin(), parts.end(), "..") != parts.end() ||
        parts[0] != stem) {
        throw ReleaseError(name + ": outside the package's folder " + stem + "/");
    }
}

Files ReadArchive(const fs::path& path, const std::string& stem)
{
    const std::string fileName = PathText(path.filename());
    std::vector<Entry> entries;
    try {
        const std::string bytes = ReadFile(path);
        entries = fileName.ends_with(".zip") ? ReadZip(bytes) : ReadTar(Gunzip(bytes));
    } catch (const std::runtime_error& e) {
        throw ReleaseError(fileName + ": " + e.what());
    }
    const bool zip = fileName.ends_with(".zip");
    for (const Entry& entry : entries) {
        CheckEntry(entry.name, stem);
        if (!zip && entry.kind != Entry::Kind::File && entry.kind != Entry::Kind::Folder) {
            throw ReleaseError(fileName + ": " + entry.name + " is not a plain file or folder");
        }
    }
    Files files;
    for (Entry& entry : entries) {
        if (entry.kind != Entry::Kind::File) {
            continue;
        }
        const Names parts = PartsOf(entry.name);
        std::string relative;
        for (std::size_t i = 1; i < parts.size(); ++i) {
            relative += (i > 1 ? "/" : "") + parts[i];
        }
        if (!relative.empty()) {
            files[relative] = std::move(entry.data);
        }
    }
    return files;
}

std::vector<std::string> Verify(const fs::path& path, const Package& package, const std::string& version)
{
    const std::string fileName = PathText(path.filename());
    const std::string expected = PackageFile(version, package);
    if (fileName != expected) {
        return {fileName + ": expected the name " + expected};
    }
    if (package.rootfs) {
        Rootfs rootfs;
        try {
            rootfs = ReadRootfs(Unxz(ReadFile(path)));
        } catch (const ArchiveError& e) {
            throw ReleaseError(fileName + ": " + e.what());
        }
        std::vector<std::string> problems = CheckFiles(package, rootfs.files, version);
        Append(problems, package.key == "lxc" ? CheckLxc(rootfs, version) : CheckIncusMetadata(rootfs.files, version));
        for (std::string& problem : problems) {
            problem.insert(0, fileName + ": ");
        }
        return problems;
    }
    const Files files = ReadArchive(path, PackageStem(version, package));
    std::vector<std::string> problems = CheckFiles(package, files, version);
    for (std::string& problem : CheckManifest(files)) {
        problems.push_back(std::move(problem));
    }
    if (package.key == "client-windows") {
        for (std::string& problem : CheckClientImports(files)) {
            problems.push_back(std::move(problem));
        }
    }
    if (package.key == "client-macos") {
        for (std::string& problem : CheckMacosClient(files)) {
            problems.push_back(std::move(problem));
        }
    }
    const auto stamped = files.find("VERSION");
    if (stamped == files.end() || tools::StripBlanks(stamped->second) != version) {
        problems.push_back("VERSION: not " + version);
    }
    for (std::string& problem : problems) {
        problem.insert(0, fileName + ": ");
    }
    return problems;
}

const Package& PackageFor(const fs::path& path, const std::string& version)
{
    const std::string fileName = PathText(path.filename());
    for (const Package& package : Packages()) {
        if (fileName == PackageFile(version, package)) {
            return package;
        }
    }
    throw ReleaseError(fileName + ": not a " + kProject + " " + version + " package name");
}

Files CommonFiles(const Layout& layout, const std::string& version, const fs::path& quickstart)
{
    Files files{{"QUICKSTART.md", Read(quickstart)},
                {"CHANGELOG.md", Read(layout.repo / "CHANGELOG.md")},
                {"VERSION", version + "\n"}};
    for (const std::string& pattern : RootNotices()) {
        for (const std::string& name : Glob(layout.repo, pattern)) {
            std::error_code error;
            if (fs::is_regular_file(layout.repo / name, error)) {
                files[name] = ReadFile(layout.repo / name);
            }
        }
    }
    return files;
}

bool ChangelogHas(const Layout& layout, const std::string& version)
{
    const Names lines = tools::SplitLines(ReadFile(layout.repo / "CHANGELOG.md"));
    return std::any_of(lines.begin(), lines.end(),
                       [&](const std::string& line) { return tools::StripBlanks(line) == "## " + version; });
}

Files PresetFiles(const Layout& layout, const std::vector<std::string>& names)
{
    Files files;
    for (const std::string& version : PresetVersions()) {
        for (const std::string& name : names) {
            const fs::path path = layout.presets / version / name;
            std::error_code error;
            if (fs::is_regular_file(path, error)) {
                std::string key = "presets/";
                key.append(version).append("/").append(name);
                files[key] = ReadFile(path);
            }
        }
    }
    return files;
}

Files ServerFiles(const Layout& layout, const std::string& version, const std::map<std::string, fs::path>& binaries,
                  bool docker)
{
    Files files = CommonFiles(layout, version, layout.repo / "tools" / "release" / "server" / "QUICKSTART.md");
    if (docker && AtLeast(version, "1.3.0")) {
        for (const auto& [packed, name] : DockerLayout()) {
            const fs::path path = layout.dockerSource / name;
            std::error_code error;
            if (!fs::is_regular_file(path, error)) {
                throw ReleaseError(PathText(path) +
                                   ": missing (the Linux tarball's Docker files come from server/docker/)");
            }
            files[packed] = ReadFile(path);
        }
    }
    Update(files, PresetFiles(layout, ServerPresetNames()));
    files[kGuide] = Read(layout.repo / "docs" / kGuide);
    files["config/verity.example.ini"] = Read(layout.repo / "server" / "config" / "verity.example.ini");
    for (const char* schema : {"schema.sqlite.sql", "schema.mysql.sql"}) {
        files[std::string("sql/") + schema] = Read(layout.repo / "server" / "sql" / schema);
    }
    for (const auto& [name, path] : binaries) {
        files[name] = Read(path);
    }
    return files;
}

Files SiteFiles(const std::string& version, const std::string& folder, const fs::path& build,
                const std::string& program, const std::string& client)
{
    Names names = {"index.html", program + ".js", program + ".wasm", "verity-site.json", "verity-version.json"};
    for (const std::string& script : Glob(build, "verity-*.js")) {
        names.push_back(script);
    }
    if (AtLeast(version, "1.3.0")) {
        names.insert(names.end(), PageIcons().begin(), PageIcons().end());
    }
    Files files;
    for (const std::string& name : names) {
        std::string key = folder;
        key.append("/").append(name);
        files[key] = Read(build / name);
    }
    const tools::JsonValue stamped = ReadJson(files[folder + "/verity-version.json"]);
    const tools::JsonValue* stampedVersion = stamped.find("version");
    if (stampedVersion == nullptr || stampedVersion->kind != tools::JsonValue::Kind::String ||
        stampedVersion->text != version) {
        throw ReleaseError(folder + "'s verity-version.json says " + ReprOf(stampedVersion) + ", not " + version +
                           ": rebuild it");
    }
    if (files[folder + "/verity-build.js"].find("verityTestHooks = false") == std::string::npos) {
        throw ReleaseError(folder + " is not the operator release (verity-build.js keeps test hooks)");
    }
    const tools::JsonValue site = ReadJson(files[folder + "/verity-site.json"]);
    const tools::JsonValue* siteClient = site.find("client");
    const tools::JsonValue* clientVersion = siteClient != nullptr ? siteClient->find("version") : nullptr;
    const bool loads = clientVersion == nullptr
                           ? client == "0.0.28"
                           : clientVersion->kind == tools::JsonValue::Kind::String && clientVersion->text == client;
    if (!loads) {
        throw ReleaseError(folder + "'s verity-site.json does not load the " + client + " client");
    }
    return files;
}

Files WebFiles(const Layout& layout, const std::string& version)
{
    const fs::path web = layout.repo / "tools" / "release" / "web";
    Files files = CommonFiles(layout, version, web / "QUICKSTART.md");
    files["examples/setup.ini"] = Read(web / "setup.ini");
    Update(files, PresetFiles(layout, Joined({PresetSite(), Names{kPresetReadme}})));
    Update(files, SiteFiles(version, "site", layout.webBuild, "verity_client", "0.0.28"));
    Update(files, SiteFiles(version, kSite0329k, layout.webBuild0329k, "verity_client-0.3.29k", "0.3.29k"));
    return files;
}

Files ToolsPackageFiles(const Layout& layout, const std::string& version,
                        const std::map<std::string, fs::path>& programs, const Files& fonts, const std::string& licence)
{
    Files files = CommonFiles(layout, version, layout.repo / "tools" / "release" / "tools" / "QUICKSTART.md");
    for (const char* name : {"startup-assets.json", "startup-assets-0.3.29k.json"}) {
        files[name] = Read(layout.repo / "client" / "tools" / name);
    }
    files[kGuide] = Read(layout.repo / "docs" / kGuide);
    files["LICENSE-GeneralUser-GS.txt"] = licence;
    for (const auto& [name, built] : programs) {
        files[name] = Read(built);
    }
    for (const auto& [path, data] : fonts) {
        files[path] = data;
    }
    return files;
}

Files ClientFiles(const Layout& layout, const std::string& version, ClientOs os,
                  const std::map<std::string, fs::path>& programs)
{
    const fs::path release = layout.repo / "tools" / "release";
    const char* folder = os == ClientOs::Windows ? "client-windows"
                         : os == ClientOs::Linux ? "client-linux"
                                                 : "client-macos";
    Files files = CommonFiles(layout, version, release / folder / "QUICKSTART.md");
    files["examples/setup.ini"] = Read(release / "client" / "setup.ini");
    Update(files, PresetFiles(layout, Names{"setup.ini", kPresetReadme}));
    if (os == ClientOs::Linux) {
        files["verity-client.desktop"] = Read(release / "client-linux" / "verity-client.desktop");
        files["verity-client.png"] =
            Read(layout.repo / "branding" / "icons" / "verity-client" / "verity-client-256.png");
    }
    for (const auto& [name, built] : programs) {
        files[name] = Read(built);
    }
    return files;
}

std::map<std::string, fs::path> ClientBuilt(const Layout& layout, ClientOs os)
{
    std::map<std::string, fs::path> found;
    Names missing;
    const fs::path folder = os == ClientOs::Windows ? layout.desktopBuild
                            : os == ClientOs::Linux ? layout.linuxClient / "bin"
                                                    : layout.macosClient;
    for (const std::string& name : ClientPrograms(os == ClientOs::Windows)) {
        std::error_code error;
        if (fs::is_regular_file(folder / name, error)) {
            found[name] = folder / name;
        } else {
            missing.push_back(name);
        }
    }
    if (!missing.empty()) {
        throw ReleaseError("not built: " + JoinedNames(missing) + " (in " + PathText(folder) +
                           "; run without --no-build)");
    }
    return found;
}

std::map<std::string, fs::path> BuiltPrograms(const Layout& layout, bool windows, const std::vector<std::string>& names)
{
    if (windows) {
        return BuiltProgramsUnder(layout.windowsRoot, names);
    }
    std::map<std::string, fs::path> found;
    Names missing;
    for (const std::string& name : names) {
        std::error_code error;
        if (fs::is_regular_file(layout.linuxBuild / name, error)) {
            found[name] = layout.linuxBuild / name;
        } else {
            missing.push_back(name);
        }
    }
    if (!missing.empty()) {
        throw ReleaseError("not built: " + JoinedNames(missing) + " (in " + PathText(layout.linuxBuild) +
                           "; run without --no-build)");
    }
    return found;
}

std::map<std::string, fs::path> BuiltProgramsUnder(const fs::path& root, const std::vector<std::string>& names)
{
    std::map<std::string, fs::path> found;
    Names missing;
    for (const std::string& name : names) {
        std::vector<fs::path> matches;
        std::error_code error;
        if (fs::is_directory(root, error)) {
            for (auto entry = fs::recursive_directory_iterator(root, error);
                 entry != fs::recursive_directory_iterator(); entry.increment(error)) {
                if (entry->path().filename() == "CMakeFiles" || entry->path().filename() == "vcpkg_installed") {
                    entry.disable_recursion_pending();
                } else if (entry->is_regular_file(error) && entry->path().filename() == fs::path(name)) {
                    matches.push_back(entry->path());
                }
            }
        }
        if (matches.size() > 1) {
            throw ReleaseError(name + ": built more than once under " + PathText(root) + " (" + PathText(matches[0]) +
                               ", " + PathText(matches[1]) + ")");
        }
        if (matches.empty()) {
            missing.push_back(name);
        } else {
            found[name] = matches[0];
        }
    }
    if (!missing.empty()) {
        throw ReleaseError("not built: " + JoinedNames(missing) + " (in " + PathText(root) +
                           "; run without --no-build)");
    }
    return found;
}

Rootfs ReadRootfs(std::string_view tar)
{
    std::vector<Entry> entries;
    try {
        entries = ReadTar(tar);
    } catch (const ArchiveError& e) {
        throw ReleaseError(std::string("the root file system: ") + e.what());
    }
    Rootfs rootfs;
    for (Entry& entry : entries) {
        const Names parts = PartsOf(entry.name);
        if ((!parts.empty() && parts[0] == "/") || std::find(parts.begin(), parts.end(), "..") != parts.end()) {
            throw ReleaseError(entry.name + ": outside the root file system");
        }
        if (entry.kind == Entry::Kind::Other) {
            throw ReleaseError(entry.name + ": a device, a fifo or a socket, which the container's runtime makes");
        }
        std::string relative;
        for (const std::string& part : parts) {
            relative += (relative.empty() ? "" : "/") + part;
        }
        if (relative.empty()) {
            continue; // the root itself
        }
        if (entry.kind == Entry::Kind::File) {
            rootfs.files[relative] = std::move(entry.data);
        }
        entry.data.clear();
        entry.name = relative;
        rootfs.entries[relative] = std::move(entry);
    }
    return rootfs;
}

std::vector<std::string> CheckLxc(const Rootfs& rootfs, const std::string& version)
{
    std::vector<std::string> problems;
    auto entry = [&](const std::string& path) -> const Entry* {
        const auto found = rootfs.entries.find(path);
        return found == rootfs.entries.end() ? nullptr : &found->second;
    };
    auto linkTo = [&](const std::string& path, const std::string& ending, const std::string& what) {
        const Entry* link = entry(path);
        if (link == nullptr || link->kind != Entry::Kind::Link || link->hardLink || !link->target.ends_with(ending)) {
            problems.push_back(path + ": not a link to " + ending + " (" + what + ")");
        }
    };
    linkTo("sbin", "usr/sbin", "Debian's merged /usr");
    linkTo("usr/sbin/init", "/systemd", "systemd as /sbin/init");
    linkTo("etc/os-release", "usr/lib/os-release", "the system's name");
    linkTo("etc/systemd/system/multi-user.target.wants/verity-server.service", "/verity-server.service",
           "the unit enabled");
    for (const char* unit : {"systemd-networkd.service", "systemd-networkd.socket"}) {
        linkTo(std::string("etc/systemd/system/") + unit, "/dev/null", "masked: ifupdown manages the network");
    }
    const auto osRelease = rootfs.files.find("usr/lib/os-release");
    if (osRelease != rootfs.files.end() && osRelease->second.find("\nID=debian\n") == std::string::npos) {
        problems.emplace_back("usr/lib/os-release: not Debian's");
    }
    const auto passwd = rootfs.files.find("etc/passwd");
    const std::string user = "\nverity:x:" + std::to_string(kServerUid) + ":";
    if (passwd != rootfs.files.end() && ("\n" + passwd->second).find(user) == std::string::npos) {
        problems.push_back("etc/passwd: no user verity with uid " + std::to_string(kServerUid));
    }
    const Entry* folder = entry("srv/eo");
    if (folder == nullptr || folder->kind != Entry::Kind::Folder || folder->uid != kServerUid) {
        problems.push_back("srv/eo: not a folder of uid " + std::to_string(kServerUid) + " (the server folder)");
    }
    for (const auto& [path, item] : rootfs.entries) {
        if (path.starts_with(kLxcBin) && item.kind == Entry::Kind::File && (item.mode != 0755 || item.uid != 0)) {
            problems.push_back(path + ": not root's with permissions 0755");
        }
        for (const std::string& runtime : LxcRuntimeFolders()) {
            if (path.starts_with(runtime)) {
                std::string problem = path;
                problem.append(": in ").append(runtime).append(", which the container's runtime fills");
                problems.push_back(std::move(problem));
            }
        }
        if (path.starts_with("etc/ssh/ssh_host_")) {
            problems.push_back(path + ": an ssh host key, which each container must make for itself");
        }
        if (item.kind == Entry::Kind::Link) {
            if (const auto reason = DeniedReason(path)) {
                problems.push_back(path + ": denied: " + *reason);
            }
        }
    }
    for (const char* id : {"etc/machine-id", "var/lib/dbus/machine-id"}) {
        const auto file = rootfs.files.find(id);
        if (file != rootfs.files.end() && !file->second.empty()) {
            problems.push_back(std::string(id) + ": set, so every container made from it would share it");
        }
    }
    // EO Verity's own files: each listed in the manifest with its SHA-256, and nothing else in its folders.
    Files ours;
    for (const auto& [path, data] : rootfs.files) {
        if (path == LxcManifest()) {
            ours[kManifest] = data;
        } else if (path.starts_with(std::string(kLxcShare) + "/") || path.starts_with(kLxcBin) || path == kLxcUnit) {
            ours[path] = data;
        }
    }
    Append(problems, CheckManifest(ours));
    const auto stamped = rootfs.files.find(std::string(kLxcShare) + "/VERSION");
    if (stamped == rootfs.files.end() || tools::StripBlanks(stamped->second) != version) {
        problems.push_back(std::string(kLxcShare) + "/VERSION: not " + version);
    }
    return problems;
}

Files IncusMetadata(const std::string& version, std::int64_t when)
{
    const std::string name = std::string(kProject) + "-" + version + "-" + PackageOf("lxc").name;
    return {{"metadata.yaml", "architecture: x86_64\n"
                              "creation_date: " +
                                  std::to_string(when) +
                                  "\n"
                                  "properties:\n"
                                  "  architecture: amd64\n"
                                  "  description: EO Verity " +
                                  version +
                                  " server (Debian 13)\n"
                                  "  name: " +
                                  name +
                                  "\n"
                                  "  os: debian\n"
                                  "  release: trixie\n"
                                  "  variant: eo-verity\n"
                                  "  version: \"" +
                                  version +
                                  "\"\n"
                                  "templates:\n"
                                  "  /etc/hostname:\n"
                                  "    when:\n"
                                  "      - create\n"
                                  "      - copy\n"
                                  "    template: hostname.tpl\n"},
            {"templates/hostname.tpl", "{{ container.name }}\n"}};
}

std::vector<std::string> CheckIncusMetadata(const Files& files, const std::string& version)
{
    std::vector<std::string> problems;
    const auto metadata = files.find("metadata.yaml");
    if (metadata != files.end()) {
        for (const std::string& line : {std::string("architecture: x86_64\n"), "\n  version: \"" + version + "\"\n"}) {
            if (metadata->second.find(line) == std::string::npos) {
                problems.push_back("metadata.yaml: no line '" + tools::StripBlanks(line) + "'");
            }
        }
    }
    return problems;
}

Files LxcPayload(const Layout& layout, const std::string& version, const std::map<std::string, fs::path>& binaries)
{
    Files server = ServerFiles(layout, version, binaries);
    server["QUICKSTART.md"] = Read(layout.repo / "tools" / "release" / "lxc" / "QUICKSTART.md");
    Files payload;
    for (auto& [path, data] : server) {
        payload[LxcPath(path)] = std::move(data);
    }
    payload[kLxcUnit] = Read(layout.lxcSource / "verity-server.service");
    Files listed = payload;
    listed[kManifest] = "";
    payload[LxcManifest()] = ManifestText(listed);
    return payload;
}

std::size_t FaceCount(const Files& files)
{
    return static_cast<std::size_t>(std::count_if(files.begin(), files.end(), [](const auto& file) {
        const std::string& path = file.first;
        return path.find('/', 6) == std::string::npos && path.size() > 7 &&
               path.compare(path.size() - 7, 7, ".eofont") == 0;
    }));
}

Files FacesIn(const fs::path& folder)
{
    std::error_code error;
    if (!fs::is_directory(folder, error)) {
        throw ReleaseError(PathText(folder) + ": no such folder (the faces: verity-release fonts OUT)");
    }
    Files files;
    for (const auto& entry : fs::recursive_directory_iterator(folder)) {
        if (entry.is_regular_file()) {
            const std::u8string relative = entry.path().lexically_relative(folder).generic_u8string();
            files["fonts/" + std::string(relative.begin(), relative.end())] = ReadFile(entry.path());
        }
    }
    if (FaceCount(files) == 0) {
        throw ReleaseError(PathText(folder) + ": no .eofont faces in it");
    }
    return files;
}

Files FacesFrom(const fs::path& package)
{
    const std::string name = PathText(package.filename());
    const std::string head = std::string(kProject) + "-";
    const std::size_t dash = name.find('-', head.size());
    if (name.rfind(head, 0) != 0 || dash == std::string::npos) {
        throw ReleaseError(name + ": not a " + kProject + " package name");
    }
    const std::string version = name.substr(head.size(), dash - head.size());
    const Package& from = PackageFor(package, version);
    if (from.key != "tools-windows" && from.key != "tools-linux" && from.key != "tools-macos") {
        throw ReleaseError(name + ": not a tools package (--fonts-from takes one)");
    }
    std::vector<std::string> problems = Verify(package, from, version);
    if (!problems.empty()) {
        std::string text;
        for (const std::string& problem : problems) {
            text += "\n  " + problem;
        }
        throw ReleaseError(name + ": failed its check:" + text);
    }
    Files faces;
    for (auto& [path, data] : ReadArchive(package, PackageStem(version, from))) {
        if (path.rfind("fonts/", 0) == 0) {
            faces[path] = std::move(data);
        }
    }
    return faces;
}

MusicPins LicencePins(const Layout& layout)
{
    const fs::path file = layout.repo / "client" / "tools" / "soundfont-pins.json";
    tools::JsonValue pins;
    try {
        pins = tools::ParseJson(ReadFile(file));
    } catch (const std::exception& e) {
        throw ReleaseError(PathText(file) + ": " + e.what());
    }
    const tools::JsonValue* licence = pins.find("licence");
    MusicPins out;
    for (const auto& [key, value] : std::vector<std::pair<const char*, std::string*>>{
             {"name", &out.name}, {"url", &out.url}, {"sha256", &out.sha256}}) {
        const tools::JsonValue* field = licence != nullptr ? licence->find(key) : nullptr;
        if (field == nullptr || field->kind != tools::JsonValue::Kind::String || field->text.empty()) {
            throw ReleaseError(PathText(file) + ": no licence." + key);
        }
        *value = field->text;
    }
    return out;
}

std::string MusicLicence(const Layout& layout)
{
    const MusicPins pins = LicencePins(layout);
    const fonts::Source source{pins.url.c_str(), pins.name.c_str(), pins.sha256.c_str()};
    try {
        return fonts::Fetch(source, layout.cache);
    } catch (const std::runtime_error& e) {
        throw ReleaseError(e.what());
    }
}

fs::path Pack(const fs::path& out, const std::string& version, const std::string& key, Files files, std::int64_t when,
              const Files& drawn, const std::function<void(const std::string&)>& say)
{
    const Package& package = PackageOf(key);
    files.erase(kManifest);
    files[kManifest] = ManifestText(files);
    std::vector<std::string> problems = CheckFiles(package, files, version);
    for (std::string& problem : CheckFonts(files, drawn)) {
        problems.push_back(std::move(problem));
    }
    if (key == "client-windows") {
        for (std::string& problem : CheckClientImports(files)) {
            problems.push_back(std::move(problem));
        }
    }
    if (key == "client-macos") {
        for (std::string& problem : CheckMacosClient(files)) {
            problems.push_back(std::move(problem));
        }
    }
    auto joined = [](const std::vector<std::string>& lines) {
        std::string text;
        for (const std::string& line : lines) {
            text += "\n  " + line;
        }
        return text;
    };
    if (!problems.empty()) {
        throw ReleaseError(package.name + ": refusing to pack:" + joined(problems));
    }
    const fs::path target = out / PackageFile(version, package);
    WriteArchive(target, PackageStem(version, package), package.archive, files, when);
    problems = Verify(target, package, version);
    if (!problems.empty()) {
        fs::remove(target);
        throw ReleaseError("the package failed its own check:" + joined(problems));
    }
    Say(say, "packed " + PathText(target.filename()) + ": " + std::to_string(files.size()) + " files, " +
                 std::to_string(fs::file_size(target)) + " bytes");
    return target;
}

std::vector<fs::path> PackLxc(const Layout& layout, const fs::path& out, const std::string& version,
                              const std::map<std::string, fs::path>& binaries, std::int64_t when,
                              const std::function<void(const std::string&)>& say)
{
    const Files payload = LxcPayload(layout, version, binaries);
    const fs::path stage = layout.lxcWork / "payload";
    const fs::path built = layout.lxcWork / "rootfs";
    fs::remove_all(layout.lxcWork);
    for (const auto& [path, data] : payload) {
        fs::create_directories((stage / fs::path(reinterpret_cast<const char8_t*>(path.c_str()))).parent_path());
        WriteFile(stage / fs::path(reinterpret_cast<const char8_t*>(path.c_str())), data);
    }
    const tools::Environment env = tools::CurrentEnvironment();
    if (!tools::FindProgram("docker", env)) {
        throw ReleaseError("docker not found: install Docker for the LXC template, or pass --no-linux");
    }
    Run(layout,
        {"docker", "build", "-f", "server/lxc/Dockerfile", "--build-context", "lxc=" + PathText(layout.lxcSource),
         "--build-arg", "SOURCE_DATE_EPOCH=" + std::to_string(when), "--output", "type=local,dest=" + PathText(built),
         PathText(stage)},
        env, say);
    const std::string tar = Read(built / "rootfs.tar");
    const Rootfs rootfs = ReadRootfs(tar);
    const Package lxc = PackageOf("lxc");
    std::vector<std::string> problems = CheckFiles(lxc, rootfs.files, version);
    Append(problems, CheckLxc(rootfs, version));
    for (const auto& [path, data] : payload) {
        const auto file = rootfs.files.find(path);
        if (file != rootfs.files.end() && file->second != data) {
            problems.push_back(path + ": not the file verity-release staged");
        }
    }
    if (!problems.empty()) {
        throw ReleaseError(lxc.name + ": refusing to pack:" + Indented(problems));
    }
    const Package incus = PackageOf("lxc-incus");
    const std::vector<std::pair<const Package*, std::string>> archives = {
        {&lxc, Xz(tar)},
        {&incus, Xz(WriteTar("", IncusMetadata(version, when), when, [](const std::string&) { return false; }))}};
    std::vector<fs::path> targets;
    for (const auto& [package, bytes] : archives) {
        const fs::path target = out / PackageFile(version, *package);
        WriteFile(target, bytes);
        problems = Verify(target, *package, version);
        if (!problems.empty()) {
            fs::remove(target);
            throw ReleaseError("the package failed its own check:" + Indented(problems));
        }
        const std::size_t count = package == &lxc ? rootfs.entries.size() : IncusMetadata(version, when).size();
        Say(say, "packed " + PathText(target.filename()) + ": " + std::to_string(count) + " entries, " +
                     std::to_string(fs::file_size(target)) + " bytes");
        targets.push_back(target);
    }
    return targets;
}

void WriteSums(const fs::path& out, std::vector<fs::path> targets)
{
    std::sort(targets.begin(), targets.end());
    std::string text;
    for (const fs::path& target : targets) {
        text += (text.empty() ? "" : "\n") + Sha256Hex(ReadFile(target)) + "  " + PathText(target.filename());
    }
    WriteFile(out / "SHA256SUMS", text + "\n");
}

std::string Usage()
{
    return "usage: verity-release [--out DIR] [--no-build] [--no-linux] [--verify PACKAGE [PACKAGE ...]]\n"
           "       verity-release --macos [--out DIR] [--no-build] [--faces-from DIR | --fonts-from TOOLS-PACKAGE]\n"
           "       verity-release lxc [--out DIR] [--no-build]\n"
           "       verity-release fonts OUT [--fontgen EXE | --faces DIR]\n"
           "       verity-release font-compare ORIGINAL OTHER [--png FILE] [--json FILE]\n";
}

Options ParseOptions(const std::vector<std::string>& arguments)
{
    Options options;
    options.lxcOnly = !arguments.empty() && arguments[0] == "lxc";
    for (std::size_t i = options.lxcOnly ? 1 : 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "-h" || argument == "--help") {
            options.help = true;
        } else if (argument == "--no-build") {
            options.noBuild = true;
        } else if (argument == "--no-linux") {
            options.noLinux = true;
        } else if (argument == "--macos") {
            options.macos = true;
        } else if (argument == "--faces-from" || argument.rfind("--faces-from=", 0) == 0) {
            if (argument == "--faces-from" && i + 1 == arguments.size()) {
                throw std::invalid_argument("--faces-from: expected one argument");
            }
            const std::string value = argument == "--faces-from" ? arguments[++i] : argument.substr(13);
            options.facesFrom = fs::path(reinterpret_cast<const char8_t*>(value.c_str()));
        } else if (argument == "--fonts-from" || argument.rfind("--fonts-from=", 0) == 0) {
            if (argument == "--fonts-from" && i + 1 == arguments.size()) {
                throw std::invalid_argument("--fonts-from: expected one argument");
            }
            const std::string value = argument == "--fonts-from" ? arguments[++i] : argument.substr(13);
            options.fontsFrom = fs::path(reinterpret_cast<const char8_t*>(value.c_str()));
        } else if (argument == "--out" || argument.rfind("--out=", 0) == 0) {
            if (argument == "--out" && i + 1 == arguments.size()) {
                throw std::invalid_argument("--out: expected one argument");
            }
            options.out = fs::path(
                reinterpret_cast<const char8_t*>((argument == "--out" ? arguments[++i] : argument.substr(6)).c_str()));
        } else if (argument == "--verify") {
            options.verify.clear();
            while (i + 1 < arguments.size() && arguments[i + 1].rfind('-', 0) != 0) {
                options.verify.emplace_back(reinterpret_cast<const char8_t*>(arguments[++i].c_str()));
            }
            if (options.verify.empty()) {
                throw std::invalid_argument("--verify: expected at least one argument");
            }
        } else {
            throw std::invalid_argument("unrecognized arguments: " + argument);
        }
    }
    if (options.lxcOnly && (options.noLinux || options.macos || !options.verify.empty())) {
        throw std::invalid_argument("lxc: takes only --out and --no-build");
    }
    if ((!options.fontsFrom.empty() || !options.facesFrom.empty()) && !options.macos) {
        throw std::invalid_argument("--fonts-from and --faces-from: only with --macos");
    }
    if (!options.fontsFrom.empty() && !options.facesFrom.empty()) {
        throw std::invalid_argument("--fonts-from and --faces-from: one or the other");
    }
    return options;
}

int Release(const Options& options, const Layout& layout, const std::function<void(const std::string&)>& say)
{
    const std::string version = Version(layout);
    if (!options.verify.empty()) {
        std::vector<std::string> problems;
        for (const fs::path& path : options.verify) {
            for (std::string& problem : Verify(path, PackageFor(path, version), version)) {
                problems.push_back(std::move(problem));
            }
        }
        for (const std::string& problem : problems) {
            Say(say, problem);
        }
        Say(say, problems.empty() ? "release: " + std::to_string(options.verify.size()) + " package(s) verified"
                                  : "release: verify FAILED");
        return problems.empty() ? 0 : 1;
    }
    if (options.lxcOnly) {
        // the LXC template alone, from the Linux programs in out/release-linux-bin (built first without --no-build)
        if (!options.noBuild) {
            BuildLinux(layout, say);
        }
        CheckLinuxVersion(layout, version);
        const auto programs = BuiltPrograms(layout, false, {"verity-server", "verity-dbtool", kWorldTool});
        const fs::path out = options.out.empty() ? layout.lxcWork / "packages" : options.out;
        fs::create_directories(out);
        const std::vector<fs::path> targets =
            PackLxc(layout, out, version, programs, SourceDate(layout, tools::CurrentEnvironment()), say);
        WriteSums(out, targets);
        Say(say, "release: the LXC template of " + version + " in " + PathText(out));
        return 0;
    }
    if (!ChangelogHas(layout, version)) {
        throw ReleaseError("CHANGELOG.md has no '## " + version + "' entry");
    }
    if (options.macos) {
        return ReleaseMacos(options, layout, version, say);
    }
    if (!options.noBuild) {
        BuildWindows(layout, say);
        BuildWeb(layout, say);
        BuildFontgen(layout, say);
        BuildDesktop(layout, say);
        if (!options.noLinux) {
            BuildLinux(layout, say);
            BuildLinuxClient(layout, say);
        }
    }
    CheckWindowsVersion(layout, version);
    if (!options.noLinux) {
        CheckLinuxVersion(layout, version);
    }
    const auto windowsClients = ClientBuilt(layout, ClientOs::Windows);
    CheckClientVersion(windowsClients, version);
    Files windowsClientBytes;
    for (const auto& [name, path] : windowsClients) {
        windowsClientBytes[name] = Read(path);
    }
    if (const auto problems = CheckClientImports(windowsClientBytes); !problems.empty()) {
        throw ReleaseError(JoinedNames(problems));
    }
    const auto linuxClients =
        options.noLinux ? std::map<std::string, fs::path>{} : ClientBuilt(layout, ClientOs::Linux);
    CheckClientVersion(linuxClients, version);
    // the tools' programs, found (or every missing one named) before anything is packed
    const auto windowsPrograms = BuiltPrograms(layout, true, ToolPrograms(true));
    const auto linuxPrograms =
        options.noLinux ? std::map<std::string, fs::path>{} : BuiltPrograms(layout, false, ToolPrograms(false));
    const std::string worldExe = std::string(kWorldTool) + ".exe";
    const std::int64_t when = SourceDate(layout, tools::CurrentEnvironment());
    const fs::path out = options.out.empty() ? layout.repo / "out" / "release" : options.out;
    fs::create_directories(out);
    for (const std::string& stale : Glob(out, std::string(kProject) + "-*")) {
        fs::remove(out / stale);
    }
    std::vector<fs::path> targets;
    targets.push_back(Pack(out, version, "windows",
                           ServerFiles(layout, version,
                                       {{"verity-server.exe", layout.windowsBuild / "verity-server.exe"},
                                        {"verity-dbtool.exe", layout.windowsBuild / "verity-dbtool.exe"},
                                        {worldExe, windowsPrograms.at(worldExe)}}),
                           when, {}, say));
    if (!options.noLinux) {
        targets.push_back(Pack(out, version, "linux",
                               ServerFiles(layout, version,
                                           {{"verity-server", layout.linuxBuild / "verity-server"},
                                            {"verity-dbtool", layout.linuxBuild / "verity-dbtool"},
                                            {kWorldTool, linuxPrograms.at(kWorldTool)}},
                                           true),
                               when, {}, say));
    }
    targets.push_back(Pack(out, version, "web", WebFiles(layout, version), when, {}, say));
    const Files drawn = DrawFonts(layout, say);
    const std::string licence = MusicLicence(layout);
    targets.push_back(Pack(out, version, "tools-windows",
                           ToolsPackageFiles(layout, version, windowsPrograms, drawn, licence), when, drawn, say));
    if (!options.noLinux) {
        targets.push_back(Pack(out, version, "tools-linux",
                               ToolsPackageFiles(layout, version, linuxPrograms, drawn, licence), when, drawn, say));
        if (AtLeast(version, "1.3.0")) {
            for (const fs::path& target : PackLxc(layout, out, version,
                                                  {{"verity-server", layout.linuxBuild / "verity-server"},
                                                   {"verity-dbtool", layout.linuxBuild / "verity-dbtool"},
                                                   {kWorldTool, linuxPrograms.at(kWorldTool)}},
                                                  when, say)) {
                targets.push_back(target);
            }
        }
    }
    targets.push_back(Pack(out, version, "client-windows",
                           ClientFiles(layout, version, ClientOs::Windows, windowsClients), when, {}, say));
    if (!options.noLinux) {
        targets.push_back(Pack(out, version, "client-linux",
                               ClientFiles(layout, version, ClientOs::Linux, linuxClients), when, {}, say));
    }
    WriteSums(out, targets);
    Say(say,
        "release: " + version + " in " + PathText(out) + (options.noLinux ? " (no Linux package: --no-linux)" : ""));
    return 0;
}

} // namespace verity::release
