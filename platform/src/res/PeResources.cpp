#include <verity/res/PeResources.h>

#include <algorithm>

namespace verity::res {

namespace {

// PE/COFF layout constants (Microsoft PE format specification).
constexpr std::size_t kDosHeaderSize = 64;
constexpr std::uint16_t kDosMagic = 0x5A4D; // "MZ"
constexpr std::size_t kPeOffsetField = 0x3C;
constexpr std::uint32_t kPeSignature = 0x00004550; // "PE\0\0"
constexpr std::size_t kCoffHeaderSize = 20;
constexpr std::size_t kNumberOfSectionsField = 2;
constexpr std::size_t kSizeOfOptionalHeaderField = 16;
constexpr std::uint16_t kPe32Magic = 0x10B;
constexpr std::uint16_t kPe32PlusMagic = 0x20B;
constexpr std::size_t kPe32DataDirectories = 96;
constexpr std::size_t kPe32PlusDataDirectories = 112;
constexpr std::size_t kResourceDirectoryIndex = 2;
constexpr std::size_t kDataDirectoryEntrySize = 8;
constexpr std::size_t kSectionHeaderSize = 40;
constexpr std::size_t kSectionVirtualSize = 8;
constexpr std::size_t kSectionVirtualAddress = 12;
constexpr std::size_t kSectionRawSize = 16;
constexpr std::size_t kSectionRawOffset = 20;
constexpr std::size_t kResourceDirectoryHeaderSize = 16;
constexpr std::size_t kNamedEntriesField = 12;
constexpr std::size_t kIdEntriesField = 14;
constexpr std::size_t kResourceDirectoryEntrySize = 8;
constexpr std::uint32_t kHighBit = 0x80000000U;
constexpr std::size_t kDataEntrySize = 16;
constexpr int kLanguageLevel = 2;
constexpr int kMaxLevel = 3;
constexpr int kBitsPerByte = 8;

std::uint16_t Read16(const std::vector<std::uint8_t>& bytes, std::size_t offset)
{
    return static_cast<std::uint16_t>(bytes[offset] | (bytes[offset + 1] << kBitsPerByte));
}

std::uint32_t Read32(const std::vector<std::uint8_t>& bytes, std::size_t offset)
{
    return static_cast<std::uint32_t>(bytes[offset]) | (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

} // namespace

const char* DescribePeError(PeError error)
{
    switch (error) {
    case PeError::None:
        return "ok";
    case PeError::TooSmall:
        return "file too small for a PE image";
    case PeError::NoDosHeader:
        return "no MZ header";
    case PeError::NoPeHeader:
        return "no PE header";
    case PeError::UnsupportedOptionalHeader:
        return "unsupported optional header";
    case PeError::NoResourceSection:
        return "no resource directory";
    case PeError::CorruptResourceDirectory:
        return "corrupt resource directory";
    }
    return "unknown error";
}

PeResources::PeResources(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes))
{
    error_ = Parse();
}

bool PeResources::RvaToOffset(std::uint32_t rva, std::uint32_t size, std::size_t& offset) const
{
    for (const Section& section : sections_) {
        const std::uint32_t extent = std::max(section.virtual_size, section.raw_size);
        if (rva >= section.virtual_address && rva - section.virtual_address < extent) {
            const std::size_t candidate = section.raw_offset + (rva - section.virtual_address);
            if (candidate + size > bytes_.size())
                return false;
            offset = candidate;
            return true;
        }
    }
    return false;
}

PeError PeResources::Parse()
{
    if (bytes_.size() < kDosHeaderSize)
        return PeError::TooSmall;
    if (Read16(bytes_, 0) != kDosMagic)
        return PeError::NoDosHeader;
    const std::size_t pe = Read32(bytes_, kPeOffsetField);
    if (pe + 4 + kCoffHeaderSize > bytes_.size() || Read32(bytes_, pe) != kPeSignature)
        return PeError::NoPeHeader;
    const std::size_t coff = pe + 4;
    const std::uint16_t section_count = Read16(bytes_, coff + kNumberOfSectionsField);
    const std::uint16_t optional_size = Read16(bytes_, coff + kSizeOfOptionalHeaderField);
    const std::size_t optional = coff + kCoffHeaderSize;
    if (optional + optional_size > bytes_.size() || optional_size < 2)
        return PeError::UnsupportedOptionalHeader;
    const std::uint16_t magic = Read16(bytes_, optional);
    std::size_t directories = 0;
    if (magic == kPe32Magic)
        directories = optional + kPe32DataDirectories;
    else if (magic == kPe32PlusMagic)
        directories = optional + kPe32PlusDataDirectories;
    else
        return PeError::UnsupportedOptionalHeader;
    const std::size_t resource_entry = directories + kResourceDirectoryIndex * kDataDirectoryEntrySize;
    if (resource_entry + kDataDirectoryEntrySize > optional + optional_size)
        return PeError::NoResourceSection;
    resource_rva_ = Read32(bytes_, resource_entry);
    const std::uint32_t resource_size = Read32(bytes_, resource_entry + 4);
    const std::size_t section_table = optional + optional_size;
    if (section_table + static_cast<std::size_t>(section_count) * kSectionHeaderSize > bytes_.size())
        return PeError::NoPeHeader;
    for (std::uint16_t i = 0; i < section_count; ++i) {
        const std::size_t header = section_table + static_cast<std::size_t>(i) * kSectionHeaderSize;
        sections_.push_back({Read32(bytes_, header + kSectionVirtualAddress),
                             Read32(bytes_, header + kSectionVirtualSize), Read32(bytes_, header + kSectionRawOffset),
                             Read32(bytes_, header + kSectionRawSize)});
    }
    if (resource_rva_ == 0 || resource_size == 0 ||
        !RvaToOffset(resource_rva_, kResourceDirectoryHeaderSize, resource_offset_))
        return PeError::NoResourceSection;
    resource_size_ = std::min<std::size_t>(resource_size, bytes_.size() - resource_offset_);
    return ReadDirectory(0, 0, 0, 0);
}

PeError PeResources::ReadDirectory(std::uint32_t directory_offset, int level, std::uint16_t type, std::uint16_t id)
{
    if (level >= kMaxLevel || directory_offset + kResourceDirectoryHeaderSize > resource_size_)
        return PeError::CorruptResourceDirectory;
    const std::size_t base = resource_offset_ + directory_offset;
    const std::size_t named = Read16(bytes_, base + kNamedEntriesField);
    const std::size_t ids = Read16(bytes_, base + kIdEntriesField);
    const std::size_t first = base + kResourceDirectoryHeaderSize;
    if (directory_offset + kResourceDirectoryHeaderSize + (named + ids) * kResourceDirectoryEntrySize > resource_size_)
        return PeError::CorruptResourceDirectory;
    // Named entries come first; integer-id entries follow. Only integer ids are looked up by the game.
    for (std::size_t i = named; i < named + ids; ++i) {
        const std::size_t entry = first + i * kResourceDirectoryEntrySize;
        const std::uint32_t name = Read32(bytes_, entry);
        const std::uint32_t target = Read32(bytes_, entry + 4);
        const auto key = static_cast<std::uint16_t>(name & 0xFFFFU);
        const bool is_directory = (target & kHighBit) != 0;
        const std::uint32_t offset = target & ~kHighBit;
        if (level < kLanguageLevel) {
            if (!is_directory)
                return PeError::CorruptResourceDirectory;
            const PeError error = ReadDirectory(offset, level + 1, level == 0 ? key : type, level == 1 ? key : id);
            if (error != PeError::None)
                return error;
        } else {
            if (is_directory || offset + kDataEntrySize > resource_size_)
                return PeError::CorruptResourceDirectory;
            const std::size_t data_entry = resource_offset_ + offset;
            entries_.push_back({type, id, Read32(bytes_, data_entry), Read32(bytes_, data_entry + 4)});
            break; // the first language is the one FindResource returns for a neutral lookup
        }
    }
    return PeError::None;
}

std::span<const std::uint8_t> PeResources::Find(std::uint16_t type, std::uint16_t id) const
{
    for (const Entry& entry : entries_) {
        if (entry.type == type && entry.id == id) {
            std::size_t offset = 0;
            if (!RvaToOffset(entry.data_rva, entry.size, offset))
                return {};
            return {bytes_.data() + offset, entry.size};
        }
    }
    return {};
}

std::vector<std::uint16_t> PeResources::Ids(std::uint16_t type) const
{
    std::vector<std::uint16_t> result;
    for (const Entry& entry : entries_)
        if (entry.type == type)
            result.push_back(entry.id);
    std::sort(result.begin(), result.end());
    return result;
}

} // namespace verity::res
