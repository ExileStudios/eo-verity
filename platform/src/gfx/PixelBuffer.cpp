#include <verity/gfx/PixelBuffer.h>

#include <algorithm>

namespace verity::gfx {

namespace {
// Rows are DWORD aligned, as DirectDraw system-memory surfaces and GDI DIB sections are.
constexpr int kRowAlignment = 4;
constexpr int kBitsPerByte = 8;
constexpr std::uint32_t kByteMask = 0xFFU;
} // namespace

PixelBuffer::PixelBuffer(int width, int height, PixelFormat format)
    : width_(std::max(width, 0)), height_(std::max(height, 0)), format_(format)
{
    const int row_bytes = width_ * format_.BytesPerPixel();
    pitch_ = (row_bytes + kRowAlignment - 1) / kRowAlignment * kRowAlignment;
    bytes_.assign(static_cast<std::size_t>(pitch_) * static_cast<std::size_t>(height_), 0);
}

std::uint32_t PixelBuffer::Get(int x, int y) const
{
    const std::uint8_t* p = Row(y) + static_cast<std::ptrdiff_t>(x) * format_.BytesPerPixel();
    switch (format_.bits_per_pixel) {
    case 16:
        return static_cast<std::uint32_t>(p[0] | (p[1] << kBitsPerByte));
    case 24:
        return static_cast<std::uint32_t>(p[0] | (p[1] << kBitsPerByte) | (p[2] << (2 * kBitsPerByte)));
    case 32:
        return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << kBitsPerByte) |
               (static_cast<std::uint32_t>(p[2]) << (2 * kBitsPerByte)) |
               (static_cast<std::uint32_t>(p[3]) << (3 * kBitsPerByte));
    default:
        return 0;
    }
}

void PixelBuffer::Set(int x, int y, std::uint32_t value)
{
    std::uint8_t* p = Row(y) + static_cast<std::ptrdiff_t>(x) * format_.BytesPerPixel();
    const int bytes = format_.BytesPerPixel();
    for (int i = 0; i < bytes; ++i)
        p[i] = static_cast<std::uint8_t>((value >> (kBitsPerByte * i)) & kByteMask);
}

void PixelBuffer::Fill(int left, int top, int right, int bottom, std::uint32_t value)
{
    left = std::max(left, 0);
    top = std::max(top, 0);
    right = std::min(right, width_);
    bottom = std::min(bottom, height_);
    for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x)
            Set(x, y, value);
}

} // namespace verity::gfx
