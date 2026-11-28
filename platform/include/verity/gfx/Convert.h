// Colour conversion between pixel formats, as GDI did it when a bitmap of one format was drawn on a surface of
// another (SEMANTICS.md #17).
//
// Down to fewer bits a channel keeps its high bits. Up to more bits GDI replicates the high bits into the low ones
// (0x1F -> 0xFF), measured by the GDI oracle over every 16-bit value: kReplicate, the default. kZeroFill (0x1F ->
// 0xF8) stays selectable for a capture that might show otherwise.
#pragma once

#include <verity/gfx/PixelBuffer.h>

#include <cstdint>

namespace verity::gfx {

// A colour as Windows' COLORREF: 0x00BBGGRR.
using ColorRef = std::uint32_t;

inline constexpr ColorRef MakeColorRef(std::uint8_t red, std::uint8_t green, std::uint8_t blue)
{
    return static_cast<ColorRef>(red) | (static_cast<ColorRef>(green) << 8) | (static_cast<ColorRef>(blue) << 16);
}

enum class Expansion { kReplicate, kZeroFill };

// The rule in force (kReplicate unless a test or a capture selects otherwise).
Expansion CurrentExpansion();
void SetExpansion(Expansion rule);

// A raw pixel of `format` as a COLORREF.
ColorRef ToColorRef(std::uint32_t raw, const PixelFormat& format);

// A COLORREF as a raw pixel of `format` (each channel keeps its high bits).
std::uint32_t FromColorRef(ColorRef color, const PixelFormat& format);

// Converts every pixel of `source` into `dest`'s format; both must have the same size.
void ConvertInto(PixelBuffer& dest, const PixelBuffer& source);

} // namespace verity::gfx
