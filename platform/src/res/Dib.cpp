#include <verity/res/Dib.h>

#include <cstring>
#include <optional>

namespace verity::res {

namespace {

constexpr std::size_t kInfoHeaderSize = 40; // BITMAPINFOHEADER
constexpr std::size_t kFileHeaderSize = 14; // BITMAPFILEHEADER
constexpr std::size_t kFilePixelOffsetField = 10;
constexpr std::uint16_t kBmpMagic = 0x4D42; // "BM"
constexpr std::uint32_t kBiRgb = 0;
constexpr std::uint32_t kBiBitfields = 3;
constexpr std::uint32_t kRed555 = 0x7C00U;
constexpr std::uint32_t kGreen555 = 0x03E0U;
constexpr std::uint32_t kBlue555 = 0x001FU;
constexpr std::uint32_t kRed888 = 0x00FF0000U;
constexpr std::uint32_t kGreen888 = 0x0000FF00U;
constexpr std::uint32_t kBlue888 = 0x000000FFU;
constexpr int kBitsPerByte = 8;
constexpr int kRowAlignmentBits = 32;
constexpr int kRowAlignmentBytes = 4;
constexpr std::size_t kMaskBytes = 12;
constexpr std::size_t kColorTableEntryBytes = 4;

std::uint32_t Read32(std::span<const std::uint8_t> d, std::size_t at)
{
    return static_cast<std::uint32_t>(d[at]) | (static_cast<std::uint32_t>(d[at + 1]) << 8) |
           (static_cast<std::uint32_t>(d[at + 2]) << 16) | (static_cast<std::uint32_t>(d[at + 3]) << 24);
}

std::uint16_t Read16(std::span<const std::uint8_t> d, std::size_t at)
{
    return static_cast<std::uint16_t>(d[at] | (d[at + 1] << kBitsPerByte));
}

// pixel_offset: where the rows start within data; when absent they follow the header, masks and colour table.
DibError ParseDib(std::span<const std::uint8_t> data, std::optional<std::size_t> pixel_offset, DibImage& image)
{
    if (data.size() < kInfoHeaderSize)
        return DibError::TooSmall;
    const std::uint32_t header_size = Read32(data, 0);
    if (header_size < kInfoHeaderSize || header_size > data.size())
        return DibError::UnsupportedHeader;
    const auto width = static_cast<std::int32_t>(Read32(data, 4));
    const auto height = static_cast<std::int32_t>(Read32(data, 8));
    const std::uint16_t bpp = Read16(data, 14);
    const std::uint32_t compression = Read32(data, 16);
    const std::uint32_t colors_used = Read32(data, 32);
    if (width <= 0 || height == 0 || (bpp != 16 && bpp != 24 && bpp != 32))
        return DibError::UnsupportedFormat;
    if (compression != kBiRgb && !(compression == kBiBitfields && bpp != 24))
        return DibError::UnsupportedFormat;

    DibImage parsed;
    parsed.bits_per_pixel = bpp;
    std::size_t offset = header_size;
    if (compression == kBiBitfields) {
        // The three masks sit right after the 40-byte core; a 40-byte header is followed by them, a later header
        // (V4/V5) holds them at the same place inside itself.
        if (kInfoHeaderSize + kMaskBytes > data.size())
            return DibError::Truncated;
        parsed.red_mask = Read32(data, kInfoHeaderSize);
        parsed.green_mask = Read32(data, kInfoHeaderSize + 4);
        parsed.blue_mask = Read32(data, kInfoHeaderSize + 8);
        if (header_size == kInfoHeaderSize)
            offset += kMaskBytes;
    } else if (bpp == 16) {
        parsed.red_mask = kRed555;
        parsed.green_mask = kGreen555;
        parsed.blue_mask = kBlue555;
    } else if (bpp == 32) {
        parsed.red_mask = kRed888;
        parsed.green_mask = kGreen888;
        parsed.blue_mask = kBlue888;
    }
    offset += static_cast<std::size_t>(colors_used) * kColorTableEntryBytes;
    if (pixel_offset)
        offset = *pixel_offset;

    const bool top_down = height < 0;
    const int rows = top_down ? -height : height;
    const int stride = ((width * bpp + kRowAlignmentBits - 1) / kRowAlignmentBits) * kRowAlignmentBytes;
    const std::size_t needed = static_cast<std::size_t>(stride) * static_cast<std::size_t>(rows);
    if (offset > data.size() || data.size() - offset < needed)
        return DibError::Truncated;
    parsed.width = width;
    parsed.height = rows;
    parsed.stride = stride;
    parsed.pixels.resize(needed);
    for (int y = 0; y < rows; ++y) {
        const int source_row = top_down ? y : rows - 1 - y;
        std::memcpy(parsed.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride),
                    data.data() + offset + static_cast<std::size_t>(source_row) * static_cast<std::size_t>(stride),
                    static_cast<std::size_t>(stride));
    }
    image = std::move(parsed);
    return DibError::None;
}

} // namespace

const char* DescribeDibError(DibError error)
{
    switch (error) {
    case DibError::None:
        return "ok";
    case DibError::TooSmall:
        return "too small for a bitmap header";
    case DibError::UnsupportedHeader:
        return "unsupported bitmap header";
    case DibError::UnsupportedFormat:
        return "unsupported bit depth or compression";
    case DibError::Truncated:
        return "pixel data truncated";
    }
    return "unknown error";
}

DibError ParsePackedDib(std::span<const std::uint8_t> data, DibImage& image)
{
    return ParseDib(data, std::nullopt, image);
}

DibError ParseBmpFile(std::span<const std::uint8_t> data, DibImage& image)
{
    if (data.size() < kFileHeaderSize + kInfoHeaderSize)
        return DibError::TooSmall;
    if (Read16(data, 0) != kBmpMagic)
        return DibError::UnsupportedHeader;
    const std::uint32_t pixel_offset = Read32(data, kFilePixelOffsetField);
    if (pixel_offset < kFileHeaderSize + kInfoHeaderSize)
        return DibError::UnsupportedHeader;
    return ParseDib(data.subspan(kFileHeaderSize), pixel_offset - kFileHeaderSize, image);
}

} // namespace verity::res
