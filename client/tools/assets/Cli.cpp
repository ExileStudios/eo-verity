#include "Cli.h"

#include "Assets.h"
#include "Egf.h"
#include "Files.h"
#include "SoundFont.h"

#include "verity/tools/Process.h"
#include "verity/tools/ToolMain.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <optional>
#include <regex>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <shellapi.h>
#endif

namespace fs = std::filesystem;

namespace verity::tools::assets {

std::vector<std::string> Utf8Arguments(int argc, char** argv)
{
#ifdef _WIN32
    (void)argc;
    (void)argv;
    std::vector<std::string> out;
    int count = 0;
    LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (wide == nullptr) {
        return out;
    }
    for (int i = 1; i < count; ++i) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        std::string text(static_cast<std::size_t>(size > 0 ? size - 1 : 0), '\0');
        if (size > 1) {
            WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, text.data(), size, nullptr, nullptr);
        }
        out.push_back(std::move(text));
    }
    LocalFree(static_cast<HLOCAL>(wide));
    return out;
#else
    return std::vector<std::string>(argv + 1, argv + argc);
#endif
}

namespace {

constexpr const char* kAssetsUsage =
    R"(usage: verity-assets [--from DIR] [--out DIR] [--version 0.0.28|0.3.29k] [--update DIR] [--overlay DIR]
                     [--server HOST:PORT | --site-server HOST:PORT] [--map-index DIR] [--music-bank FILE]
                     [--fonts DIR] [--text-quality nonantialiased|antialiased|cleartype] [--fonts-only]
                     [--manifest-only] [--themes-only]

The asset step: your own copy of the 0.0.28 client's data, and the fonts, into the assets/ folder a site serves
beside the web package's index.html, with the manifest, bitmap packs, start-up packs and compressed copies the page
reads.

  --from DIR         the folder holding the client's gfx/, sfx/, mfx/, jbox/, data/, pub/, maps/, help/, screen/ and
                     config/ (default: VERITY_GAME_DATA's GameClient/src). The files are copied unchanged.
  --out DIR          the assets folder to fill (default: assets/, or assets-0.3.29k/, in the current folder)
  --version V        the archived client the assets are for: 0.0.28 (the default) or 0.3.29k
  --update DIR       with --version 0.3.29k: the 0.3.29K release folder (default VERITY_GAME_DATA_03); its gfx/,
                     data/ and sfx/ files are copied in and its gfx-update/ bitmaps written into the libraries. No
                     program of the release is run. May be given more than once, applied in order.
  --overlay DIR      a world's client pubs and maps (the world tool's client-overlay/) laid over the data
  --site-server HOST:PORT  config/setup.ini's Host= and Port= for an operator's site: HOST a DNS name or an IPv4
                     address, PORT the one the page dials (443 behind an https proxy, or the server's ws_port) or
                     the desktop client's (the server's tcp_port, 8078 included); never an official server
  --server HOST:PORT the same two lines for the local verity-server: a loopback host and a high port
  --map-index DIR    verity/map-index.json from the server's maps/ (default: the overlay's maps/)
  --music-bank FILE  a local copy of the music's SoundFont (GeneralUser GS, checked by its SHA-256) instead of the
                     download
  --fonts DIR        the faces to copy (.eofont files with their licences; default: fonts/ beside this program,
                     else drawn by verity_fontgen on Windows)
  --text-quality Q   GDI's lfQuality for faces drawn here (default nonantialiased)
  --fonts-only       only the fonts (and the manifest)
  --manifest-only    only the manifest and the compressed copies (after the data changed)
  --themes-only      with --version 0.3.29k: only the interface themes made from the client's own libraries
                     (Synchro's three variants, in gfx/themes/; every 0.3.29K run makes them), then the manifest
)";

constexpr const char* kSoundfontUsage =
    R"(usage: verity-soundfont [--bank FILE] [--assets DIR] [--out DIR]

The music bank: GeneralUser GS at its pinned commit, downloaded (four tries) or read from --bank and checked by its
SHA-256, cut to the presets and notes the game's MIDI files play, and written with its licence.

  --bank FILE    a local copy of GeneralUser-GS.sf2 instead of the download
  --assets DIR   the assets folder whose mfx/ and jbox/ hold the music (default: assets/)
  --out DIR      where the bank goes (default: the assets folder's verity/music/)
)";

constexpr const char* kEgfpatchUsage =
    R"(usage: verity-egfpatch GFX_FOLDER UPDATE_FOLDER

Writes a 0.3 release's graphics updates (UPDATE_FOLDER's LLL-IIIII.bmp: library LLL, resource id IIIII; the
release's gfx-update/) into the libraries in GFX_FOLDER (gfxLLL.egf), as the release's own updater did. No program
of the release is run.
)";

// One option: a flag, or one that takes a value (from `choices` when it has any).
struct Option {
    const char* name;
    bool value;
    std::vector<std::string> choices;
};

// NOLINTNEXTLINE(bugprone-exception-escape): only MSVC's noexcept std::map() allocating its sentinel can throw here
struct Given {
    std::map<std::string, std::vector<std::string>> values; // every value, in order
    std::vector<std::string> flags;
    std::vector<std::string> positional;

    bool flag(const std::string& name) const { return std::find(flags.begin(), flags.end(), name) != flags.end(); }
    // The last value given; an empty one counts as not given.
    std::optional<std::string> value(const std::string& name) const
    {
        const auto found = values.find(name);
        if (found == values.end() || found->second.back().empty()) {
            return std::nullopt;
        }
        return found->second.back();
    }
};

[[noreturn]] void Usage(const std::string& why)
{
    throw tools::ExitError(why, 2);
}

// An argument that is a value, not an option: it does not start with '-', or it is "-", a negative number or holds a
// space (an option's name never does).
bool IsValue(const std::string& arg)
{
    static const std::regex negative("-[0-9]+|-[0-9]*\\.[0-9]+");
    return arg.empty() || arg[0] != '-' || arg == "-" || std::regex_match(arg, negative) ||
           arg.find(' ') != std::string::npos;
}

// Whole option names, "--name VALUE" or "--name=VALUE". Returns nullopt for --help.
std::optional<Given> ReadOptions(const std::vector<std::string>& args, const std::vector<Option>& options)
{
    Given given;
    bool optionsEnded = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (optionsEnded || IsValue(arg)) {
            given.positional.push_back(arg);
            continue;
        }
        if (arg == "-h" || arg == "--help") {
            return std::nullopt;
        }
        if (arg == "--") {
            optionsEnded = true;
            continue;
        }
        const std::size_t equals = arg.rfind("--", 0) == 0 ? arg.find('=') : std::string::npos;
        const std::string name = arg.substr(0, equals);
        const auto option =
            std::find_if(options.begin(), options.end(), [&](const Option& o) { return name == o.name; });
        if (option == options.end()) {
            Usage("unrecognized arguments: " + arg);
        }
        if (!option->value) {
            if (equals != std::string::npos) {
                Usage("argument " + name + ": ignored explicit argument '" + arg.substr(equals + 1) + "'");
            }
            given.flags.push_back(name);
            continue;
        }
        std::string value;
        if (equals != std::string::npos) {
            value = arg.substr(equals + 1);
        } else if (i + 1 < args.size() && IsValue(args[i + 1])) {
            value = args[++i];
        } else {
            Usage("argument " + name + ": expected one argument");
        }
        if (!option->choices.empty() &&
            std::find(option->choices.begin(), option->choices.end(), value) == option->choices.end()) {
            std::string choices;
            for (const std::string& choice : option->choices) {
                choices += (choices.empty() ? "" : ", ") + choice;
            }
            std::string message = "argument ";
            message.append(name).append(": invalid choice: '").append(value);
            message.append("' (choose from ").append(choices).append(")");
            Usage(message);
        }
        given.values[name].push_back(value);
    }
    return given;
}

std::optional<std::string> Environment(const char* name)
{
    const tools::Environment env = tools::CurrentEnvironment();
    const auto found = env.find(name);
    if (found == env.end() || found->second.empty()) {
        return std::nullopt;
    }
    return found->second;
}

void Say(const std::string& line)
{
    std::fputs((line + "\n").c_str(), stdout);
    std::fflush(stdout);
}

void Sleep(int seconds)
{
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
}

// A file the tools package keeps beside the programs, else the repository's (the current folder's) copy.
fs::path Beside(const std::string& name, const fs::path& inRepository)
{
    const fs::path packaged = ProgramFolder() / PathFromUtf8(name);
    return Exists(packaged) ? packaged : inRepository / PathFromUtf8(name);
}

int Run(const std::function<int()>& body)
{
    try {
        return body();
    } catch (const AssetError& e) {
        throw tools::ExitError(e.what(), 1);
    }
}

} // namespace

int AssetsTool(const std::vector<std::string>& args, const char* version)
{
    const std::vector<Option> options = {
        {"--from", true, {}},         {"--out", true, {}},
        {"--fonts", true, {}},        {"--text-quality", true, {"nonantialiased", "antialiased", "cleartype"}},
        {"--server", true, {}},       {"--site-server", true, {}},
        {"--fonts-only", false, {}},  {"--manifest-only", false, {}},
        {"--themes-only", false, {}}, {"--map-index", true, {}},
        {"--music-bank", true, {}},   {"--version", true, {"0.0.28", "0.3.29k"}},
        {"--update", true, {}},       {"--overlay", true, {}},
    };
    const std::optional<Given> given = ReadOptions(args, options);
    if (!given) {
        std::printf("verity-assets %s\n%s", version, kAssetsUsage);
        return 0;
    }
    if (!given->positional.empty()) {
        Usage("unrecognized arguments: " + given->positional.front());
    }
    if (given->values.count("--server") != 0 && given->values.count("--site-server") != 0) {
        Usage("argument --site-server: not allowed with argument --server");
    }
    return Run([&] {
        const std::string clientVersion = given->value("--version").value_or("0.0.28");
        std::vector<std::string> updates;
        if (given->values.count("--update") != 0) {
            for (const std::string& update : given->values.at("--update")) {
                if (!update.empty()) {
                    updates.push_back(update);
                }
            }
        }
        if (clientVersion == "0.0.28" && !updates.empty()) {
            throw AssetError("--update is for --version 0.3.29k");
        }
        if (updates.empty()) {
            if (const std::optional<std::string> fromEnvironment = Environment("VERITY_GAME_DATA_03")) {
                updates.push_back(*fromEnvironment);
            }
        }
        const bool fontsOnly = given->flag("--fonts-only");
        const bool manifestOnly = given->flag("--manifest-only");
        const bool themesOnly = given->flag("--themes-only");
        const fs::path repository = fs::current_path();
        std::string startupName = "startup-assets.json";
        fs::path out = repository / "assets";
        if (clientVersion != "0.0.28") {
            if (updates.empty() && !fontsOnly && !manifestOnly && !themesOnly) {
                throw AssetError("--version " + clientVersion +
                                 " needs --update <the 0.3.29K release folder> (or VERITY_GAME_DATA_03)");
            }
            out = repository / ("assets-" + clientVersion);
            // Each version's start-up list is learned from its own client; none yet means no packs.
            startupName = "startup-assets-" + clientVersion + ".json";
        }
        const std::optional<std::string> siteServer = given->value("--site-server");
        if (siteServer) {
            SiteAddress(*siteServer); // a wrong address stops the run before anything is copied
        }
        std::optional<fs::path> source;
        if (const std::optional<std::string> from = given->value("--from")) {
            source = PathFromUtf8(*from);
        } else if (const std::optional<std::string> data = Environment("VERITY_GAME_DATA")) {
            source = PathFromUtf8(*data) / "GameClient" / "src";
        }
        if (!source && !fontsOnly && !manifestOnly && !themesOnly) {
            throw AssetError("pass --from <the 0.0.28 client folder> (or set VERITY_GAME_DATA to a folder laid out "
                             "as the 0.0.28 archive)");
        }
        if (const std::optional<std::string> given_out = given->value("--out")) {
            out = fs::absolute(PathFromUtf8(*given_out));
        }
        std::optional<fs::path> fonts;
        if (const std::optional<std::string> folder = given->value("--fonts")) {
            fonts = PathFromUtf8(*folder);
        } else if (IsFolder(ProgramFolder() / "fonts")) {
            fonts = ProgramFolder() / "fonts"; // the tools package's faces
        }
        LowerOwnPriority();
        std::optional<fs::path> overlay;
        if (const std::optional<std::string> folder = given->value("--overlay")) {
            overlay = PathFromUtf8(*folder);
            if (!IsFolder(*overlay)) {
                throw AssetError("--overlay " + *folder + " is not a folder");
            }
        }
        AssetStep step(out, Say);
        if (const std::optional<std::string> maps = given->value("--map-index")) {
            step.WriteMapIndex(PathFromUtf8(*maps));
        } else if (overlay && IsFolder(*overlay / "maps")) {
            step.WriteMapIndex(*overlay / "maps");
        }
        const fs::path startupList = Beside(startupName, repository / "client" / "tools");
        if (manifestOnly) {
            step.WriteManifest(startupList);
            return 0;
        }
        if (themesOnly) {
            if (clientVersion == "0.0.28") {
                throw AssetError("--themes-only is for --version 0.3.29k");
            }
            step.WriteThemes();
            step.WriteManifest(startupList);
            return 0;
        }
        if (!fontsOnly) {
            step.CopyData(*source);
            if (clientVersion != "0.0.28") {
                for (const std::string& update : updates) {
                    step.ApplyUpdate(PathFromUtf8(update));
                }
                step.WriteThemes();
            }
            if (overlay) {
                step.ApplyOverlay(*overlay);
            }
            BankStep bank;
            bank.assets = out;
            bank.out = out / "verity" / "music";
            if (const std::optional<std::string> local = given->value("--music-bank")) {
                bank.local = PathFromUtf8(*local);
            }
            bank.packagedLicence = ProgramFolder() / PinnedLicence().name;
            bank.wait = Sleep;
            bank.say = Say;
            MakeBank(bank);
        }
        if (fonts) {
            step.CopyFonts(*fonts);
        } else {
            step.DrawFonts(repository / "build" / "client-native-debug" / "verity_fontgen.exe",
                           given->value("--text-quality").value_or("nonantialiased"));
        }
        if (const std::optional<std::string> server = given->value("--server")) {
            const auto [host, port] = LocalAddress(*server);
            step.PointAt(host, port);
        } else if (siteServer) {
            const auto [host, port] = SiteAddress(*siteServer);
            step.PointAt(host, port);
        }
        step.WriteManifest(startupList);
        return 0;
    });
}

int SoundfontTool(const std::vector<std::string>& args, const char* version)
{
    if (args.size() == 1 && args[0] == "--version") {
        std::printf("verity-soundfont %s\n", version);
        return 0;
    }
    const std::optional<Given> given =
        ReadOptions(args, {{"--bank", true, {}}, {"--assets", true, {}}, {"--out", true, {}}});
    if (!given) {
        std::printf("verity-soundfont %s\n%s", version, kSoundfontUsage);
        return 0;
    }
    if (!given->positional.empty()) {
        Usage("unrecognized arguments: " + given->positional.front());
    }
    return Run([&] {
        BankStep bank;
        bank.assets = fs::absolute(PathFromUtf8(given->value("--assets").value_or("assets")));
        bank.out = given->value("--out") ? PathFromUtf8(*given->value("--out")) : bank.assets / "verity" / "music";
        if (const std::optional<std::string> local = given->value("--bank")) {
            bank.local = PathFromUtf8(*local);
        }
        bank.packagedLicence = ProgramFolder() / PinnedLicence().name;
        bank.wait = Sleep;
        bank.say = Say;
        LowerOwnPriority();
        MakeBank(bank);
        return 0;
    });
}

int EgfpatchTool(const std::vector<std::string>& args, const char* version)
{
    if (args.size() == 1 && args[0] == "--version") {
        std::printf("verity-egfpatch %s\n", version);
        return 0;
    }
    const std::optional<Given> given = ReadOptions(args, {});
    if (!given) {
        std::printf("verity-egfpatch %s\n%s", version, kEgfpatchUsage);
        return 0;
    }
    if (given->positional.size() != 2) {
        Usage(given->positional.size() < 2 ? "the GFX_FOLDER and UPDATE_FOLDER are required"
                                           : "unrecognized arguments: " + given->positional[2]);
    }
    return Run([&] {
        const fs::path gfx = PathFromUtf8(given->positional[0]);
        const fs::path update = PathFromUtf8(given->positional[1]);
        for (const fs::path& folder : {gfx, update}) {
            if (!IsFolder(folder)) {
                throw AssetError(Shown(folder) + " is not a folder");
            }
        }
        LowerOwnPriority();
        const auto updates = UpdatesIn(update);
        const std::size_t written = PatchLibraries(gfx, updates);
        Say(std::to_string(written) + " bitmaps written into " + std::to_string(updates.size()) + " libraries");
        return 0;
    });
}

} // namespace verity::tools::assets
