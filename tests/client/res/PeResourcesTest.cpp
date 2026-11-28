#include <verity/res/PeResources.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

using verity::res::kResourceTypeBitmap;
using verity::res::PeError;
using verity::res::PeResources;

namespace {

// Builds a minimal PE32 image with one .rsrc section holding RT_BITMAP resources {id -> payload}, laid out as a
// linker would: root directory (types) -> per-type directory (ids) -> per-id directory (one language) -> data entry.
class PeBuilder {
public:
    void Add(std::uint16_t id, std::vector<std::uint8_t> data) { resources_.push_back({id, std::move(data)}); }

    std::vector<std::uint8_t> Build(std::uint32_t section_rva = 0x3000, std::uint32_t raw_offset = 0x400) const
    {
        std::vector<std::uint8_t> rsrc;
        const std::size_t count = resources_.size();
        // Offsets inside .rsrc.
        const std::uint32_t root = 0;
        const std::uint32_t type_dir = 16 + 8;
        const std::uint32_t lang_dirs = type_dir + 16 + static_cast<std::uint32_t>(count) * 8;
        const std::uint32_t data_entries = lang_dirs + static_cast<std::uint32_t>(count) * (16 + 8);
        std::uint32_t payload = data_entries + static_cast<std::uint32_t>(count) * 16;
        rsrc.resize(payload);
        Directory(rsrc, root, 1);
        Put32(rsrc, root + 16, kResourceTypeBitmap);
        Put32(rsrc, root + 20, 0x80000000U | type_dir);
        Directory(rsrc, type_dir, static_cast<std::uint16_t>(count));
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint32_t lang_dir = lang_dirs + static_cast<std::uint32_t>(i) * 24;
            Put32(rsrc, type_dir + 16 + static_cast<std::uint32_t>(i) * 8, resources_[i].id);
            Put32(rsrc, type_dir + 20 + static_cast<std::uint32_t>(i) * 8, 0x80000000U | lang_dir);
            Directory(rsrc, lang_dir, 1);
            const std::uint32_t data_entry = data_entries + static_cast<std::uint32_t>(i) * 16;
            Put32(rsrc, lang_dir + 16, 0x0409);
            Put32(rsrc, lang_dir + 20, data_entry);
            Put32(rsrc, data_entry, section_rva + payload);
            Put32(rsrc, data_entry + 4, static_cast<std::uint32_t>(resources_[i].data.size()));
            rsrc.insert(rsrc.end(), resources_[i].data.begin(), resources_[i].data.end());
            payload = static_cast<std::uint32_t>(rsrc.size());
        }

        std::vector<std::uint8_t> image(raw_offset, 0);
        image[0] = 'M';
        image[1] = 'Z';
        const std::uint32_t pe = 0x80;
        Put32(image, 0x3C, pe);
        Put32(image, pe, 0x00004550);
        const std::uint32_t coff = pe + 4;
        Put16(image, coff + 2, 1);    // one section
        Put16(image, coff + 16, 224); // PE32 optional header size
        const std::uint32_t optional = coff + 20;
        Put16(image, optional, 0x10B);
        Put32(image, optional + 96 + 2 * 8, section_rva);
        Put32(image, optional + 96 + 2 * 8 + 4, static_cast<std::uint32_t>(rsrc.size()));
        const std::uint32_t section = optional + 224;
        image[section] = '.';
        Put32(image, section + 8, static_cast<std::uint32_t>(rsrc.size()));
        Put32(image, section + 12, section_rva);
        Put32(image, section + 16, static_cast<std::uint32_t>(rsrc.size()));
        Put32(image, section + 20, raw_offset);
        image.insert(image.end(), rsrc.begin(), rsrc.end());
        return image;
    }

private:
    struct Resource {
        std::uint16_t id;
        std::vector<std::uint8_t> data;
    };

    static void Put16(std::vector<std::uint8_t>& b, std::size_t at, std::uint16_t v)
    {
        b[at] = static_cast<std::uint8_t>(v);
        b[at + 1] = static_cast<std::uint8_t>(v >> 8);
    }
    static void Put32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v)
    {
        for (int i = 0; i < 4; ++i)
            b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
    }
    static void Directory(std::vector<std::uint8_t>& b, std::uint32_t at, std::uint16_t id_entries)
    {
        Put16(b, at + 14, id_entries);
    }

    std::vector<Resource> resources_;
};

} // namespace

TEST_CASE("finds RT_BITMAP resources by integer id")
{
    PeBuilder builder;
    builder.Add(101, {1, 2, 3});
    builder.Add(205, {9, 8, 7, 6});
    PeResources resources(builder.Build());
    REQUIRE(resources.error() == PeError::None);
    const auto first = resources.Find(kResourceTypeBitmap, 101);
    REQUIRE(first.size() == 3);
    CHECK(first[0] == 1);
    CHECK(first[2] == 3);
    const auto second = resources.Find(kResourceTypeBitmap, 205);
    REQUIRE(second.size() == 4);
    CHECK(second[3] == 6);
    CHECK(resources.Find(kResourceTypeBitmap, 102).empty());
    CHECK(resources.Find(3, 101).empty());
    CHECK(resources.Ids(kResourceTypeBitmap) == std::vector<std::uint16_t>{101, 205});
}

TEST_CASE("rejects files that are not PE images")
{
    CHECK(PeResources({}).error() == PeError::TooSmall);
    CHECK(PeResources(std::vector<std::uint8_t>(64, 0)).error() == PeError::NoDosHeader);
    std::vector<std::uint8_t> mz(256, 0);
    mz[0] = 'M';
    mz[1] = 'Z';
    mz[0x3C] = 0x80;
    CHECK(PeResources(mz).error() == PeError::NoPeHeader);
}

TEST_CASE("a truncated resource section is reported, not read past")
{
    PeBuilder builder;
    builder.Add(1, std::vector<std::uint8_t>(32, 0xAB));
    std::vector<std::uint8_t> image = builder.Build();
    image.resize(image.size() - 40);
    PeResources resources(std::move(image));
    CHECK(resources.Find(kResourceTypeBitmap, 1).empty());
}
