// Reads the resources of a PE file (an .egf graphics library) without loading it as code.
//
// The original opens each gfx/gfxNNN.egf with LoadLibraryA and pulls pictures out with
// TBitmap::LoadFromResourceID(library, id), i.e. FindResource(library, MAKEINTRESOURCE(id), RT_BITMAP). This class
// does the same lookups on the file's bytes: it walks the resource directory (type -> name/id -> language) of the
// .rsrc section and returns the raw resource data, for RT_BITMAP a packed DIB (BITMAPINFOHEADER, colour table,
// pixels) exactly as LoadResource would.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace verity::res {

inline constexpr std::uint16_t kResourceTypeBitmap = 2; // RT_BITMAP

enum class PeError {
    None,
    TooSmall,
    NoDosHeader,
    NoPeHeader,
    UnsupportedOptionalHeader,
    NoResourceSection,
    CorruptResourceDirectory,
};

const char* DescribePeError(PeError error);

class PeResources {
public:
    // Parses the image held in bytes (kept by the object). error() tells whether it worked.
    explicit PeResources(std::vector<std::uint8_t> bytes);

    PeError error() const { return error_; }

    // The data of the first language entry of resource (type, id), or an empty span when there is none. Matches
    // FindResource + LoadResource for integer ids.
    std::span<const std::uint8_t> Find(std::uint16_t type, std::uint16_t id) const;

    // Every integer id present for the type, ascending (for tests and the asset check).
    std::vector<std::uint16_t> Ids(std::uint16_t type) const;

private:
    struct Entry {
        std::uint16_t type;
        std::uint16_t id;
        std::uint32_t data_rva;
        std::uint32_t size;
    };

    PeError Parse();
    PeError ReadDirectory(std::uint32_t directory_offset, int level, std::uint16_t type, std::uint16_t id);
    bool RvaToOffset(std::uint32_t rva, std::uint32_t size, std::size_t& offset) const;

    std::vector<std::uint8_t> bytes_;
    struct Section {
        std::uint32_t virtual_address;
        std::uint32_t virtual_size;
        std::uint32_t raw_offset;
        std::uint32_t raw_size;
    };
    std::vector<Section> sections_;
    std::uint32_t resource_rva_ = 0;
    std::size_t resource_offset_ = 0;
    std::size_t resource_size_ = 0;
    std::vector<Entry> entries_;
    PeError error_ = PeError::None;
};

} // namespace verity::res
