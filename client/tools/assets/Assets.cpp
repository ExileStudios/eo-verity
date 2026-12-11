#include "Assets.h"

#include "Compress.h"
#include "Egf.h"
#include "Files.h"
#include "Skin.h"

#include "verity/tools/Fingerprint.h"
#include "verity/tools/Json.h"
#include "verity/tools/Process.h"
#include "verity/tools/Text.h"

#include <verity/net/OfficialHost.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <set>

namespace fs = std::filesystem;

namespace verity::tools::assets {

namespace {

constexpr std::array kDataFolders{"gfx", "sfx", "mfx", "jbox", "data", "pub", "maps", "help", "screen", "config"};
// What a 0.3 release folder adds to the 0.0.28 data, besides its graphics updates.
constexpr std::array kUpdateFolders{"gfx", "data", "sfx"};
constexpr const char* kUpdateBitmaps = "gfx-update";
constexpr const char* kManifestPath = "verity/manifest.json";
// The manifest's id, {"id": the first 16 hex digits of its SHA-256}: a small file an open page reads now and then to
// learn that the site's data has changed (client/web/verity-update.js), where the manifest itself is tens of KB.
constexpr const char* kManifestIdPath = "verity/manifest-id.json";
// The browser never downloads a graphics library itself: each bitmap is compressed on its own (raw deflate) into the
// library's pack, and the index says where each lies, so the page fetches one bitmap with an HTTP Range request, or
// the whole pack.
constexpr const char* kEgfIndexPath = "verity/egf-index.json";
constexpr const char* kPackFolder = "verity/egf";
constexpr const char* kStartupFolder = "verity/startup";
constexpr const char* kMapIndexPath = "verity/map-index.json";
// A map file's tile layers in file order (MapController::LoadMap), each with the graphics library its graphics come
// from (GfxLibrary_*: 3 map tiles, 4 objects, 5 masks, 6 walls, 7 tops, 22 shadows); a graphic's bitmap is its id +
// 100.
const int kMapLayerLibraries[] = {3, 4, 5, 6, 6, 7, 3, 22, 5};
constexpr int kMapTileLibrary = 3;
// Fetched by the platform the first time the game opens them (LoadLibrary, the sound and music loaders); everything
// else is downloaded before main starts.
constexpr std::array kLazyFolders{"gfx/", "sfx/", "mfx/", "jbox/", "verity/music/"};
constexpr std::array kCompressedSuffixes{".br", ".gz"};
constexpr std::size_t kMinCompressBytes = 1024;
constexpr double kMinSaving = 0.10; // a copy that saves less than this is not written

tools::JsonWriting Compact()
{
    tools::JsonWriting writing;
    writing.item = ",";
    writing.key = ":";
    return writing;
}

bool AllDigits(const std::string& text)
{
    return !text.empty() &&
           std::all_of(text.begin(), text.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
}

// The port of HOST:PORT, ASCII digits only; nullopt for anything else or a number past 65535.
std::optional<int> PortOf(const std::string& text)
{
    if (!AllDigits(text)) {
        return std::nullopt;
    }
    const std::size_t first = std::min(text.find_first_not_of('0'), text.size());
    if (text.size() - first > 5) {
        return 65536;
    }
    return first == text.size() ? 0 : std::stoi(text.substr(first));
}

bool EndsWithCompressed(const std::string& name)
{
    return std::any_of(kCompressedSuffixes.begin(), kCompressedSuffixes.end(),
                       [&](const char* suffix) { return name.ends_with(suffix); });
}

// A file and the compressed copies beside it.
void RemoveWithCopies(const fs::path& path)
{
    RemoveFile(path);
    for (const char* suffix : kCompressedSuffixes) {
        RemoveFile(fs::path(path) += suffix);
    }
}

// Every folder and file under `root`, each with its path below it (the folder's own links are not followed). A name
// that starts with a dot (a `.gitkeep` placeholder, a version control folder) is no game file: it is never copied or
// listed in the manifest, whose every file the page fetches, and a web server that refuses dotfiles (a common
// hardening rule) answered 403 for it and stopped the page while it loaded.
void Walk(const fs::path& root, const std::function<void(const fs::path& path, const fs::path& relative)>& file,
          const std::function<void(const fs::path& relative)>& folder)
{
    std::error_code error;
    for (fs::recursive_directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
        if (Utf8(it->path().filename()).starts_with('.')) {
            it.disable_recursion_pending();
            continue;
        }
        const fs::path relative = it->path().lexically_relative(root);
        if (it->is_directory(error) && !it->is_symlink(error)) {
            folder(relative);
        } else if (it->is_regular_file(error)) {
            file(it->path(), relative);
        }
    }
    if (error) {
        throw AssetError(Shown(root) + ": cannot be read (" + error.message() + ")");
    }
}

// Whether `target` is a whole compressed copy of `data`: it decodes, to these very bytes. Its date says nothing (a
// file copied with its source's older date, a copy cut short by a crash).
bool CopyOf(const fs::path& target, const std::string& suffix, std::string_view data)
{
    if (!IsFile(target)) {
        return false;
    }
    const std::string packed = ReadBytes(target);
    const std::optional<std::string> bytes =
        suffix == ".gz" ? Gunzip(packed, data.size()) : Unbrotli(packed, data.size());
    return bytes && *bytes == data;
}

// FILE.br and FILE.gz beside FILE when they save enough; stale or useless copies are removed. `best`: brotli at
// quality 11 with a 16 MiB window (the start-up packs, sent at the start of every first visit), else quality 9.
std::map<std::string, std::size_t> WriteCompressed(const fs::path& path, std::string_view data, bool best)
{
    std::map<std::string, std::size_t> written;
    for (const std::string suffix : kCompressedSuffixes) { // a string, so == below compares the text
        const fs::path target = fs::path(path) += suffix;
        if (data.size() < kMinCompressBytes) {
            RemoveFile(target);
            continue;
        }
        if (CopyOf(target, suffix, data)) {
            std::error_code error;
            written[suffix] = static_cast<std::size_t>(fs::file_size(target, error));
            continue;
        }
        const std::string packed = suffix == ".gz" ? Gzip(data) : best ? Brotli(data, 11, 24) : Brotli(data, 9, 22);
        if (static_cast<double>(packed.size()) > static_cast<double>(data.size()) * (1 - kMinSaving)) {
            RemoveFile(target);
            continue;
        }
        WriteBytes(target, packed);
        written[suffix] = packed.size();
    }
    return written;
}

} // namespace

std::int64_t DecodeNumber(std::string_view bytes)
{
    std::int64_t value = 0;
    std::int64_t scale = 1;
    for (const char c : bytes) {
        const int byte = static_cast<unsigned char>(c);
        if (byte == 254) {
            break;
        }
        value += (byte - 1) * scale;
        scale *= 253;
    }
    return value;
}

std::optional<MapRead> ReadMap(std::string_view data)
{
    if (data.substr(0, 3) != "EMF") {
        return std::nullopt;
    }
    const auto field = [&](std::size_t at, std::size_t width) {
        return at >= data.size() ? 0 : DecodeNumber(data.substr(at, width));
    };
    // A count: a 0 byte decodes below 0, and reads no rows.
    const auto count = [&](std::size_t at) {
        return static_cast<std::size_t>(std::max<std::int64_t>(field(at, 1), 0));
    };
    std::map<int, std::set<std::int64_t>> bitmaps;
    const auto add = [&](int library, std::int64_t graphic) {
        if (graphic > 0) {
            bitmaps[library].insert(graphic + 100);
        }
    };
    add(kMapTileLibrary, field(39, 2)); // the fill tile
    std::size_t at = 46;
    at += 8 * count(at) + 1;                                 // a skipped block
    at += 4 * count(at) + 1;                                 // doors
    at += 12 * count(at) + 1;                                // chests
    for (std::size_t rows = count(at++); rows > 0; --rows) { // tile specs
        at += 2 + 2 * count(at + 1);
    }
    std::set<std::int64_t> warps;
    for (std::size_t rows = count(at++); rows > 0; --rows) {
        std::size_t cells = count(at + 1);
        at += 2;
        for (; cells > 0; --cells) {
            const std::int64_t target = field(at + 1, 2);
            if (target > 0) {
                warps.insert(target);
            }
            at += 8;
        }
    }
    for (const int library : kMapLayerLibraries) {
        for (std::size_t rows = count(at++); rows > 0; --rows) {
            std::size_t cells = count(at + 1);
            at += 2;
            for (; cells > 0; --cells) {
                add(library, field(at + 1, 2));
                at += 3;
            }
        }
    }
    MapRead read;
    read.warps.assign(warps.begin(), warps.end());
    for (const auto& [library, ids] : bitmaps) {
        read.bitmaps[library].assign(ids.begin(), ids.end());
    }
    return read;
}

std::pair<std::string, int> SiteAddress(const std::string& server)
{
    const std::size_t colon = server.rfind(':');
    const std::string host = colon == std::string::npos ? "" : server.substr(0, colon);
    const std::optional<int> port = PortOf(colon == std::string::npos ? server : server.substr(colon + 1));
    // A DNS name (labels of letters, digits and inner hyphens) or a dotted IPv4 address.
    bool good = !host.empty() && host.size() <= 253 && port.has_value();
    for (std::size_t start = 0; good;) {
        const std::size_t dot = std::min(host.find('.', start), host.size());
        const std::string label = host.substr(start, dot - start);
        good = !label.empty() && label.size() <= 63 && std::isalnum(static_cast<unsigned char>(label.front())) != 0 &&
               std::isalnum(static_cast<unsigned char>(label.back())) != 0 &&
               std::all_of(label.begin(), label.end(), [](char c) {
                   return c == '-' ||
                          (static_cast<unsigned char>(c) < 0x80 && std::isalnum(static_cast<unsigned char>(c)) != 0);
               });
        if (dot == host.size()) {
            break;
        }
        start = dot + 1;
    }
    if (!good) {
        throw AssetError("--site-server must be HOST:PORT, HOST a DNS name or an IPv4 address");
    }
    if (*port < 1 || *port > 65535) {
        throw AssetError("--site-server: the port must be 1-65535");
    }
    // The client's own rule (ConnectionGuard.h): any port, 8078 included, but never an official server.
    if (verity::net::IsOfficialHost(host)) {
        throw AssetError("--site-server: " + host + " is an official Endless Online server; name your own server");
    }
    return {host, *port};
}

std::pair<std::string, int> LocalAddress(const std::string& server)
{
    const std::size_t colon = server.rfind(':');
    const std::string host = colon == std::string::npos ? "" : server.substr(0, colon);
    const std::optional<int> port = PortOf(colon == std::string::npos ? server : server.substr(colon + 1));
    if ((host != "127.0.0.1" && host != "localhost") || !port || *port < 1024 || *port > 65535) {
        throw AssetError("--server must be a loopback host and a high port (1024-65535)");
    }
    return {host, *port};
}

std::string PointedAt(std::string_view setupIni, const std::string& host, int port)
{
    std::string out;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = std::min(setupIni.find('\n', start), setupIni.size());
        std::string line(setupIni.substr(start, end - start));
        const std::string ending = line.ends_with('\r') ? "\r" : "";
        if (line.starts_with("Host=")) {
            line = "Host=";
            line += host;
            line += ending;
        } else if (line.starts_with("Port=")) {
            line = "Port=";
            line += std::to_string(port);
            line += ending;
        }
        out += line;
        if (end == setupIni.size()) {
            return out;
        }
        out += '\n';
        start = end + 1;
    }
}

std::optional<std::string> PubKind(const std::string& name)
{
    const std::string lower = tools::Lower(name);
    if (lower.size() != 10 || lower[6] != '.' || !AllDigits(lower.substr(3, 3))) {
        return std::nullopt;
    }
    const std::string prefix = lower.substr(0, 3);
    const std::string kind = lower.substr(7);
    const bool known = (prefix == "dat" && (kind == "eif" || kind == "ecf")) || (prefix == "dtn" && kind == "enf") ||
                       (prefix == "dsl" && kind == "esf");
    return known ? std::optional<std::string>(kind) : std::nullopt;
}

AssetStep::AssetStep(fs::path assets, std::function<void(const std::string&)> say)
    : assets_(std::move(assets)), say_(std::move(say))
{
}

void AssetStep::CopyData(const fs::path& source)
{
    std::size_t copied = 0;
    for (const char* folder : kDataFolders) {
        const fs::path from = source / folder;
        if (!IsFolder(from)) {
            throw AssetError("missing data folder: " + Shown(from));
        }
        const fs::path to = assets_ / folder;
        fs::create_directories(to);
        Walk(
            from,
            [&](const fs::path& origin, const fs::path& relative) {
                const fs::path target = to / relative;
                // a copy carries its source's size and time exactly (CopyWithTime): a source changed under any date,
                // or a copy cut short, differs in one of them
                std::error_code error;
                if (IsFile(target) && fs::file_size(target, error) == fs::file_size(origin, error) &&
                    SameTime(target, origin)) {
                    return;
                }
                CopyWithTime(origin, target);
                ++copied;
            },
            [&](const fs::path& relative) { fs::create_directories(to / relative); });
    }
    say_("data: " + std::to_string(copied) + " files copied into " + Shown(assets_));
}

void AssetStep::ApplyUpdate(const fs::path& update)
{
    if (!IsFolder(update / kUpdateBitmaps)) {
        throw AssetError(std::string("not a 0.3 release folder (no ") + kUpdateBitmaps + "/): " + Shown(update));
    }
    std::size_t copied = 0;
    for (const char* folder : kUpdateFolders) {
        const fs::path from = update / folder;
        if (!IsFolder(from)) {
            continue;
        }
        const fs::path to = assets_ / folder;
        fs::create_directories(to);
        Walk(
            from,
            [&](const fs::path& origin, const fs::path& relative) {
                const std::string name = tools::Lower(Utf8(origin.filename()));
                if (name.ends_with(".exe") || name.ends_with(".dll")) {
                    return; // a program of the release is never copied, and never run
                }
                CopyWithTime(origin, to / relative);
                ++copied;
            },
            [&](const fs::path& relative) { fs::create_directories(to / relative); });
    }
    const std::size_t patched = PatchLibraries(assets_ / "gfx", UpdatesIn(update / kUpdateBitmaps));
    say_("update: " + std::to_string(copied) + " files copied, " + std::to_string(patched) +
         " bitmaps written into the libraries");
}

void AssetStep::WriteThemes()
{
    const std::size_t drawn = WriteSynchro(assets_ / "gfx");
    say_("themes: Synchro (Original, Modern, Mono), " + std::to_string(drawn) + " bitmaps drawn");
}

void AssetStep::ApplyOverlay(const fs::path& overlay)
{
    if (!IsFolder(overlay / "pub") && !IsFolder(overlay / "maps")) {
        throw AssetError("not a client overlay (no pub/ or maps/): " + Shown(overlay));
    }
    std::size_t copied = 0;
    std::size_t removed = 0;
    const std::function<std::optional<std::string>(const std::string&)> isMap = [](const std::string& name) {
        return tools::Lower(name).ends_with(".emf") ? std::optional<std::string>("emf") : std::nullopt;
    };
    for (const auto& [folder, wanted] :
         std::vector<std::pair<std::string, std::function<std::optional<std::string>(const std::string&)>>>{
             {"pub", PubKind}, {"maps", isMap}}) {
        const fs::path from = overlay / folder;
        std::vector<std::string> names;
        std::set<std::string> kinds;
        std::set<std::string> keep;
        if (IsFolder(from)) {
            for (const std::string& name : NamesIn(from)) {
                if (const std::optional<std::string> kind = wanted(name)) {
                    names.push_back(name);
                    kinds.insert(*kind);
                    keep.insert(tools::Lower(name));
                }
            }
        }
        const fs::path to = assets_ / folder;
        fs::create_directories(to);
        for (const std::string& name : NamesIn(to)) {
            const std::optional<std::string> kind = wanted(name);
            // not in the overlay, or another spelling of its name
            if (kind && kinds.count(*kind) != 0 && std::find(names.begin(), names.end(), name) == names.end()) {
                RemoveWithCopies(to / PathFromUtf8(name));
                removed += keep.count(tools::Lower(name)) == 0 ? 1U : 0U;
            }
        }
        for (const std::string& name : names) {
            const fs::path target = to / PathFromUtf8(name);
            RemoveWithCopies(target);
            CopyAsNew(from / PathFromUtf8(name), target);
            ++copied;
        }
    }
    say_("overlay: " + std::to_string(copied) + " files laid over the data, " + std::to_string(removed) + " removed");
}

void AssetStep::CopyFonts(const fs::path& folder)
{
    const std::vector<std::string> names = NamesIn(folder);
    const auto faces =
        std::count_if(names.begin(), names.end(), [](const std::string& n) { return n.ends_with(".eofont"); });
    if (faces == 0) {
        throw AssetError(Shown(folder) + ": no .eofont files");
    }
    const fs::path fonts = assets_ / "verity" / "fonts";
    fs::create_directories(fonts);
    for (const std::string& name : NamesIn(fonts)) {
        if (!EndsWithCompressed(name)) {
            RemoveFile(fonts / PathFromUtf8(name));
        }
    }
    for (const std::string& name : names) {
        if (IsFile(folder / PathFromUtf8(name))) {
            CopyAsNew(folder / PathFromUtf8(name), fonts / PathFromUtf8(name));
        }
    }
    say_("fonts: " + std::to_string(faces) + " faces copied from " + Shown(folder));
}

void AssetStep::DrawFonts(const fs::path& fontgen, const std::string& quality)
{
    if (!IsFile(fontgen)) {
        throw AssetError(Shown(fontgen) +
                         " not found: run `verity-clientdev build native --target verity_fontgen` first");
    }
    tools::RunOptions options;
    options.out = [](std::string_view piece) { std::fwrite(piece.data(), 1, piece.size(), stdout); };
    const int code = tools::RunProcess({Shown(fontgen), Shown(assets_ / "verity" / "fonts"), quality}, options);
    if (code != 0) {
        throw AssetError("verity_fontgen failed with exit code " + std::to_string(code));
    }
}

void AssetStep::PointAt(const std::string& host, int port)
{
    const fs::path path = assets_ / "config" / "setup.ini";
    WriteBytes(path, PointedAt(ReadBytes(path), host, port));
    say_("config/setup.ini: Host=" + host + " Port=" + std::to_string(port));
}

void AssetStep::WriteMapIndex(const fs::path& maps)
{
    if (!IsFolder(maps)) {
        throw AssetError(Shown(maps) + ": not a folder of map files");
    }
    tools::JsonValue index = tools::JsonValue::Object();
    for (const std::string& name : NamesIn(maps)) {
        // NNNNN.emf, any case of the extension; a name that is only ".emf" has none
        const std::size_t dot = name.rfind('.');
        if (dot == std::string::npos || dot == 0 || tools::Lower(name.substr(dot)) != ".emf") {
            continue;
        }
        const std::string stem = name.substr(0, dot);
        if (!AllDigits(stem)) {
            continue;
        }
        const std::optional<MapRead> read = ReadMap(ReadBytes(maps / PathFromUtf8(name)));
        if (!read) {
            continue;
        }
        tools::JsonValue entry = tools::JsonValue::Object();
        tools::JsonValue& warps = entry.set("warps", tools::JsonValue::Array());
        for (const std::int64_t warp : read->warps) {
            warps.push(tools::JsonValue::Integer(warp));
        }
        tools::JsonValue& bitmaps = entry.set("bitmaps", tools::JsonValue::Object());
        for (const auto& [library, ids] : read->bitmaps) {
            tools::JsonValue& list = bitmaps.set(std::to_string(library), tools::JsonValue::Array());
            for (const std::int64_t id : ids) {
                list.push(tools::JsonValue::Integer(id));
            }
        }
        const std::size_t first = std::min(stem.find_first_not_of('0'), stem.size() - 1);
        index.set(stem.substr(first), std::move(entry));
    }
    fs::create_directories(assets_ / "verity");
    WriteBytes(assets_ / kMapIndexPath, tools::WriteJson(index, Compact()));
    say_("map index: " + std::to_string(index.members.size()) + " maps from " + Shown(maps));
}

void AssetStep::WriteManifest(const fs::path& startupList)
{
    // The bitmap packs: verity/egf/gfxNNN.pack per library, and verity/egf-index.json:
    // { "gfx/gfxNNN.egf": { "pack": "verity/egf/gfxNNN.pack", "bitmaps": [id, offset, size, raw size, ...] } }.
    tools::JsonValue index = tools::JsonValue::Object();
    std::set<std::string> packs;
    std::set<std::string> packedLibraries;
    std::map<std::string, std::string> packBytes;
    fs::create_directories(assets_ / kPackFolder);
    std::size_t rawTotal = 0;
    std::size_t packedTotal = 0;
    std::size_t bitmapCount = 0;
    const fs::path gfx = assets_ / "gfx";
    for (const std::string& name : IsFolder(gfx) ? NamesIn(gfx) : std::vector<std::string>{}) {
        if (!tools::Lower(name).ends_with(".egf")) {
            continue;
        }
        const fs::path source = gfx / PathFromUtf8(name);
        const std::string packRel = std::string(kPackFolder) + "/" + name.substr(0, name.rfind('.')) + ".pack";
        const fs::path packPath = assets_ / PathFromUtf8(packRel);
        const std::string data = ReadBytes(source);
        tools::JsonValue flat = tools::JsonValue::Array();
        std::string pack;
        std::vector<BitmapResource> resources;
        try {
            resources = BitmapResources(data);
        } catch (const AssetError& e) {
            throw AssetError(Shown(source) + ": " + e.what());
        }
        for (const BitmapResource& resource : resources) {
            const std::string packed = DeflateRaw(std::string_view(data).substr(resource.offset, resource.size));
            for (const std::size_t value : {std::size_t{resource.id}, pack.size(), packed.size(), resource.size}) {
                flat.push(tools::JsonValue::Integer(static_cast<std::int64_t>(value)));
            }
            pack += packed;
            rawTotal += resource.size;
            ++bitmapCount;
        }
        packedTotal += pack.size();
        // the index above is this library's: the pack must hold these very bytes, whatever its date
        if (!(IsFile(packPath) && ReadBytes(packPath) == pack)) {
            WriteBytes(packPath, pack);
        }
        tools::JsonValue entry = tools::JsonValue::Object();
        entry.set("pack", tools::JsonValue::String(packRel));
        entry.set("bitmaps", std::move(flat));
        index.set("gfx/" + name, std::move(entry));
        packs.insert(packRel);
        packedLibraries.insert("gfx/" + name);
    }
    WriteBytes(assets_ / kEgfIndexPath, tools::WriteJson(index, Compact()));
    say_("egf packs: " + std::to_string(index.members.size()) + " libraries, " + std::to_string(bitmapCount) +
         " bitmaps, " + std::to_string(rawTotal) + " bytes as " + std::to_string(packedTotal));

    // The start-up packs: verity/startup/STAGE.pack for each stage of the learned list (the items' plain bytes), and
    // the manifest's "startup": { STAGE: { "pack": path, "entries": [[path, bitmap id or -1, offset, size], ...] } }.
    tools::JsonValue startup = tools::JsonValue::Object();
    std::set<std::string> startupPacks;
    if (Exists(startupList)) {
        tools::JsonValue list;
        try {
            list = tools::ParseJson(ReadBytes(startupList), tools::JsonReading::Lenient());
        } catch (const tools::JsonError& e) {
            throw AssetError(Shown(startupList) + ": " + e.what());
        }
        const tools::JsonValue* stages = list.find("stages");
        if (stages == nullptr || stages->kind != tools::JsonValue::Kind::Object) {
            throw AssetError(Shown(startupList) + ": no \"stages\"");
        }
        fs::create_directories(assets_ / kStartupFolder);
        for (const auto& [stage, items] : stages->members) {
            if (stage.empty() || stage.find_first_of("/\\") != std::string::npos || stage == "." || stage == "..") {
                throw AssetError(Shown(startupList) + ": the stage \"" + stage + "\" is not a file name");
            }
            std::string data;
            tools::JsonValue entries = tools::JsonValue::Array();
            for (const tools::JsonValue& item : items.items) {
                if (item.items.size() != 2 || item.items[0].kind != tools::JsonValue::Kind::String) {
                    throw AssetError(Shown(startupList) + ": an item that is not [path, bitmap id or null]");
                }
                const std::string& path = item.items[0].text;
                const tools::JsonValue& bitmapId = item.items[1];
                tools::JsonValue entry = tools::JsonValue::Array();
                entry.push(tools::JsonValue::String(path));
                std::string bytes;
                if (bitmapId.kind == tools::JsonValue::Kind::Null) {
                    const fs::path source = assets_ / PathFromUtf8(path);
                    if (!Exists(source)) {
                        continue;
                    }
                    bytes = ReadBytes(source);
                    entry.push(tools::JsonValue::Integer(-1));
                    entry.push(tools::JsonValue::Integer(static_cast<std::int64_t>(data.size())));
                    entry.push(tools::JsonValue::Integer(static_cast<std::int64_t>(bytes.size())));
                } else {
                    const tools::JsonValue* library = index.find(path);
                    if (library == nullptr || bitmapId.kind != tools::JsonValue::Kind::Number) {
                        continue;
                    }
                    const std::vector<tools::JsonValue>& flat = library->find("bitmaps")->items;
                    std::size_t found = flat.size();
                    for (std::size_t i = 0; i < flat.size(); i += 4) {
                        if (static_cast<double>(flat[i].number) == bitmapId.real) {
                            found = i;
                            break;
                        }
                    }
                    if (found == flat.size()) {
                        continue;
                    }
                    const std::string& packRel = library->find("pack")->text;
                    if (packBytes.count(packRel) == 0) {
                        packBytes[packRel] = ReadBytes(assets_ / PathFromUtf8(packRel));
                    }
                    const auto start = static_cast<std::size_t>(flat[found + 1].number);
                    const auto size = static_cast<std::size_t>(flat[found + 2].number);
                    const auto rawSize = static_cast<std::size_t>(flat[found + 3].number);
                    bytes = InflateRaw(std::string_view(packBytes[packRel]).substr(start, size));
                    if (bytes.size() != rawSize) {
                        throw AssetError(packRel + ": bitmap " + flat[found].numberText + " is not its size");
                    }
                    entry.push(bitmapId);
                    entry.push(tools::JsonValue::Integer(static_cast<std::int64_t>(data.size())));
                    entry.push(tools::JsonValue::Integer(static_cast<std::int64_t>(rawSize)));
                }
                data += bytes;
                entries.push(std::move(entry));
            }
            const std::string rel = std::string(kStartupFolder) + "/" + stage + ".pack";
            const fs::path target = assets_ / PathFromUtf8(rel);
            if (!(IsFile(target) && ReadBytes(target) == data)) {
                WriteBytes(target, data);
            }
            say_("startup pack " + stage + ": " + std::to_string(entries.items.size()) + " items, " +
                 std::to_string(data.size()) + " bytes");
            tools::JsonValue stageEntry = tools::JsonValue::Object();
            stageEntry.set("pack", tools::JsonValue::String(rel));
            stageEntry.set("entries", std::move(entries));
            startup.set(stage, std::move(stageEntry));
            startupPacks.insert(rel);
        }
    }

    // The manifest: every file with its size, content hash and whether it is fetched on first use
    // (client/web/verity-loader.js), and the compressed copies a static server sends.
    std::vector<std::pair<std::string, fs::path>> paths;
    Walk(
        assets_,
        [&](const fs::path& path, const fs::path& relative) {
            const std::string rel = Utf8(relative);
            if (rel != kManifestPath && rel != kManifestIdPath && !EndsWithCompressed(rel) &&
                !rel.ends_with(kRecordSuffix)) {
                paths.emplace_back(rel, path);
            }
        },
        [](const fs::path&) {});
    std::sort(paths.begin(), paths.end());
    tools::JsonValue files = tools::JsonValue::Array();
    std::size_t lazyBytes = 0;
    std::map<std::string, std::size_t> totals = {{"raw", 0}, {".br", 0}, {".gz", 0}};
    for (const auto& [rel, path] : paths) {
        const std::string data = ReadBytes(path);
        tools::JsonValue entry = tools::JsonValue::Object();
        entry.set("path", tools::JsonValue::String(rel));
        entry.set("size", tools::JsonValue::Integer(static_cast<std::int64_t>(data.size())));
        entry.set("hash", tools::JsonValue::String(tools::Sha256Hex(data).substr(0, 16)));
        const bool lazy =
            std::any_of(kLazyFolders.begin(), kLazyFolders.end(), [&](const char* f) { return rel.starts_with(f); });
        if (lazy) {
            entry.set("lazy", tools::JsonValue::Bool(true));
            lazyBytes += data.size();
        }
        if (packs.count(rel) != 0 || startupPacks.count(rel) != 0) {
            entry.set("pack", tools::JsonValue::Bool(true)); // fetched by its bitmaps or whole, never a file in /game
        }
        if (rel == kMapIndexPath) {
            entry.set("index", tools::JsonValue::Bool(true)); // read by the page only, when it is in game
        }
        // A packed library is never sent itself (its pack is), and a pack is compressed already.
        const bool sent = packedLibraries.count(rel) == 0 && packs.count(rel) == 0;
        const auto written =
            WriteCompressed(path, sent ? std::string_view(data) : std::string_view(), startupPacks.count(rel) != 0);
        if (packedLibraries.count(rel) == 0) { // what a browser can be sent: everything but the packed libraries
            totals["raw"] += data.size();
            for (const char* suffix : kCompressedSuffixes) {
                const auto found = written.find(suffix);
                totals[suffix] += found == written.end() ? data.size() : found->second;
            }
        }
        files.push(std::move(entry));
    }
    tools::JsonValue manifest = tools::JsonValue::Object();
    manifest.set("files", std::move(files));
    manifest.set("startup", std::move(startup));
    const std::string manifestText = tools::WriteJson(manifest, Compact());
    WriteBytes(assets_ / kManifestPath, manifestText);
    tools::JsonValue manifestId = tools::JsonValue::Object();
    manifestId.set("id", tools::JsonValue::String(tools::Sha256Hex(manifestText).substr(0, 16)));
    WriteBytes(assets_ / kManifestIdPath, tools::WriteJson(manifestId, Compact()));
    say_("manifest: " + std::to_string(paths.size()) + " files, " + std::to_string(lazyBytes) +
         " bytes of them fetched on first use; a browser can be sent " + std::to_string(totals["raw"]) +
         " bytes, as brotli " + std::to_string(totals[".br"]) + ", gzip " + std::to_string(totals[".gz"]));
}

} // namespace verity::tools::assets
