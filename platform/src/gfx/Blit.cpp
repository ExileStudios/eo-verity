#include <verity/gfx/Blit.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace verity::gfx {

namespace {

// One pixel of `Pixel`'s size at `bytes` (rows are byte arrays; memcpy reads and writes it whatever the alignment).
template <typename Pixel> Pixel Load(const std::uint8_t* bytes)
{
    Pixel value;
    std::memcpy(&value, bytes, sizeof value);
    return value;
}

template <typename Pixel> void StoreAt(std::uint8_t* bytes, Pixel value)
{
    std::memcpy(bytes, &value, sizeof value);
}

// Copy's colour-keyed rows, for 16- and 32-bit pixels.
template <typename Pixel>
void CopyKeyed(PixelBuffer& dest, int x, int y, const PixelBuffer& source, const Rect& source_rect, ColorKey key)
{
    const int width = source_rect.Width();
    for (int row = 0; row < source_rect.Height(); ++row) {
        const std::uint8_t* in = source.Row(source_rect.top + row) + source_rect.left * sizeof(Pixel);
        std::uint8_t* out = dest.Row(y + row) + x * sizeof(Pixel);
        for (int column = 0; column < width; ++column) {
            const Pixel value = Load<Pixel>(in + column * sizeof(Pixel));
            if (!key.Matches(value))
                StoreAt<Pixel>(out + column * sizeof(Pixel), value);
        }
    }
}

// Stretch's rows for 16- and 32-bit pixels: the source column of each visible destination column is worked out once
// (the same nearest-pixel rule as the general loop), then each row is read through that map.
template <typename Pixel>
void StretchRows(PixelBuffer& dest, const Rect& dest_rect, const PixelBuffer& source, const Rect& source_rect,
                 const StretchOptions& options, const Rect& visible)
{
    const int dest_width = dest_rect.Width();
    const int dest_height = dest_rect.Height();
    const int count = visible.Width();
    // Kept between calls: a blit allocates nothing once the widest row has been seen.
    thread_local std::vector<int> columns;
    columns.resize(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        int column = visible.left + i - dest_rect.left;
        if (options.mirror_left_right)
            column = dest_width - 1 - column;
        columns[static_cast<std::size_t>(i)] =
            source_rect.left + static_cast<int>(static_cast<long long>(column) * source_rect.Width() / dest_width);
    }
    for (int dy = visible.top; dy < visible.bottom; ++dy) {
        int row = dy - dest_rect.top;
        if (options.mirror_up_down)
            row = dest_height - 1 - row;
        const int sy =
            source_rect.top + static_cast<int>(static_cast<long long>(row) * source_rect.Height() / dest_height);
        const std::uint8_t* in = source.Row(sy);
        std::uint8_t* out = dest.Row(dy) + visible.left * sizeof(Pixel);
        if (options.key) {
            const ColorKey key = *options.key;
            for (int i = 0; i < count; ++i) {
                const Pixel value = Load<Pixel>(in + columns[static_cast<std::size_t>(i)] * sizeof(Pixel));
                if (!key.Matches(value))
                    StoreAt<Pixel>(out + i * sizeof(Pixel), value);
            }
        } else {
            for (int i = 0; i < count; ++i)
                StoreAt<Pixel>(out + i * sizeof(Pixel),
                               Load<Pixel>(in + columns[static_cast<std::size_t>(i)] * sizeof(Pixel)));
        }
    }
}

} // namespace

Rect Bounds(const PixelBuffer& buffer)
{
    return Rect{0, 0, buffer.width(), buffer.height()};
}

bool Contains(const PixelBuffer& buffer, const Rect& rect)
{
    return rect.left >= 0 && rect.top >= 0 && rect.left <= rect.right && rect.top <= rect.bottom &&
           rect.right <= buffer.width() && rect.bottom <= buffer.height();
}

Rect Intersect(const Rect& a, const Rect& b)
{
    Rect r{std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
    if (r.Empty())
        return Rect{};
    return r;
}

void Copy(PixelBuffer& dest, int x, int y, const PixelBuffer& source, const Rect& source_rect,
          std::optional<ColorKey> key)
{
    const int bytes = source.format().BytesPerPixel();
    const int width = source_rect.Width();
    for (int row = 0; row < source_rect.Height(); ++row) {
        const int sy = source_rect.top + row;
        const int dy = y + row;
        if (!key) {
            std::memcpy(dest.Row(dy) + static_cast<std::ptrdiff_t>(x) * bytes,
                        source.Row(sy) + static_cast<std::ptrdiff_t>(source_rect.left) * bytes,
                        static_cast<std::size_t>(width) * static_cast<std::size_t>(bytes));
            continue;
        }
        if (row == 0 && dest.format().BytesPerPixel() == bytes && (bytes == 2 || bytes == 4)) {
            if (bytes == 2)
                CopyKeyed<std::uint16_t>(dest, x, y, source, source_rect, *key);
            else
                CopyKeyed<std::uint32_t>(dest, x, y, source, source_rect, *key);
            return;
        }
        for (int column = 0; column < width; ++column) {
            const std::uint32_t value = source.Get(source_rect.left + column, sy);
            if (!key->Matches(value))
                dest.Set(x + column, dy, value);
        }
    }
}

void Stretch(PixelBuffer& dest, const Rect& dest_rect, const PixelBuffer& source, const Rect& source_rect,
             const StretchOptions& options, const Rect& clip)
{
    const int dest_width = dest_rect.Width();
    const int dest_height = dest_rect.Height();
    if (dest_width <= 0 || dest_height <= 0)
        return;
    const Rect visible = Intersect(Intersect(dest_rect, clip), Bounds(dest));
    if (visible.Empty())
        return;
    const int bytes = source.format().BytesPerPixel();
    if (dest.format().BytesPerPixel() == bytes && bytes == 2) {
        StretchRows<std::uint16_t>(dest, dest_rect, source, source_rect, options, visible);
        return;
    }
    if (dest.format().BytesPerPixel() == bytes && bytes == 4) {
        StretchRows<std::uint32_t>(dest, dest_rect, source, source_rect, options, visible);
        return;
    }
    for (int dy = visible.top; dy < visible.bottom; ++dy) {
        int row = dy - dest_rect.top;
        if (options.mirror_up_down)
            row = dest_height - 1 - row;
        const int sy =
            source_rect.top + static_cast<int>(static_cast<long long>(row) * source_rect.Height() / dest_height);
        for (int dx = visible.left; dx < visible.right; ++dx) {
            int column = dx - dest_rect.left;
            if (options.mirror_left_right)
                column = dest_width - 1 - column;
            const int sx =
                source_rect.left + static_cast<int>(static_cast<long long>(column) * source_rect.Width() / dest_width);
            const std::uint32_t value = source.Get(sx, sy);
            if (options.key && options.key->Matches(value))
                continue;
            dest.Set(dx, dy, value);
        }
    }
}

} // namespace verity::gfx
