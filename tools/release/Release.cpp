#include "Release.h"

#include "Fonts.h"

#include "verity/tools/Json.h"
#include "verity/tools/Sha256.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <set>
#include <sstream>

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
        out.push_back(folder + "/" + name);
    }
    return out;
}

// Nothing licensed or private ever goes in a package, wherever it sits. Extensions: the 0.0.28 data files (graphics,
// maps, pub files, quests, sounds, music), fonts, sound banks, databases, certificates and keys, debug files.
const std::set<std::string> kDeniedSuffixes = {
    ".egf",     ".emf", ".eif", ".enf", ".esf", ".ecf", ".edf", ".eqf", ".ems", ".mid",  ".midi",  ".wav", ".mp3",
    ".ogg",     ".dls", ".sf2", ".sf3", ".ttf", ".otf", ".ttc", ".fon", ".fnt", ".woff", ".woff2", ".bmp", ".sqlite",
    ".sqlite3", ".db",  ".pem", ".key", ".crt", ".p12", ".pfx", ".pdb", ".ilk", ".idb",  ".map",   ".pw",
};
// Folder names the game data and the asset step use, and the TDx library's.
const std::set<std::string> kDeniedFolders = {"assets", "gfx",    "sfx",  "mfx",   "jbox", "maps",    "pub",  "quests",
                                              "help",   "screen", "data", "music", "egf",  "startup", "logs", "tdx"};
// File names, matched without case: the music bank and anything derived from it, the TDx library, a live server
// config (it can hold a database password), environment files.
const Names kDeniedNames = {"*gm.dls*", "gm-*",     "tdx*",       "verity.ini", "server.ini",
                            ".env*",    "*.sqlite", "*.sqlite-*", "*.db-*"};
// Text that has no business in a package.
const Names kDeniedText = {"PRIVATE KEY-----"};
// The root files copied into every package when they exist (the licence and the notices).
const Names kRootNotices = {"LICENSE*", "NOTICE*", "THIRD_PARTY_NOTICES*", "COPYING*"};

const Names kCommonAllowed = {kManifest,  "QUICKSTART.md", "CHANGELOG.md",         "VERSION",
                              "LICENSE*", "NOTICE*",       "THIRD_PARTY_NOTICES*", "COPYING*"};
// The licence and the third-party notices at the repository's root: a package without them is not packed.
const Names kCommonRequired = {kManifest, "QUICKSTART.md", "CHANGELOG.md",
                               "VERSION", "LICENSE",       "THIRD_PARTY_NOTICES.md"};
const Names kServerExtras = {"config/verity.example.ini", "sql/schema.sqlite.sql", "sql/schema.mysql.sql"};
// The Wine face's corresponding source (LGPL 2.1 section 4) and the conversion programs (Fonts.h).
const Names kFontSource = Under("fonts/source", {"README.txt", "ms_sans_serif.sfd", "debian-fstype.patch", "genttf.ff",
                                                 "sfnt2fon.c", "sfnt2fon-Makefile.in", "Wine-LICENSE", "Wine-AUTHORS",
                                                 "verity-Fonts.cpp", "verity-FontGen.cpp"});
// The asset step's data and the faces' licences and sources, in both tools packages.
const Names kToolsFiles = Joined({Names{"startup-assets.json", "LICENSE-GeneralUser-GS.txt", "fonts/README.txt",
                                        "fonts/LICENSE-Wine-fonts.txt", "fonts/LICENSE-Liberation.txt"},
                                  kFontSource});
// The programs each tools package holds, built for its OS (".exe" on Windows): the asset step with its music bank and
// its 0.3 graphics updates.
const Names kToolPrograms = {"verity-assets", "verity-soundfont", "verity-egfpatch"};
// 1.1.0 (docs/VERSIONS_PLAN.md): the 0.3 graphics updates' program and 0.3.29K's start-up list.
const Names kToolProgramsSince1_1 = {"verity-egfpatch"};
const Names kToolsSince1_1 = {"startup-assets-0.3.29k.json"};
const Names kWebSite = {"site/index.html",         "site/verity_client.js", "site/verity_client.wasm",
                        "site/verity-loader.js",   "site/verity-build.js",  "site/verity-site.json",
                        "site/verity-version.json"};
// 1.1.0: the 0.3.29K client's page beside the 0.0.28 one (VERSIONS_PLAN 4.3), a whole page of its own: one page serves
// one client (3.3), and each page's verity-version.json is its own build's.
const Names kWebSite0329k =
    Under(kSite0329k, {"index.html", "verity_client-0.3.29k.js", "verity_client-0.3.29k.wasm", "verity-loader.js",
                       "verity-build.js", "verity-site.json", "verity-version.json"});
// Each page's icons and web app manifest (branding/README.md), as client/web holds them.
const Names kPageIcons = {"verity.webmanifest",
                          "icons/favicon.svg",
                          "icons/favicon-16.png",
                          "icons/favicon-32.png",
                          "icons/apple-touch-icon-180.png",
                          "icons/icon-192.png",
                          "icons/icon-512.png",
                          "icons/icon-maskable-512.png"};
const Names kWebIcons = Joined({Names(Under("site", kPageIcons)), Names(Under(kSite0329k, kPageIcons))});
const Names kPresetVersions = {"0.0.28", "0.3.29k", "0.3.29k-extended"};
// 1.2.0: the 0.3.29K client with its fixes on and the server's 0.3 extras (presets/0.3.29k-extended/README.txt).
const std::set<std::string> kPresetsSince1_2 = {"0.3.29k-extended"};
const Names kPresetSite = {"setup.ini", "verity-site.json"};
const Names kPresetServer = {"verity.ini.fragment"};
// Each preset's README (what the preset is and how to use it) goes in every package that ships the preset.
constexpr const char* kPresetReadme = "README.txt";

Names PresetPaths(bool since1_2, const Names& names)
{
    Names out;
    for (const std::string& version : kPresetVersions) {
        if (kPresetsSince1_2.contains(version) != since1_2) {
            continue;
        }
        for (const std::string& name : names) {
            out.push_back("presets/" + version + "/" + name);
        }
    }
    return out;
}

const Names kServerPresetNames = Joined({kPresetServer, Names{kPresetReadme}});
const Names kWebPresets = PresetPaths(false, kPresetSite);
const Names kServerPresets = PresetPaths(false, kServerPresetNames);
const Names kWebPresets1_2 = PresetPaths(true, kPresetSite);
const Names kServerPresets1_2 = PresetPaths(true, kServerPresetNames);

Names ProgramFiles(const Names& programs, bool windows)
{
    Names out;
    for (const std::string& program : programs) {
        out.push_back(windows ? program + ".exe" : program);
    }
    return out;
}

Names ToolPrograms(bool windows)
{
    return ProgramFiles(kToolPrograms, windows);
}

std::vector<Package> MakePackages()
{
    const Names serverAllowed = {"presets/*/verity.ini.fragment", "presets/*/README.txt"};
    std::vector<Package> packages;
    packages.push_back(
        {"windows",
         "server-windows-x64",
         "zip",
         Joined({kCommonAllowed, kServerExtras, Names{"verity-server.exe", "verity-dbtool.exe"}, serverAllowed}),
         Joined({kCommonRequired, kServerExtras, Names{"verity-server.exe", "verity-dbtool.exe"}}),
         {{"1.1.0", kServerPresets}, {"1.2.0", kServerPresets1_2}}});
    packages.push_back({"linux",
                        "server-linux-x64",
                        "tar.gz",
                        Joined({kCommonAllowed, kServerExtras, Names{"verity-server", "verity-dbtool"}, serverAllowed}),
                        Joined({kCommonRequired, kServerExtras, Names{"verity-server", "verity-dbtool"}}),
                        {{"1.1.0", kServerPresets}, {"1.2.0", kServerPresets1_2}}});
    const std::string site0329kScripts = std::string(kSite0329k) + "/verity-*.js";
    packages.push_back(
        {"web",
         "web",
         "zip",
         Joined({kCommonAllowed, kWebSite, kWebSite0329k, kWebIcons,
                 Names{"site/verity-*.js", site0329kScripts, "examples/setup.ini", "presets/*/setup.ini",
                       "presets/*/verity-site.json", "presets/*/README.txt"}}),
         Joined({kCommonRequired, kWebSite, Under("site", kPageIcons), Names{"examples/setup.ini"}}),
         {{"1.1.0", Joined({kWebPresets, kWebSite0329k, Under(kSite0329k, kPageIcons)})}, {"1.2.0", kWebPresets1_2}}});
    // The tools packages, one per OS.
    const Names faces = {"fonts/MS_Sans_Serif-*.eofont", "fonts/Arial-*.eofont"};
    const Names requiredFaces = {"fonts/MS_Sans_Serif-8.eofont", "fonts/Arial-7.eofont"};
    for (const bool windows : {true, false}) {
        const Names programs = ToolPrograms(windows);
        const Names since1_1 = Joined({kToolsSince1_1, ProgramFiles(kToolProgramsSince1_1, windows)});
        Names base;
        std::copy_if(programs.begin(), programs.end(), std::back_inserter(base), [&](const std::string& program) {
            return std::find(since1_1.begin(), since1_1.end(), program) == since1_1.end();
        });
        packages.push_back({windows ? "tools-windows" : "tools-linux",
                            windows ? "tools-windows-x64" : "tools-linux-x64",
                            windows ? "zip" : "tar.gz",
                            Joined({kCommonAllowed, kToolsFiles, kToolsSince1_1, programs, faces}),
                            Joined({kCommonRequired, kToolsFiles, base, requiredFaces}),
                            {{"1.1.0", since1_1}}});
    }
    return packages;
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

// The names in `folder` matching `pattern`, sorted, as pathlib's glob finds them (without case on Windows).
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

// A path for a message, with the system's separators (a name joined with '/' shows '\' on Windows, as pathlib shows
// it).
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

// A JSON member read back, shown in a message: a string in quotes, a missing one as None.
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
    for (const std::string& target : kToolPrograms) {
        if (help.output.find("\n" + target + ": ") == std::string::npos) { // Ninja's "NAME: phony" lines
            missing.push_back(target);
        }
    }
    if (help.code != 0 || !missing.empty()) {
        throw ReleaseError("no CMake target " + JoinedNames(missing) + ": the tools packages need them");
    }
    std::vector<std::string> build = {"cmake",    "--build",       "--preset",     "windows-clang-release",
                                      "--target", "verity-server", "verity-dbtool"};
    build.insert(build.end(), kToolPrograms.begin(), kToolPrograms.end());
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
        if (printed != program + " " + version) {
            throw ReleaseError(exe + " --version printed '" + printed + "', not " + program + " " + version +
                               ": rebuild it");
        }
    }
}

void CheckLinuxVersion(const Layout& layout, const std::string& version)
{
    for (const std::string name : {"verity-server", "verity-dbtool"}) {
        if (Read(layout.linuxBuild / name).find(version + std::string(1, '\0')) == std::string::npos) {
            throw ReleaseError(name + " (Linux) does not carry the version " + version + ": rebuild it");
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
    Files files;
    std::size_t faces = 0;
    for (const auto& entry : fs::recursive_directory_iterator(layout.freeFonts)) {
        if (entry.is_regular_file()) {
            const std::u8string relative = entry.path().lexically_relative(layout.freeFonts).generic_u8string();
            files["fonts/" + std::string(relative.begin(), relative.end())] = ReadFile(entry.path());
            if (entry.path().parent_path() == layout.freeFonts && entry.path().extension() == ".eofont") {
                ++faces;
            }
        }
    }
    Say(say, "fonts: " + std::to_string(faces) + " faces in " + PathText(layout.freeFonts));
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
    return kServerPresets;
}
const std::vector<std::string>& ServerPresets1_2()
{
    return kServerPresets1_2;
}
const std::vector<std::string>& WebPresets()
{
    return kWebPresets;
}
const std::vector<std::string>& WebPresets1_2()
{
    return kWebPresets1_2;
}
const std::vector<std::string>& WebSite()
{
    return kWebSite;
}
const std::vector<std::string>& WebSite0329k()
{
    return kWebSite0329k;
}
const std::vector<std::string>& PageIcons()
{
    return kPageIcons;
}
const std::vector<std::string>& ToolsFiles()
{
    return kToolsFiles;
}
const std::vector<std::string>& ToolsSince1_1()
{
    return kToolsSince1_1;
}
std::vector<std::string> ToolProgramFiles(bool windows)
{
    return ToolPrograms(windows);
}
const std::vector<std::string>& PresetVersions()
{
    return kPresetVersions;
}

Layout::Layout(fs::path root)
    : repo(std::move(root)), windowsRoot(repo / "build" / "windows-clang-release"),
      windowsBuild(windowsRoot / "server"), webBuild(repo / "build" / "client-web-release-operator"),
      webBuild0329k(repo / "build" / "client-web-release-operator-0.3.29k"),
      linuxBuild(repo / "out" / "release-linux-bin"),
      fontgen(repo / "build" / "client-native-release" / "verity_fontgen.exe"),
      freeFonts(repo / "out" / "release-fonts"), cache(repo / "out" / "release-cache"), presets(repo / "presets")
{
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
    if (kDeniedSuffixes.contains(tools::Lower(suffix))) {
        return "its type (" + suffix + ") is game data, a font, a sound bank, a database, a key or a debug file";
    }
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        const std::string folder = tools::Lower(parts[i]);
        if (kDeniedFolders.contains(folder) || folder.rfind("tdx", 0) == 0) {
            return "it is under " + parts[i] + "/, a game data or library folder";
        }
    }
    for (const std::string& pattern : kDeniedNames) {
        if (NameMatches(name, pattern)) {
            return "its name matches " + pattern;
        }
    }
    if (data != nullptr) {
        for (const std::string& text : kDeniedText) {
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
        // no git: the earliest time
    }
    return kFirstZipTime;
}

bool IsExecutable(const std::string& path)
{
    return path == "verity-server" || path == "verity-dbtool" ||
           std::find(kToolPrograms.begin(), kToolPrograms.end(), path) != kToolPrograms.end();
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
    const Files files = ReadArchive(path, PackageStem(version, package));
    std::vector<std::string> problems = CheckFiles(package, files, version);
    for (std::string& problem : CheckManifest(files)) {
        problems.push_back(std::move(problem));
    }
    const auto stamped = files.find("VERSION");
    if (stamped == files.end() || tools::StripBlanks(stamped->second) != version) {
        problems.push_back("VERSION: not " + version);
    }
    for (std::string& problem : problems) {
        problem = fileName + ": " + problem;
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
    for (const std::string& pattern : kRootNotices) {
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
    for (const std::string& version : kPresetVersions) {
        for (const std::string& name : names) {
            const fs::path path = layout.presets / version / name;
            std::error_code error;
            if (fs::is_regular_file(path, error)) {
                files["presets/" + version + "/" + name] = ReadFile(path);
            }
        }
    }
    return files;
}

Files ServerFiles(const Layout& layout, const std::string& version, const std::map<std::string, fs::path>& binaries)
{
    Files files = CommonFiles(layout, version, layout.repo / "tools" / "release" / "server" / "QUICKSTART.md");
    Update(files, PresetFiles(layout, kServerPresetNames));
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
    names.insert(names.end(), kPageIcons.begin(), kPageIcons.end());
    Files files;
    for (const std::string& name : names) {
        files[folder + "/" + name] = Read(build / name);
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
    Update(files, PresetFiles(layout, Joined({kPresetSite, Names{kPresetReadme}})));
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
    files["LICENSE-GeneralUser-GS.txt"] = licence;
    for (const auto& [name, built] : programs) {
        files[name] = Read(built);
    }
    for (const auto& [path, data] : fonts) {
        files[path] = data;
    }
    return files;
}

std::map<std::string, fs::path> BuiltPrograms(const Layout& layout, bool windows, const std::vector<std::string>& names)
{
    std::map<std::string, fs::path> found;
    Names missing;
    for (const std::string& name : names) {
        std::vector<fs::path> matches;
        std::error_code error;
        if (!windows) {
            if (fs::is_regular_file(layout.linuxBuild / name, error)) {
                matches.push_back(layout.linuxBuild / name);
            }
        } else if (fs::is_directory(layout.windowsRoot, error)) {
            for (auto entry = fs::recursive_directory_iterator(layout.windowsRoot, error);
                 entry != fs::recursive_directory_iterator(); entry.increment(error)) {
                if (entry->path().filename() == "CMakeFiles" || entry->path().filename() == "vcpkg_installed") {
                    entry.disable_recursion_pending();
                } else if (entry->is_regular_file(error) && entry->path().filename() == fs::path(name)) {
                    matches.push_back(entry->path());
                }
            }
        }
        if (matches.size() > 1) {
            throw ReleaseError(name + ": built more than once under " + PathText(layout.windowsRoot) + " (" +
                               PathText(matches[0]) + ", " + PathText(matches[1]) + ")");
        }
        if (matches.empty()) {
            missing.push_back(name);
        } else {
            found[name] = matches[0];
        }
    }
    if (!missing.empty()) {
        throw ReleaseError("not built: " + JoinedNames(missing) + " (in " +
                           PathText(windows ? layout.windowsRoot : layout.linuxBuild) + "; run without --no-build)");
    }
    return found;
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
           "       verity-release fonts OUT [--fontgen EXE]\n"
           "       verity-release font-compare ORIGINAL OTHER [--png FILE] [--json FILE]\n";
}

Options ParseOptions(const std::vector<std::string>& arguments)
{
    Options options;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "-h" || argument == "--help") {
            options.help = true;
        } else if (argument == "--no-build") {
            options.noBuild = true;
        } else if (argument == "--no-linux") {
            options.noLinux = true;
        } else if (argument == "--out" || argument.rfind("--out=", 0) == 0) {
            if (argument == "--out" && i + 1 == arguments.size()) {
                throw std::invalid_argument("--out: expected one argument");
            }
            options.out = fs::path(
                reinterpret_cast<const char8_t*>((argument == "--out" ? arguments[++i] : argument.substr(6)).c_str()));
        } else if (argument == "--verify") {
            options.verify.clear();
            while (i + 1 < arguments.size() && arguments[i + 1].rfind("-", 0) != 0) {
                options.verify.emplace_back(reinterpret_cast<const char8_t*>(arguments[++i].c_str()));
            }
            if (options.verify.empty()) {
                throw std::invalid_argument("--verify: expected at least one argument");
            }
        } else {
            throw std::invalid_argument("unrecognized arguments: " + argument);
        }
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
    if (!ChangelogHas(layout, version)) {
        throw ReleaseError("CHANGELOG.md has no '## " + version + "' entry");
    }
    if (!options.noBuild) {
        BuildWindows(layout, say);
        BuildWeb(layout, say);
        BuildFontgen(layout, say);
        if (!options.noLinux) {
            BuildLinux(layout, say);
        }
    }
    CheckWindowsVersion(layout, version);
    if (!options.noLinux) {
        CheckLinuxVersion(layout, version);
    }
    // the tools' programs, found (or every missing one named) before anything is packed
    const auto windowsPrograms = BuiltPrograms(layout, true, ToolPrograms(true));
    const auto linuxPrograms =
        options.noLinux ? std::map<std::string, fs::path>{} : BuiltPrograms(layout, false, ToolPrograms(false));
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
                                        {"verity-dbtool.exe", layout.windowsBuild / "verity-dbtool.exe"}}),
                           when, {}, say));
    if (!options.noLinux) {
        targets.push_back(Pack(out, version, "linux",
                               ServerFiles(layout, version,
                                           {{"verity-server", layout.linuxBuild / "verity-server"},
                                            {"verity-dbtool", layout.linuxBuild / "verity-dbtool"}}),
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
    }
    WriteSums(out, targets);
    Say(say,
        "release: " + version + " in " + PathText(out) + (options.noLinux ? " (no Linux package: --no-linux)" : ""));
    return 0;
}

} // namespace verity::release
