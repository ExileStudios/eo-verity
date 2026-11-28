// The asset tools' tests: a scratch folder, and the synthetic inputs they write (a library, its bitmaps, MIDI notes).
#pragma once

#include "Egf.h"
#include "Files.h"

#include <filesystem>
#include <random>
#include <string>

namespace verity::tools::assets::test {

class Folder {
public:
    Folder()
    {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() / ("verity-assets-test-" + std::to_string(random()));
        std::filesystem::create_directories(path_);
    }
    ~Folder()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    const std::filesystem::path& path() const { return path_; }
    std::filesystem::path write(const std::string& rel, const std::string& data) const
    {
        const std::filesystem::path target = path_ / PathFromUtf8(rel);
        std::filesystem::create_directories(target.parent_path());
        WriteBytes(target, data);
        return target;
    }
    std::string read(const std::string& rel) const { return ReadBytes(path_ / PathFromUtf8(rel)); }
    bool has(const std::string& rel) const { return Exists(path_ / PathFromUtf8(rel)); }

private:
    std::filesystem::path path_;
};

inline std::string Le(std::uint64_t value, int bytes)
{
    std::string out;
    for (int i = 0; i < bytes; ++i) {
        out += static_cast<char>(value >> (8 * i) & 0xFF);
    }
    return out;
}

// A 24-bit bottom-up DIB, its rows padded to four bytes.
inline std::string Dib(int width, int height, int fill)
{
    const int stride = (width * 3 + 3) / 4 * 4;
    return Le(40, 4) + Le(static_cast<std::uint32_t>(width), 4) + Le(static_cast<std::uint32_t>(height), 4) + Le(1, 2) +
           Le(24, 2) + Le(0, 4) + Le(static_cast<std::uint32_t>(stride * height), 4) + std::string(16, '\0') +
           std::string(static_cast<std::size_t>(stride * height), static_cast<char>(fill));
}

// The .bmp file of a DIB: the 14-byte file header, then the DIB.
inline std::string Bmp(const std::string& dib)
{
    return "BM" + Le(14 + dib.size(), 4) + Le(0, 4) + Le(14 + 40, 4) + dib;
}

inline ResourceTree BitmapTree(const std::map<std::uint32_t, std::string>& bitmaps, std::uint32_t language = 1033)
{
    ResourceType type{ResourceKey::Id(kRtBitmap), {}};
    for (const auto& [id, dib] : bitmaps) {
        type.items.push_back({ResourceKey::Id(id), {{ResourceKey::Id(language), dib, 0}}});
    }
    return {type};
}

// A resource-only PE file (as an .egf is) whose one section, .rsrc, holds `tree`, then a .reloc after it.
inline std::string Library(const ResourceTree& tree)
{
    constexpr std::uint32_t sectionAlign = 0x1000;
    constexpr std::uint32_t fileAlign = 0x200;
    constexpr std::uint32_t headers = 0x400;
    const std::string section = BuildResourceSection(tree, sectionAlign);
    const std::uint32_t rawSize = static_cast<std::uint32_t>((section.size() + fileAlign - 1) / fileAlign * fileAlign);
    const std::uint32_t relocRva =
        static_cast<std::uint32_t>((sectionAlign + section.size() + sectionAlign - 1) / sectionAlign * sectionAlign);
    std::string out(headers, '\0');
    out[0] = 'M';
    out[1] = 'Z';
    PutU32(out, 0x3C, 0x40);
    out.replace(0x40, 4, std::string("PE\0\0", 4));
    PutU16(out, 0x44, 0x14C);
    PutU16(out, 0x46, 2);
    PutU16(out, 0x54, 0xE0);
    PutU16(out, 0x56, 0x2102);
    const std::size_t optional = 0x58;
    PutU16(out, optional, 0x10B);
    PutU32(out, optional + 32, sectionAlign);
    PutU32(out, optional + 36, fileAlign);
    PutU32(out, optional + 56, relocRva + sectionAlign);
    PutU32(out, optional + 60, headers);
    PutU32(out, optional + 92, 16);
    PutU32(out, optional + 96 + 16, sectionAlign);
    PutU32(out, optional + 96 + 20, static_cast<std::uint32_t>(section.size()));
    const std::size_t table = optional + 0xE0;
    out.replace(table, 8, std::string(".rsrc\0\0\0", 8));
    PutU32(out, table + 8, static_cast<std::uint32_t>(section.size()));
    PutU32(out, table + 12, sectionAlign);
    PutU32(out, table + 16, rawSize);
    PutU32(out, table + 20, headers);
    PutU32(out, table + 36, 0x40000040);
    out.replace(table + 40, 8, std::string(".reloc\0\0", 8));
    PutU32(out, table + 48, fileAlign);
    PutU32(out, table + 52, relocRva);
    PutU32(out, table + 56, fileAlign);
    PutU32(out, table + 60, headers + rawSize);
    PutU32(out, table + 76, 0x42000040);
    out += section;
    out.resize(headers + rawSize, '\0');
    out += std::string(fileAlign, '\0');
    return out;
}

// The bitmaps of a library by id.
inline std::map<std::uint32_t, std::string> Bitmaps(const std::string& egf)
{
    std::map<std::uint32_t, std::string> out;
    for (const BitmapResource& resource : BitmapResources(egf)) {
        out[resource.id] = egf.substr(resource.offset, resource.size);
    }
    return out;
}

} // namespace verity::tools::assets::test
