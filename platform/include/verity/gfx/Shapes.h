// GDI's filled shapes as pixel masks, so the canvas can draw them in any pen and brush colour
// (SEMANTICS.md #23; the GDI oracle, tests/client/gdi_oracle, checks them against Windows).
#pragma once

#include <cstdint>
#include <vector>

namespace verity::gfx {

inline constexpr std::uint8_t kShapeOutside = 0;
inline constexpr std::uint8_t kShapeBrush = 1;
inline constexpr std::uint8_t kShapePen = 2;

// RoundRect(dc, 0, 0, width, height, corner_width, corner_height) with a one-pixel pen: width * height values, row by
// row, each kShapeOutside, kShapeBrush or kShapePen.
std::vector<std::uint8_t> RoundRectShape(int width, int height, int corner_width, int corner_height);

} // namespace verity::gfx
