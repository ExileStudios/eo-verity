// The asset step (verity-assets): the user's own 0.0.28 data and the fonts into the folder a site serves as assets/
// beside index.html, with the manifest, the bitmap packs, the start-up packs and the compressed copies the page reads
// (docs/client/ARCHITECTURE.md, asset loading). AssetsTool (Cli.h) is its command line; these are its pieces.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace verity::tools::assets {

// The original's number encoding (Classvalues.h DEFINE_DECODE_NUMBER): low byte first, each byte less 1 a digit in
// base 253, a byte of 254 ends the number.
std::int64_t DecodeNumber(std::string_view bytes);

// The maps a map file's warps lead to and its bitmaps by library, as MapController::LoadMap reads the file; nullopt
// when it is no map file. Past the file's end every field reads as 0.
struct MapRead {
    std::vector<std::int64_t> warps;
    std::map<int, std::vector<std::int64_t>> bitmaps;
};
std::optional<MapRead> ReadMap(std::string_view data);

// A site's server address (--site-server): HOST a DNS name or a dotted IPv4 address but never an official server
// (verity/net/OfficialHost.h), PORT 1-65535, 8078 included (the client's rule, ConnectionGuard.h). Throws
// AssetError.
std::pair<std::string, int> SiteAddress(const std::string& server);
// The local server (--server): 127.0.0.1 or localhost, a port 1024-65535 (8078 included). Throws AssetError.
std::pair<std::string, int> LocalAddress(const std::string& server);
// config/setup.ini with only its Host= and Port= lines changed, each keeping its line ending.
std::string PointedAt(std::string_view setupIni, const std::string& host, int port);

// A client pub's part (dat001.eif, dtn001.enf, dsl001.esf, dat001.ecf and their later parts, any case): its kind
// ("eif", "enf", "esf", "ecf"), or nullopt.
std::optional<std::string> PubKind(const std::string& name);

// The whole step on one assets folder. Every piece writes under `assets`, and says what it did through `say`.
class AssetStep {
public:
    AssetStep(std::filesystem::path assets, std::function<void(const std::string&)> say);

    const std::filesystem::path& assets() const { return assets_; }

    // The data folders copied from `source`; a file already there with the same size and a time no older is kept.
    void CopyData(const std::filesystem::path& source);
    // A 0.3 release folder over the copied 0.0.28 data: its gfx/, data/ and sfx/ files (no program) copied in, then
    // its gfx-update/ bitmaps written into the copied libraries. Nothing in it is run.
    void ApplyUpdate(const std::filesystem::path& update);
    // 0.3.29K's interface themes made here from its own libraries (Skin.h: Synchro) into gfx/themes/.
    void WriteThemes();
    // A world's client pubs and maps over the copied data (the world tool's client-overlay/): a pub kind the overlay
    // has keeps only the overlay's parts, maps/ only its maps.
    void ApplyOverlay(const std::filesystem::path& overlay);
    // The faces in `folder` (.eofont files and their licences) in place of verity/fonts/'s.
    void CopyFonts(const std::filesystem::path& folder);
    // The faces drawn by verity_fontgen through GDI on this machine (the repository, on Windows).
    void DrawFonts(const std::filesystem::path& fontgen, const std::string& quality);
    // config/setup.ini's Host= and Port=.
    void PointAt(const std::string& host, int port);
    // verity/map-index.json from the map files in `maps`.
    void WriteMapIndex(const std::filesystem::path& maps);
    // verity/manifest.json, the bitmap packs and their index, the start-up packs of `startupList` (when it exists)
    // and every compressed copy.
    void WriteManifest(const std::filesystem::path& startupList);

private:
    std::filesystem::path assets_;
    std::function<void(const std::string&)> say_;
};

} // namespace verity::tools::assets
