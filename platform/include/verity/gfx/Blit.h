// Pixel copies between buffers of the same format, with DirectDraw's rules: rectangles are half-open
// [left, right) x [top, bottom); a source colour key is a range of raw values; a stretched copy samples the source
// at src = left + (d * src_size) / dest_size, the nearest-pixel rule of DirectDraw's software (HEL) blitter.
#pragma once

#include <verity/gfx/PixelBuffer.h>

#include <cstdint>
#include <optional>

namespace verity::gfx {

struct Rect {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
    bool Empty() const { return right <= left || bottom <= top; }
    bool operator==(const Rect&) const = default;
};

struct ColorKey {
    std::uint32_t low = 0;
    std::uint32_t high = 0;
    bool Matches(std::uint32_t value) const { return value >= low && value <= high; }
};

// The whole buffer as a rectangle.
Rect Bounds(const PixelBuffer& buffer);

// True when `rect` is well formed (left <= right, top <= bottom) and lies inside `buffer`.
bool Contains(const PixelBuffer& buffer, const Rect& rect);

// The intersection of two rectangles (empty when they do not meet).
Rect Intersect(const Rect& a, const Rect& b);

// Copies `source_rect` of `source` to `dest` at (x, y). Both rectangles must be inside their buffers and the
// formats equal (the caller checks). Pixels whose raw value matches `key` are skipped.
void Copy(PixelBuffer& dest, int x, int y, const PixelBuffer& source, const Rect& source_rect,
          std::optional<ColorKey> key);

struct StretchOptions {
    bool mirror_left_right = false;
    bool mirror_up_down = false;
    std::optional<ColorKey> key;
};

// Copies `source_rect` onto `dest_rect`, scaling with the HEL nearest-pixel rule. `clip` limits the destination
// pixels written (a clipper's region); pass Bounds(dest) for none.
void Stretch(PixelBuffer& dest, const Rect& dest_rect, const PixelBuffer& source, const Rect& source_rect,
             const StretchOptions& options, const Rect& clip);

} // namespace verity::gfx
