#include <verity/gfx/Shapes.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace verity::gfx {

namespace {

// GDI's RoundRect corners with a square corner ellipse of 0 to 21 pixels, measured with the GDI oracle: for each row
// from the top edge, how many pixels the shape starts in from the side, until the row where it reaches the side.
// They follow no single closed formula (12 starts further out than 11), so they are kept as measured. The client
// draws only 4 x 4 (Gfx_edits.cpp) and 10 x 10 (Gfx_balloon.cpp) corners.
constexpr int kMeasuredCorners = 22;
constexpr std::array<std::array<int, 9>, kMeasuredCorners> kCornerInsets = {{
    {0, -1},
    {0, -1},
    {1, 0, -1},
    {1, 0, -1},
    {1, 0, -1},
    {2, 1, 0, -1},
    {2, 1, 0, -1},
    {3, 1, 1, 0, -1},
    {3, 1, 1, 0, -1},
    {4, 2, 1, 1, 0, -1},
    {4, 2, 1, 1, 0, -1},
    {5, 2, 1, 1, 1, 0, -1},
    {4, 3, 2, 1, 1, 0, -1},
    {4, 3, 2, 1, 0, -1},
    {5, 3, 2, 1, 1, 0, -1},
    {5, 4, 2, 2, 1, 0, -1},
    {6, 4, 3, 2, 1, 1, 0, -1},
    {6, 4, 3, 2, 1, 1, 0, -1},
    {7, 5, 3, 2, 2, 1, 1, 0, -1},
    {7, 5, 4, 3, 2, 1, 1, 0, -1},
    {8, 5, 4, 3, 2, 1, 1, 1, 0},
    {8, 6, 4, 3, 2, 2, 1, 1, 0},
}};

// The inset of row `row` counted from the nearer horizontal edge.
int Inset(int row, int corner_width, int corner_height)
{
    if (corner_width == corner_height && corner_width >= 0 && corner_width < kMeasuredCorners) {
        const auto& insets = kCornerInsets[static_cast<std::size_t>(corner_width)];
        if (row >= static_cast<int>(insets.size()) || insets[static_cast<std::size_t>(row)] < 0)
            return 0;
        return insets[static_cast<std::size_t>(row)];
    }
    // Other corners (the client draws none): a quarter ellipse sampled at pixel centres.
    const double radius_x = corner_width / 2.0;
    const double radius_y = corner_height / 2.0;
    const double near_edge = row + 0.5;
    if (near_edge >= radius_y || radius_y <= 0)
        return 0;
    const double t = (radius_y - near_edge) / radius_y;
    return static_cast<int>(radius_x * (1.0 - std::sqrt(std::max(0.0, 1.0 - t * t))) + 0.5);
}

} // namespace

std::vector<std::uint8_t> RoundRectShape(int width, int height, int corner_width, int corner_height)
{
    std::vector<std::uint8_t> shape(
        static_cast<std::size_t>(std::max(width, 0)) * static_cast<std::size_t>(std::max(height, 0)), kShapeOutside);
    if (width <= 0 || height <= 0)
        return shape;
    auto set = [&](int x, int y, std::uint8_t value) {
        if (x >= 0 && x < width && y >= 0 && y < height)
            shape[static_cast<std::size_t>(y * width + x)] = value;
    };
    auto inset = [&](int y) { return Inset(std::min(y, height - 1 - y), corner_width, corner_height); };
    for (int y = 0; y < height; ++y) {
        const int current = inset(y);
        for (int x = current; x < width - current; ++x)
            set(x, y, kShapeBrush);
        // The pen: the whole top and bottom rows, and on the other rows the run from this row's inset to one short
        // of the inset of the row nearer the edge, on both sides.
        if (y == 0 || y == height - 1) {
            for (int x = current; x < width - current; ++x)
                set(x, y, kShapePen);
            continue;
        }
        const int nearer = inset(y < height - 1 - y ? y - 1 : y + 1);
        for (int x = current; x <= std::max(current, nearer - 1); ++x) {
            set(x, y, kShapePen);
            set(width - 1 - x, y, kShapePen);
        }
    }
    return shape;
}

} // namespace verity::gfx
