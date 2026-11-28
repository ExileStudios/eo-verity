// The graphics libraries: an .egf is a resource-only PE file of RT_BITMAPs. Reading where each bitmap lies (the page's
// bitmap packs), and the 0.3 releases' graphics updates written into a library as each release's updater did
// (verity-egfpatch): the release's gfx-update/ folder holds the bitmaps it changes or adds as LLL-IIIII.bmp (library
// LLL, resource id IIIII). Every resource of the library is read, the bitmaps replaced or added (a .bmp file's DIB: the
// file without its 14-byte header), and the resource tree written into a new last section that the resource directory
// then points at. The old resource section stays in the file, unused, so no other section moves.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace verity::tools::assets {

constexpr std::uint32_t kRtBitmap = 2;

// A bitmap resource of a library: its id and where its bytes lie in the file.
struct BitmapResource {
    std::uint32_t id;
    std::size_t offset;
    std::size_t size;
};

// The library's RT_BITMAP resources with numbered ids, the first language of each, in the resource directory's
// order, as FindResource picks them (platform/src/res/PeResources.cpp reads the same directory).
std::vector<BitmapResource> BitmapResources(std::string_view egf);

// A resource directory's key: a number, or a name (UTF-16, as the file holds it: a Delphi DLL's PACKAGEINFO, DVCLAL).
struct ResourceKey {
    bool named = false;
    std::uint32_t id = 0;
    std::u16string name;

    static ResourceKey Id(std::uint32_t id) { return {false, id, {}}; }
    bool operator==(const ResourceKey& other) const
    {
        return named == other.named && (named ? name == other.name : id == other.id);
    }
};

struct ResourceLanguage {
    ResourceKey language;
    std::string data;
    std::uint32_t codePage = 0;
};
struct ResourceItem {
    ResourceKey key;
    std::vector<ResourceLanguage> languages;
};
struct ResourceType {
    ResourceKey key;
    std::vector<ResourceItem> items;
};
// Every resource of a library: type -> id -> languages, in the order the file lists them (a key listed twice is one).
using ResourceTree = std::vector<ResourceType>;

ResourceTree ReadResources(std::string_view egf);

// A resource section for `tree` at `sectionRva`: the three directory levels (each with its names first, sorted
// ignoring ASCII case, then its ids in order), the name strings, the data entries, then the data, each aligned to 8.
std::string BuildResourceSection(const ResourceTree& tree, std::uint32_t sectionRva);

// The library with each bitmap of `bitmaps` (resource id -> DIB) replacing the one with that id (every language of
// it) or added (language 0).
std::string PatchLibrary(std::string_view egf, const std::map<std::uint32_t, std::string>& bitmaps);

// The DIB of a .bmp file (what a RT_BITMAP resource holds): the info header, its masks or palette, the pixels.
std::string DibFromBmp(std::string_view bmp);

// The bitmaps of a gfx-update folder (LLL-IIIII.bmp, any case) by library and resource id.
std::map<int, std::map<std::uint32_t, std::string>> UpdatesIn(const std::filesystem::path& folder);

// The bitmaps of `updates` written into `gfx`'s libraries (gfxLLL.egf); returns how many. A library the update names
// that `gfx` lacks throws AssetError.
std::size_t PatchLibraries(const std::filesystem::path& gfx,
                           const std::map<int, std::map<std::uint32_t, std::string>>& updates);

} // namespace verity::tools::assets
