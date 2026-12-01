#include "Egf.h"

#include "Files.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include "verity/tools/Text.h"

namespace fs = std::filesystem;

namespace verity::tools::assets {

namespace {

constexpr std::uint32_t kHigh = 0x80000000U;
constexpr std::uint32_t kLow = 0x7FFFFFFFU;
// The resource table's entry among the optional header's data directories (IMAGE_DIRECTORY_ENTRY_RESOURCE, the third;
// 8 bytes each).
constexpr std::size_t kResourceDirectory = std::size_t{2} * 8;

std::uint64_t Align(std::uint64_t value, std::uint64_t to)
{
    if (to == 0) {
        throw AssetError("not a PE file: an alignment of 0");
    }
    return (value + to - 1) / to * to;
}

struct Section {
    std::uint64_t virtualAddress;
    std::uint64_t size; // the larger of its virtual and raw sizes
    std::uint64_t rawOffset;
    std::uint64_t rawSize;
};

// The headers of a PE file that the resource code reads.
struct Pe {
    std::string_view data;
    std::size_t pe = 0;
    std::uint16_t sections = 0;
    std::size_t optional = 0;
    std::size_t directories = 0;
    std::size_t sectionTable = 0;
    std::uint32_t sectionAlign = 0;
    std::uint32_t fileAlign = 0;
    std::uint32_t headersSize = 0;
    std::vector<Section> table;

    explicit Pe(std::string_view bytes) : data(bytes)
    {
        pe = U32(data, 0x3C, "the PE header");
        if (data.substr(std::min(pe, data.size()), 4) != std::string_view("PE\0\0", 4)) {
            throw AssetError("not a PE file");
        }
        sections = U16(data, pe + 6, "the PE header");
        const std::uint16_t optionalSize = U16(data, pe + 20, "the PE header");
        optional = pe + 24;
        directories = optional + (U16(data, optional, "the optional header") == 0x10B ? 96 : 112);
        sectionTable = optional + optionalSize;
        sectionAlign = U32(data, optional + 32, "the optional header");
        fileAlign = U32(data, optional + 36, "the optional header");
        headersSize = U32(data, optional + 60, "the optional header");
        for (std::size_t index = 0; index < sections; ++index) {
            const std::size_t at = sectionTable + index * 40;
            const std::uint32_t virtualSize = U32(data, at + 8, "the section table");
            const std::uint32_t virtualAddress = U32(data, at + 12, "the section table");
            const std::uint32_t rawSize = U32(data, at + 16, "the section table");
            const std::uint32_t rawOffset = U32(data, at + 20, "the section table");
            table.push_back({virtualAddress, std::max(virtualSize, rawSize), rawOffset, rawSize});
        }
    }

    std::size_t offsetOf(std::uint64_t rva) const
    {
        for (const Section& section : table) {
            if (section.virtualAddress <= rva && rva < section.virtualAddress + section.size) {
                return static_cast<std::size_t>(rva - section.virtualAddress + section.rawOffset);
            }
        }
        throw AssetError("not a PE file: an address in no section");
    }

    std::size_t resourceBase() const
    {
        return offsetOf(U32(data, directories + kResourceDirectory, "the data directories"));
    }
};

struct Entry {
    std::uint32_t key;
    std::uint32_t target;
};

// A resource directory's entries: its named ones, then its numbered ones, as the file lists them.
std::vector<Entry> Entries(std::string_view data, std::size_t directory)
{
    const std::size_t count = std::size_t{U16(data, directory + 12, "a resource directory")} +
                              U16(data, directory + 14, "a resource directory");
    std::vector<Entry> out;
    out.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        out.push_back({U32(data, directory + 16 + index * 8, "a resource directory"),
                       U32(data, directory + 20 + index * 8, "a resource directory")});
    }
    return out;
}

ResourceKey KeyOf(std::string_view data, std::size_t base, std::uint32_t key)
{
    if ((key & kHigh) == 0) {
        return ResourceKey::Id(key);
    }
    const std::size_t at = base + (key & kLow);
    const std::uint16_t length = U16(data, at, "a resource name");
    ResourceKey out;
    out.named = true;
    for (std::size_t i = 0; i < length; ++i) {
        out.name.push_back(static_cast<char16_t>(U16(data, at + 2 + 2 * i, "a resource name")));
    }
    return out;
}

template <class T> T& Slot(std::vector<T>& list, const ResourceKey& key)
{
    const auto found = std::find_if(list.begin(), list.end(), [&](const T& item) { return item.key == key; });
    if (found != list.end()) {
        return *found;
    }
    list.push_back(T{key, {}});
    return list.back();
}

char16_t UpperAscii(char16_t c)
{
    return c >= u'a' && c <= u'z' ? static_cast<char16_t>(c - u'a' + u'A') : c;
}

// A directory's children in the order Windows keeps them: the names first (sorted ignoring ASCII case; equal ones in
// the order they came), then the ids in order.
template <class T> std::vector<const T*> Ordered(const std::vector<T>& list)
{
    std::vector<const T*> names;
    std::vector<const T*> ids;
    for (const T& item : list) {
        (item.key.named ? names : ids).push_back(&item);
    }
    std::stable_sort(names.begin(), names.end(), [](const T* a, const T* b) {
        return std::lexicographical_compare(a->key.name.begin(), a->key.name.end(), b->key.name.begin(),
                                            b->key.name.end(),
                                            [](char16_t x, char16_t y) { return UpperAscii(x) < UpperAscii(y); });
    });
    std::sort(ids.begin(), ids.end(), [](const T* a, const T* b) { return a->key.id < b->key.id; });
    names.insert(names.end(), ids.begin(), ids.end());
    return names;
}

std::uint32_t Narrow(std::uint64_t value)
{
    if (value > 0xFFFFFFFFU) {
        throw AssetError("the library would pass 4 GiB");
    }
    return static_cast<std::uint32_t>(value);
}

} // namespace

std::vector<BitmapResource> BitmapResources(std::string_view egf)
{
    const Pe pe(egf);
    const std::size_t base = pe.resourceBase();
    std::vector<BitmapResource> found;
    for (const Entry& type : Entries(egf, base)) {
        if (type.key != kRtBitmap || (type.target & kHigh) == 0) {
            continue;
        }
        for (const Entry& id : Entries(egf, base + (type.target & kLow))) {
            if ((id.key & kHigh) != 0 || (id.target & kHigh) == 0) {
                continue;
            }
            const std::vector<Entry> languages = Entries(egf, base + (id.target & kLow));
            if (languages.empty()) {
                continue;
            }
            const std::size_t entry = base + languages.front().target;
            const std::size_t offset = pe.offsetOf(U32(egf, entry, "a resource entry"));
            const std::uint32_t size = U32(egf, entry + 4, "a resource entry");
            if (offset > egf.size() || egf.size() - offset < size) {
                throw AssetError("bitmap " + std::to_string(id.key) + " lies past the end of the file");
            }
            found.push_back({id.key, offset, size});
        }
    }
    return found;
}

ResourceTree ReadResources(std::string_view egf)
{
    const Pe pe(egf);
    const std::size_t base = pe.resourceBase();
    ResourceTree tree;
    for (const Entry& type : Entries(egf, base)) {
        if ((type.target & kHigh) == 0) {
            throw AssetError("a resource type that is not a directory");
        }
        ResourceType& typeSlot = Slot(tree, KeyOf(egf, base, type.key));
        for (const Entry& id : Entries(egf, base + (type.target & kLow))) {
            if ((id.target & kHigh) == 0) {
                throw AssetError("a resource that is not a directory");
            }
            ResourceItem& item = Slot(typeSlot.items, KeyOf(egf, base, id.key));
            for (const Entry& language : Entries(egf, base + (id.target & kLow))) {
                const std::size_t entry = base + language.target;
                const std::size_t start = pe.offsetOf(U32(egf, entry, "a resource entry"));
                const std::uint32_t size = U32(egf, entry + 4, "a resource entry");
                if (start > egf.size() || egf.size() - start < size) {
                    throw AssetError("a resource lies past the end of the file");
                }
                item.languages.push_back({KeyOf(egf, base, language.key), std::string(egf.substr(start, size)),
                                          U32(egf, entry + 8, "a resource entry")});
            }
        }
    }
    return tree;
}

std::string BuildResourceSection(const ResourceTree& tree, std::uint32_t sectionRva)
{
    const auto directorySize = [](std::size_t count) { return 16 + 8 * std::uint64_t{count}; };
    const std::vector<const ResourceType*> types = Ordered(tree);
    std::uint64_t size = directorySize(types.size());
    std::vector<std::uint64_t> typeAt;
    for (const ResourceType* type : types) {
        typeAt.push_back(size);
        size += directorySize(type->items.size());
    }
    std::vector<std::vector<const ResourceItem*>> items;
    std::vector<std::vector<std::uint64_t>> itemAt;
    for (const ResourceType* type : types) {
        items.push_back(Ordered(type->items));
        itemAt.emplace_back();
        for (const ResourceItem* item : items.back()) {
            itemAt.back().push_back(size);
            size += directorySize(item->languages.size());
        }
    }
    // The name strings, each once, in the order the directories first name them.
    std::vector<std::pair<std::u16string, std::uint64_t>> names;
    const auto addName = [&](const ResourceKey& key) {
        if (key.named && std::none_of(names.begin(), names.end(), [&](const auto& n) { return n.first == key.name; })) {
            names.emplace_back(key.name, size);
            size += 2 + 2 * std::uint64_t{key.name.size()};
        }
    };
    for (const ResourceType* type : types) {
        addName(type->key);
    }
    for (std::size_t t = 0; t < types.size(); ++t) {
        for (const ResourceItem* item : items[t]) {
            addName(item->key);
        }
    }
    for (std::size_t t = 0; t < types.size(); ++t) {
        for (const ResourceItem* item : items[t]) {
            for (const ResourceLanguage& language : item->languages) {
                addName(language.language);
            }
        }
    }
    const auto nameAt = [&](const ResourceKey& key) {
        return std::find_if(names.begin(), names.end(), [&](const auto& n) { return n.first == key.name; })->second;
    };
    size = Align(size, 4);
    std::vector<std::vector<std::uint64_t>> entryAt;
    for (std::size_t t = 0; t < types.size(); ++t) {
        for (const ResourceItem* item : items[t]) {
            entryAt.emplace_back();
            for (std::size_t i = 0; i < item->languages.size(); ++i) {
                entryAt.back().push_back(size);
                size += 16;
            }
        }
    }
    std::vector<std::vector<std::uint64_t>> dataAt;
    for (std::size_t t = 0; t < types.size(); ++t) {
        for (const ResourceItem* item : items[t]) {
            dataAt.emplace_back();
            for (const ResourceLanguage& language : item->languages) {
                size = Align(size, 8);
                dataAt.back().push_back(size);
                size += language.data.size();
            }
        }
    }
    std::string out(static_cast<std::size_t>(Align(size, 8)), '\0');
    Narrow(sectionRva + out.size());

    for (const auto& [name, at] : names) {
        PutU16(out, static_cast<std::size_t>(at), static_cast<std::uint16_t>(name.size()));
        for (std::size_t i = 0; i < name.size(); ++i) {
            PutU16(out, static_cast<std::size_t>(at + 2 + 2 * i), static_cast<std::uint16_t>(name[i]));
        }
    }
    const auto putDirectory = [&](std::uint64_t at,
                                  const std::vector<std::pair<const ResourceKey*, std::uint64_t>>& children) {
        const auto named = static_cast<std::uint16_t>(
            std::count_if(children.begin(), children.end(), [](const auto& c) { return c.first->named; }));
        const std::size_t base = static_cast<std::size_t>(at);
        PutU16(out, base + 12, named);
        PutU16(out, base + 14, static_cast<std::uint16_t>(children.size() - named));
        for (std::size_t i = 0; i < children.size(); ++i) {
            const ResourceKey& key = *children[i].first;
            PutU32(out, base + 16 + i * 8, key.named ? kHigh | static_cast<std::uint32_t>(nameAt(key)) : key.id);
            PutU32(out, base + 20 + i * 8, static_cast<std::uint32_t>(children[i].second));
        }
    };
    std::vector<std::pair<const ResourceKey*, std::uint64_t>> top;
    top.reserve(types.size());
    for (std::size_t t = 0; t < types.size(); ++t) {
        top.emplace_back(&types[t]->key, kHigh | typeAt[t]);
    }
    putDirectory(0, top);
    std::size_t flat = 0;
    for (std::size_t t = 0; t < types.size(); ++t) {
        std::vector<std::pair<const ResourceKey*, std::uint64_t>> children;
        children.reserve(items[t].size());
        for (std::size_t i = 0; i < items[t].size(); ++i) {
            children.emplace_back(&items[t][i]->key, kHigh | itemAt[t][i]);
        }
        putDirectory(typeAt[t], children);
        for (std::size_t i = 0; i < items[t].size(); ++i, ++flat) {
            const ResourceItem& item = *items[t][i];
            std::vector<std::pair<const ResourceKey*, std::uint64_t>> languages;
            languages.reserve(item.languages.size());
            for (std::size_t l = 0; l < item.languages.size(); ++l) {
                languages.emplace_back(&item.languages[l].language, entryAt[flat][l]);
            }
            putDirectory(itemAt[t][i], languages);
            for (std::size_t l = 0; l < item.languages.size(); ++l) {
                const ResourceLanguage& language = item.languages[l];
                const std::size_t entry = static_cast<std::size_t>(entryAt[flat][l]);
                PutU32(out, entry, Narrow(sectionRva + dataAt[flat][l]));
                PutU32(out, entry + 4, Narrow(language.data.size()));
                PutU32(out, entry + 8, language.codePage);
                out.replace(static_cast<std::size_t>(dataAt[flat][l]), language.data.size(), language.data);
            }
        }
    }
    return out;
}

std::string PatchLibrary(std::string_view egf, const std::map<std::uint32_t, std::string>& bitmaps)
{
    const Pe pe(egf);
    ResourceTree tree = ReadResources(egf);
    ResourceType& bitmapType = Slot(tree, ResourceKey::Id(kRtBitmap));
    for (const auto& [id, dib] : bitmaps) {
        ResourceItem& item = Slot(bitmapType.items, ResourceKey::Id(id));
        if (item.languages.empty()) {
            item.languages.push_back({ResourceKey::Id(0), {}, 0});
        }
        for (ResourceLanguage& language : item.languages) {
            language.data = dib;
        }
    }
    if (pe.sectionTable + (std::size_t{pe.sections} + 1) * 40 > pe.headersSize || pe.sections == 0xFFFF) {
        throw AssetError("no room for another section header");
    }
    if (pe.table.empty()) {
        throw AssetError("not a PE file: no sections");
    }
    std::uint64_t lastRva = 0;
    std::uint64_t fileEnd = 0;
    for (const Section& section : pe.table) {
        lastRva = std::max(lastRva, section.virtualAddress + section.size);
        fileEnd = std::max(fileEnd, section.rawOffset + section.rawSize);
    }
    const std::uint32_t sectionRva = Narrow(Align(lastRva, pe.sectionAlign));
    const std::string section = BuildResourceSection(tree, sectionRva);
    const std::uint64_t rawSize = Align(section.size(), pe.fileAlign);
    const std::uint64_t rawOffset = Align(std::max<std::uint64_t>(fileEnd, egf.size()), pe.fileAlign);
    std::string out(egf);
    out.resize(static_cast<std::size_t>(rawOffset), '\0');
    out += section;
    out.resize(static_cast<std::size_t>(rawOffset + rawSize), '\0');
    const std::size_t header = pe.sectionTable + std::size_t{pe.sections} * 40;
    out.replace(header, 8, std::string(".rsrc2\0\0", 8));
    PutU32(out, header + 8, Narrow(section.size()));
    PutU32(out, header + 12, sectionRva);
    PutU32(out, header + 16, Narrow(rawSize));
    PutU32(out, header + 20, Narrow(rawOffset));
    for (std::size_t at = header + 24; at < header + 36; ++at) {
        out[at] = '\0'; // no relocations, no line numbers
    }
    PutU32(out, header + 36, 0x40000040U); // IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ, as .rsrc is
    PutU16(out, pe.pe + 6, static_cast<std::uint16_t>(pe.sections + 1));
    PutU32(out, pe.optional + 56, Narrow(Align(sectionRva + section.size(), pe.sectionAlign)));
    PutU32(out, pe.directories + kResourceDirectory, sectionRva);
    PutU32(out, pe.directories + kResourceDirectory + 4, Narrow(section.size()));
    return out;
}

std::string DibFromBmp(std::string_view bmp)
{
    if (bmp.size() < 54 || bmp.substr(0, 2) != "BM") {
        throw AssetError("not a BMP file");
    }
    const std::uint64_t pixelsAt = U32(bmp, 10, "the BMP header");
    const std::uint32_t headerSize = U32(bmp, 14, "the BMP header");
    const std::uint16_t bits = U16(bmp, 28, "the BMP header");
    const std::uint32_t compression = U32(bmp, 30, "the BMP header");
    const std::uint64_t colorsUsed = headerSize >= 40 ? U32(bmp, 46, "the BMP header") : 0;
    const std::uint64_t masks = compression == 3 && headerSize == 40 ? 12 : 0;
    const std::uint64_t palette = (colorsUsed != 0 ? colorsUsed : (bits <= 8 ? std::uint64_t{1} << bits : 0)) * 4;
    const std::uint64_t tableEnd = 14 + std::uint64_t{headerSize} + masks + palette;
    if (pixelsAt < tableEnd || pixelsAt > bmp.size()) {
        throw AssetError("BMP pixel offset is inside its header");
    }
    return std::string(bmp.substr(14, static_cast<std::size_t>(tableEnd - 14))) +
           std::string(bmp.substr(static_cast<std::size_t>(pixelsAt)));
}

namespace {

// LLL-IIIII.bmp, ignoring case: library LLL, resource id IIIII.
bool UpdateName(const std::string& name, int& library, std::uint32_t& id)
{
    if (name.size() != 13 || name[3] != '-' || tools::Lower(name.substr(9)) != ".bmp") {
        return false;
    }
    for (std::size_t i = 0; i < 9; ++i) {
        if (i != 3 && std::isdigit(static_cast<unsigned char>(name[i])) == 0) {
            return false;
        }
    }
    library = std::stoi(name.substr(0, 3));
    id = static_cast<std::uint32_t>(std::stoul(name.substr(4, 5)));
    return true;
}

} // namespace

std::map<int, std::map<std::uint32_t, std::string>> UpdatesIn(const fs::path& folder)
{
    std::map<int, std::map<std::uint32_t, std::string>> found;
    for (const std::string& name : NamesIn(folder)) {
        int library = 0;
        std::uint32_t id = 0;
        if (UpdateName(name, library, id)) {
            const fs::path path = folder / PathFromUtf8(name);
            try {
                found[library][id] = DibFromBmp(ReadBytes(path));
            } catch (const AssetError& e) {
                throw AssetError(Shown(path) + ": " + e.what());
            }
        }
    }
    return found;
}

std::size_t PatchLibraries(const fs::path& gfx, const std::map<int, std::map<std::uint32_t, std::string>>& updates)
{
    std::size_t patched = 0;
    for (const auto& [library, bitmaps] : updates) {
        char name[16];
        std::snprintf(name, sizeof name, "gfx%03d.egf", library);
        const fs::path path = gfx / name;
        if (!Exists(path)) {
            throw AssetError(std::string("the update writes into ") + name + ", which --from does not have");
        }
        try {
            WriteBytes(path, PatchLibrary(ReadBytes(path), bitmaps));
        } catch (const AssetError& e) {
            throw AssetError(Shown(path) + ": " + e.what());
        }
        patched += bitmaps.size();
    }
    return patched;
}

} // namespace verity::tools::assets
