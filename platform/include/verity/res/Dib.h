// Packed DIB (the data of an RT_BITMAP resource, or a .BMP file after its 14-byte file header).
//
// Parsing keeps the source format as stored: bit depth, channel masks and rows. Converting to a surface format is a
// separate step (GdiColor.h) because the original let GDI do it, and the port must reproduce GDI's exact rule.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace verity::res {

enum class DibError {
    None,
    TooSmall,
    UnsupportedHeader,
    UnsupportedFormat,
    Truncated,
};

const char* DescribeDibError(DibError error);

struct DibImage {
    int width = 0;
    int height = 0;
    int bits_per_pixel = 0;
    // Channel masks for 16 and 32 bpp (BI_BITFIELDS as stored, BI_RGB as the format implies: 555 for 16 bpp,
    // 0xFF0000/0xFF00/0xFF for 32 bpp). Zero for 24 bpp, whose bytes are always B, G, R.
    std::uint32_t red_mask = 0;
    std::uint32_t green_mask = 0;
    std::uint32_t blue_mask = 0;
    // Rows top-down, each `stride` bytes (the stored stride, rounded up to 4 bytes).
    int stride = 0;
    std::vector<std::uint8_t> pixels;

    // The stored bytes of pixel (x, y), y counted from the top.
    const std::uint8_t* Pixel(int x, int y) const
    {
        return pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride) +
               static_cast<std::size_t>(x) * static_cast<std::size_t>(bits_per_pixel / 8);
    }
};

// Parses a packed DIB with a BITMAPINFOHEADER (40 bytes) or later header, 16/24/32 bpp, BI_RGB or BI_BITFIELDS,
// bottom-up or top-down. These are the formats the 0.0.28 .egf files and screen/ENDL001.BMP use.
DibError ParsePackedDib(std::span<const std::uint8_t> data, DibImage& image);

// Parses a whole .BMP file (BITMAPFILEHEADER + packed DIB).
DibError ParseBmpFile(std::span<const std::uint8_t> data, DibImage& image);

} // namespace verity::res
