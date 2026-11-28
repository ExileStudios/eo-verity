// A block of pixels in one of the formats the original's surfaces and bitmaps had: 16 bpp (565 or 555), 24 bpp
// (B, G, R bytes) or 32 bpp (X8R8G8B8). DirectDraw surfaces, GDI DIB sections and the screen all hold one.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace verity::gfx {

struct PixelFormat {
    int bits_per_pixel = 0;
    std::uint32_t red_mask = 0;
    std::uint32_t green_mask = 0;
    std::uint32_t blue_mask = 0;

    bool operator==(const PixelFormat&) const = default;
    int BytesPerPixel() const { return bits_per_pixel / 8; }
};

inline constexpr PixelFormat kFormatRgb565{16, 0xF800U, 0x07E0U, 0x001FU};
inline constexpr PixelFormat kFormatRgb555{16, 0x7C00U, 0x03E0U, 0x001FU};
inline constexpr PixelFormat kFormatBgr24{24, 0xFF0000U, 0x00FF00U, 0x0000FFU};
inline constexpr PixelFormat kFormatXrgb32{32, 0xFF0000U, 0x00FF00U, 0x0000FFU};

class PixelBuffer {
public:
    PixelBuffer() = default;
    PixelBuffer(int width, int height, PixelFormat format);

    int width() const { return width_; }
    int height() const { return height_; }
    int pitch() const { return pitch_; }
    const PixelFormat& format() const { return format_; }
    bool empty() const { return width_ <= 0 || height_ <= 0; }

    std::uint8_t* Row(int y) { return bytes_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(pitch_); }
    const std::uint8_t* Row(int y) const
    {
        return bytes_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(pitch_);
    }
    std::uint8_t* data() { return bytes_.data(); }

    // The raw stored value of one pixel (16, 24 or 32 bits, zero-extended) and its write.
    std::uint32_t Get(int x, int y) const;
    void Set(int x, int y, std::uint32_t value);

    // Fills the rectangle [left, right) x [top, bottom), clipped to the buffer, with a raw value.
    void Fill(int left, int top, int right, int bottom, std::uint32_t value);

private:
    int width_ = 0;
    int height_ = 0;
    int pitch_ = 0;
    PixelFormat format_{};
    std::vector<std::uint8_t> bytes_;
};

} // namespace verity::gfx
