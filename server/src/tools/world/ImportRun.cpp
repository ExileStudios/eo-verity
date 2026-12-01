#include "tools/world/ImportRun.h"

#include "tools/world/Eoserv.h"
#include "tools/world/Files.h"
#include "tools/world/Pubs.h"
#include "tools/world/Quests.h"
#include "tools/world/Reoserv.h"
#include "tools/world/Report.h"
#include "tools/world/ServerPubs.h"

#include "verity/tools/Issues.h"
#include "verity/tools/OwnerOnlyFile.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <map>
#include <memory>
#include <random>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace verity::tools::world {

namespace fs = std::filesystem;

namespace {

bool isFile(const fs::path& path)
{
    std::error_code error;
    return fs::is_regular_file(path, error);
}

bool isFolder(const fs::path& path)
{
    std::error_code error;
    return fs::is_directory(path, error);
}

fs::path absoluteOf(const fs::path& path)
{
    fs::path out = fs::absolute(path).lexically_normal();
    if (!out.has_filename() && out.has_relative_path()) {
        out = out.parent_path();
    }
    return out;
}

bool emptyOrMissing(const fs::path& path)
{
    std::error_code error;
    if (!fs::exists(path, error)) {
        return true;
    }
    return isFolder(path) && fs::directory_iterator(path) == fs::directory_iterator();
}

// Where a dry run writes its scratch copy: --work-dir, else beside --report-file, else beside --to. Never the
// system's temporary folder, so the run writes only where its operator pointed it.
fs::path workFolder(const ImportArgs& args, const fs::path& to)
{
    if (args.workDir) {
        return absoluteOf(*args.workDir);
    }
    if (args.reportFile) {
        return absoluteOf(*args.reportFile).parent_path();
    }
    return to.parent_path();
}

// `path` is `folder` or inside it, as the file system finds them: links and the parts that exist resolved
// (weakly_canonical), the names in the system's own form (wide on Windows, so no code page stands between), and on
// Windows in any case of their letters, as it finds a file: CompareStringOrdinal's case folding, which takes every
// script's letters (Cyrillic too), not only ASCII's.
bool inside(const fs::path& path, const fs::path& folder)
{
    using Text = fs::path::string_type;
    const auto key = [](const fs::path& p) {
        std::error_code error;
        const fs::path real = fs::weakly_canonical(absoluteOf(p), error);
        Text text = (error ? absoluteOf(p) : real).generic_string<fs::path::value_type>();
        while (text.size() > 1 && text.back() == '/') {
            text.pop_back();
        }
        return text;
    };
    const auto same = [](const Text& a, const Text& b) {
#ifdef _WIN32
        return a.size() == b.size() && CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(),
                                                            static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
#else
        return a == b;
#endif
    };
    const Text a = key(path);
    const Text b = key(folder);
    return same(a, b) || (a.size() > b.size() && a[b.size()] == '/' && same(a.substr(0, b.size()), b));
}

// A new folder in `work` for one dry run.
fs::path scratchFolder(const fs::path& work)
{
    std::random_device seed;
    std::mt19937_64 random(seed());
    const char* const letters = "abcdefghijklmnopqrstuvwxyz0123456789_";
    for (;;) {
        std::string name = "verity-worldtool-dry-run-";
        for (int i = 0; i < 8; ++i) {
            name += letters[random() % 37];
        }
        const fs::path folder = work / name;
        if (fs::create_directory(folder)) {
            return folder;
        }
    }
}

template <typename Loaded>
void checkServerPub(std::vector<std::string>& problems, const fs::path& folder, const std::string& name,
                    std::optional<Loaded> (*read)(std::string_view, bool), std::string (*write)(const Loaded&))
{
    const fs::path path = folder / "pub" / name;
    if (!isFile(path)) {
        problems.push_back("pub/" + name + ": missing");
        return;
    }
    const std::string data = ReadBytes(path);
    const std::optional<Loaded> loaded = read(data, false);
    if (!loaded) {
        std::string magic = name.substr(name.size() - 3);
        std::transform(magic.begin(), magic.end(), magic.begin(),
                       [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; });
        problems.push_back("pub/" + name + ": does not start " + magic + "; the original loads nothing from it");
        return;
    }
    if (data.size() > 3 && write(*loaded) != data) {
        problems.push_back("pub/" + name +
                           ": the original reads it differently from how it is laid out (a record "
                           "runs past the end, or bytes follow the last record it reads)");
    }
}

// The site's client pub parts and maps, by the names OverlayFiles gives (pub/..., maps/...), any case.
std::map<std::string, fs::path> siteFiles(const fs::path& site)
{
    std::map<std::string, fs::path> found;
    const fs::path pub = site / "pub";
    for (const PubKind& kind : PubKinds()) {
        for (const fs::path& path : PubPartFiles(kind, pub)) {
            found["pub/" + Lower(Shown(path.filename()))] = path;
        }
    }
    const fs::path maps = site / "maps";
    for (const std::string& name : NamesIn(maps)) {
        if (Lower(name).size() >= 4 && Lower(name).substr(name.size() - 4) == ".emf") {
            found["maps/" + Lower(name)] = maps / PathFromUtf8(name);
        }
    }
    return found;
}

} // namespace

std::vector<std::string> CompareSite(const fs::path& server, const fs::path& site)
{
    std::vector<std::string> problems;
    std::map<std::string, fs::path> wanted;
    for (const auto& [name, path] : OverlayFiles(server)) {
        wanted[Lower(name)] = path;
    }
    const std::map<std::string, fs::path> have = siteFiles(site);
    for (const auto& [name, path] : wanted) {
        const auto there = have.find(name);
        if (there == have.end()) {
            problems.push_back(name +
                               ": the site does not have it; every new browser downloads it from the game server");
            continue;
        }
        if (ReadBytes(path) != ReadBytes(there->second)) {
            problems.push_back(name + ": the site's copy differs from the server's; every new browser downloads it "
                                      "from the game server");
        }
    }
    for (const auto& [name, path] : have) {
        if (wanted.count(name) == 0) {
            problems.push_back(name + ": on the site but not on the server (the client reads it, the server has no "
                                      "such file)");
        }
    }
    return problems;
}

std::vector<std::string> VerifyFolder(const fs::path& folder)
{
    std::vector<std::string> problems = CheckPubParts(folder / "pub");
    checkServerPub<std::vector<Shop>>(problems, folder, kShopsFile, ReadShops, WriteShops);
    checkServerPub<std::vector<Master>>(problems, folder, kMastersFile, ReadMasters, WriteMasters);
    checkServerPub<std::vector<Inn>>(problems, folder, kInnsFile, ReadInns, WriteInns);
    checkServerPub<DropTable>(problems, folder, kDropsFile, ReadDrops, WriteDrops);
    checkServerPub<std::vector<Talk>>(problems, folder, kTalkFile, ReadTalk, WriteTalk);
    const fs::path maps = folder / "maps";
    for (const std::string& name : NamesIn(maps)) {
        const std::string lower = Lower(name);
        if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".emf" &&
            ReadBytes(maps / PathFromUtf8(name)).substr(0, 3) != "EMF") {
            problems.push_back("maps/" + name + ": does not start EMF");
        }
    }
    const fs::path quests = folder / "quests";
    for (const std::string& name : NamesIn(quests)) {
        const std::string lower = Lower(name);
        if (lower.size() < 4 || lower.substr(lower.size() - 4) != ".txt") {
            continue;
        }
        const std::string data = ReadBytes(quests / PathFromUtf8(name));
        if (IsTranslatedQuest(data)) { // the import's own; the base's quests are the operator's
            for (const std::string& problem : OriginalQuestProblems(data)) {
                problems.push_back("quests/" + name + ": " + ShownText(problem));
            }
        }
    }
    const fs::path overlay = folder / kOverlay;
    if (isFolder(overlay)) {
        for (const std::string& problem : CompareSite(folder, overlay)) {
            problems.push_back(std::string(kOverlay) + ": " + problem);
        }
    }
    return problems;
}

int RunImport(const ImportArgs& args, std::ostream& out, std::ostream& err)
{
    const auto stop = [&](int code, const std::string& message) {
        err << "verity-worldtool: " << message << "\nexit " << code << "\n";
        return code;
    };
    const std::string mode = args.check ? "check" : args.dryRun ? "dry-run" : "import";
    Report report("verity-worldtool import", args.version, mode);
    const fs::path to = absoluteOf(args.to);
    report.target.set("path", JsonValue::String(Shown(args.to)));
    if (!isFolder(args.from)) {
        return stop(kExitArguments, "--from " + Shown(args.from) + " is not a folder");
    }
    if (!isFile(args.base / "config" / "server.ini") || !isFolder(args.base / "pub")) {
        return stop(kExitArguments,
                    "--base " + Shown(args.base) + " is not a 0.0.28 GameServer folder (config/server.ini, pub/)");
    }
    // the new folder starts as a copy of the base: inside it, the copy would copy itself
    if (inside(to, args.base)) {
        return stop(kExitArguments, "--to " + Shown(args.to) + " must not be inside --base " + Shown(args.base));
    }
    if (args.writePort && !args.writeConfig) {
        return stop(kExitArguments, "--write-port goes with --write-config");
    }
    if (args.check && args.dryRun) {
        return stop(kExitArguments, "give --check or --dry-run, not both");
    }
    if (args.acceptLoss && args.acceptLossFile) {
        return stop(kExitArguments, "give --accept-loss or --accept-loss-file, not both");
    }
    Acceptance accept = args.acceptLoss ? Acceptance::Every() : Acceptance::Nothing();
    if (args.acceptLossFile) {
        const std::string shown = Shown(*args.acceptLossFile);
        try {
            const std::string text = ReadBytes(*args.acceptLossFile);
            if (!IsUtf8(text)) {
                throw std::invalid_argument("not UTF-8");
            }
            accept = Acceptance::Listed(shown, ReadAcceptedLosses(text, report.Tool()));
        } catch (const std::exception& error) {
            return stop(kExitArguments, "--accept-loss-file " + shown + ": " + error.what());
        }
    }
    const fs::path work = workFolder(args, to);
    if (mode == "dry-run") {
        if (args.workDir && !isFolder(work)) {
            return stop(kExitArguments, "--work-dir " + Shown(*args.workDir) + " is not a folder");
        }
        if (inside(work, to)) {
            return stop(kExitArguments, "the dry run's scratch folder must not be inside --to (--work-dir)");
        }
        if (inside(work, args.base)) {
            return stop(kExitArguments, "the dry run's scratch folder must not be inside --base (--work-dir)");
        }
    }
    if (!emptyOrMissing(to)) {
        return stop(kExitTarget,
                    "--to " + Shown(args.to) + " is not empty; the tool never writes into an existing folder");
    }
    ImportOptions options;
    options.kind = args.source;
    options.source = args.from;
    options.base = args.base;
    options.quests = args.quests;
    options.writeConfig = args.writeConfig;
    options.writePort = args.writePort;
    const std::unique_ptr<EoservImport> world = args.source == "reoserv"
                                                    ? std::make_unique<ReoservImport>(options, report)
                                                    : std::make_unique<EoservImport>(options, report);
    try {
        world->Convert();
    } catch (const SourceError& error) {
        return stop(kExitSource, error.what());
    }
    int code = report.ExitCode(accept);
    // A dry run writes and verifies the whole world whatever its losses: the operator sees verify's result before
    // accepting anything. A real run writes nothing while a loss is not accepted.
    if (report.Errors() == 0 && (mode == "dry-run" || (mode == "import" && code == kExitOk))) {
        const bool existed = isFolder(to);
        std::optional<fs::path> scratch;
        try {
            fs::path target = to;
            if (mode == "dry-run") {
                fs::create_directories(work);
                scratch = scratchFolder(work);
                target = *scratch / "out";
            }
            world->Write(target);
            const std::vector<std::string> problems = VerifyFolder(target);
            for (const std::string& problem : problems) {
                err << "verify: " << problem << "\n";
            }
            if (!problems.empty()) {
                code = kExitRuntime;
            } else if (mode == "dry-run") {
                report.notes.push_back("dry run  written to a scratch folder in " + Shown(work) +
                                       " and checked: verify found 0 problems; the folder is removed");
            } else {
                report.notes.push_back("written  " + Shown(args.to) + "; world map " +
                                       Shown(args.to / "import" / "world-map.json"));
                if (!args.writeConfig) {
                    report.notes.push_back("config   maxmaps and maxquests are written into config/server.ini; the "
                                           "other proposed keys are in import/server.ini.proposed (--write-config "
                                           "writes them)");
                }
                report.notes.push_back("site     assets --overlay " + Shown(args.to / kOverlay) +
                                       " puts the world's client pubs and maps on the site");
            }
        } catch (const std::exception& error) {
            err << "verity-worldtool: " << error.what() << "\n";
            code = kExitRuntime;
        }
        std::error_code ignored;
        if (scratch) {
            fs::remove_all(*scratch, ignored);
        } else if (code != kExitOk) {
            // Never leave a half-written or unverified world: --to goes back to how it was.
            fs::remove_all(to, ignored);
            if (existed) {
                fs::create_directories(to, ignored);
            }
        }
    }
    JsonValue envelope = report.Envelope(accept, code);
    if (args.reportFile) {
        try {
            const fs::path file = absoluteOf(*args.reportFile);
            fs::create_directories(file.parent_path());
            if (isFolder(file)) {
                throw FileError(Shown(file) + ": cannot be written (a folder)");
            }
            WriteOwnerOnlyFile(file, WriteJson(envelope, ReportLayout()) + "\n", false);
        } catch (const std::exception& error) {
            err << "verity-worldtool: the report could not be written to " << Shown(*args.reportFile) << ": "
                << error.what() << "\n";
            code = code == kExitOk ? kExitRuntime : code;
            envelope.set("exit_code", JsonValue::Integer(code));
        }
    }
    if (args.reportJson) {
        out << WriteJson(envelope, ReportLayout()) << "\n";
        err << report.Human(accept, code) << "\n";
    } else {
        out << report.Human(accept, code) << "\n";
    }
    return code;
}

int RunVerify(const VerifyArgs& args, std::ostream& out, std::ostream& err)
{
    const auto finish = [&](int code) {
        out << "exit " << code << "\n";
        return code;
    };
    if (!isFolder(args.server)) {
        err << "verity-worldtool: --server " << Shown(args.server) << " is not a folder\n";
        return finish(kExitArguments);
    }
    std::vector<std::string> problems;
    try {
        problems = VerifyFolder(args.server);
        if (args.site) {
            if (!isFolder(*args.site)) {
                err << "verity-worldtool: --site " << Shown(*args.site) << " is not a folder\n";
                return finish(kExitArguments);
            }
            for (const std::string& problem : CompareSite(args.server, *args.site)) {
                problems.push_back("site: " + problem);
            }
        }
    } catch (const std::exception& error) {
        err << "verity-worldtool: " << error.what() << "\n";
        return finish(kExitRuntime);
    }
    for (const std::string& problem : problems) {
        out << problem << "\n";
    }
    out << "verify: " << problems.size() << " problem(s) in " << Shown(args.server) << "\n";
    return finish(problems.empty() ? kExitOk : kExitRuntime);
}

} // namespace verity::tools::world
