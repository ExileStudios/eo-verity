#include <verity/gfx/Blit.h>
#include <verity/gfx/Convert.h>

#include <doctest/doctest.h>

#include <cstdint>

using verity::gfx::Bounds;
using verity::gfx::ColorKey;
using verity::gfx::PixelBuffer;
using verity::gfx::Rect;

TEST_CASE("Copy moves pixels and skips a colour-key range")
{
    PixelBuffer source(4, 1, verity::gfx::kFormatRgb565);
    source.Set(0, 0, 0x0000);
    source.Set(1, 0, 0x0001); // inside the key range [0, 1]
    source.Set(2, 0, 0xF800);
    source.Set(3, 0, 0x07E0);
    PixelBuffer dest(4, 1, verity::gfx::kFormatRgb565);
    dest.Fill(0, 0, 4, 1, 0xFFFF);
    verity::gfx::Copy(dest, 0, 0, source, Bounds(source), ColorKey{0, 1});
    CHECK(dest.Get(0, 0) == 0xFFFF);
    CHECK(dest.Get(1, 0) == 0xFFFF);
    CHECK(dest.Get(2, 0) == 0xF800);
    CHECK(dest.Get(3, 0) == 0x07E0);
}

TEST_CASE("Contains rejects rectangles that leave the buffer")
{
    PixelBuffer buffer(10, 10, verity::gfx::kFormatXrgb32);
    CHECK(verity::gfx::Contains(buffer, Rect{0, 0, 10, 10}));
    CHECK_FALSE(verity::gfx::Contains(buffer, Rect{-1, 0, 5, 5}));
    CHECK_FALSE(verity::gfx::Contains(buffer, Rect{0, 0, 11, 5}));
    CHECK_FALSE(verity::gfx::Contains(buffer, Rect{5, 0, 4, 5}));
}

TEST_CASE("Stretch doubles with the nearest-pixel rule and mirrors left-right")
{
    PixelBuffer source(2, 1, verity::gfx::kFormatXrgb32);
    source.Set(0, 0, 0x111111);
    source.Set(1, 0, 0x222222);
    PixelBuffer dest(4, 1, verity::gfx::kFormatXrgb32);
    verity::gfx::StretchOptions options;
    verity::gfx::Stretch(dest, Bounds(dest), source, Bounds(source), options, Bounds(dest));
    CHECK(dest.Get(0, 0) == 0x111111);
    CHECK(dest.Get(1, 0) == 0x111111);
    CHECK(dest.Get(2, 0) == 0x222222);
    CHECK(dest.Get(3, 0) == 0x222222);
    options.mirror_left_right = true;
    verity::gfx::Stretch(dest, Bounds(dest), source, Bounds(source), options, Bounds(dest));
    CHECK(dest.Get(0, 0) == 0x222222);
    CHECK(dest.Get(3, 0) == 0x111111);
}

TEST_CASE("Colour conversion keeps high bits going down and replicates them going up")
{
    using verity::gfx::FromColorRef;
    using verity::gfx::ToColorRef;
    CHECK(FromColorRef(verity::gfx::MakeColorRef(0xFF, 0xFF, 0xFF), verity::gfx::kFormatRgb565) == 0xFFFF);
    CHECK(FromColorRef(verity::gfx::MakeColorRef(0x08, 0x04, 0x08), verity::gfx::kFormatRgb565) == 0x0821);
    CHECK(ToColorRef(0xFFFF, verity::gfx::kFormatRgb565) == 0xFFFFFF);
    CHECK(ToColorRef(0x7FFF, verity::gfx::kFormatRgb555) == 0xFFFFFF);
    // 5-bit 0b10000 replicates to 0b10000100.
    CHECK(ToColorRef(0x8000, verity::gfx::kFormatRgb565) == 0x000084);
    verity::gfx::SetExpansion(verity::gfx::Expansion::kZeroFill);
    CHECK(ToColorRef(0xFFFF, verity::gfx::kFormatRgb565) == 0xF8FCF8);
    verity::gfx::SetExpansion(verity::gfx::Expansion::kReplicate);
}

// The general rule, pixel by pixel, as Stretch and Copy were first written: the fast paths must give the same pixels.
namespace {

void ReferenceStretch(PixelBuffer& dest, const Rect& dest_rect, const PixelBuffer& source, const Rect& source_rect,
                      const verity::gfx::StretchOptions& options, const Rect& clip)
{
    const Rect visible = verity::gfx::Intersect(verity::gfx::Intersect(dest_rect, clip), Bounds(dest));
    for (int dy = visible.top; dy < visible.bottom; ++dy) {
        int row = dy - dest_rect.top;
        if (options.mirror_up_down)
            row = dest_rect.Height() - 1 - row;
        const int sy =
            source_rect.top + static_cast<int>(static_cast<long long>(row) * source_rect.Height() / dest_rect.Height());
        for (int dx = visible.left; dx < visible.right; ++dx) {
            int column = dx - dest_rect.left;
            if (options.mirror_left_right)
                column = dest_rect.Width() - 1 - column;
            const int sx = source_rect.left +
                           static_cast<int>(static_cast<long long>(column) * source_rect.Width() / dest_rect.Width());
            const std::uint32_t value = source.Get(sx, sy);
            if (!(options.key && options.key->Matches(value)))
                dest.Set(dx, dy, value);
        }
    }
}

bool SamePixels(const PixelBuffer& a, const PixelBuffer& b)
{
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            if (a.Get(x, y) != b.Get(x, y))
                return false;
    return true;
}

} // namespace

TEST_CASE("Stretch and keyed Copy give the general rule's pixels in 16 and 32 bits")
{
    std::uint32_t seed = 12345;
    const auto next = [&seed](std::uint32_t range) {
        seed = seed * 1103515245U + 12345U;
        return (seed >> 8) % range;
    };
    for (const auto& format : {verity::gfx::kFormatRgb565, verity::gfx::kFormatXrgb32}) {
        for (int trial = 0; trial < 200; ++trial) {
            PixelBuffer source(1 + static_cast<int>(next(40)), 1 + static_cast<int>(next(40)), format);
            for (int y = 0; y < source.height(); ++y)
                for (int x = 0; x < source.width(); ++x)
                    source.Set(x, y, next(8)); // few values, so a key range hits often
            PixelBuffer fast(48, 48, format);
            PixelBuffer reference(48, 48, format);
            for (int y = 0; y < 48; ++y)
                for (int x = 0; x < 48; ++x) {
                    const std::uint32_t background = next(0xFFFF);
                    fast.Set(x, y, background);
                    reference.Set(x, y, background);
                }
            const int sl = static_cast<int>(next(static_cast<std::uint32_t>(source.width())));
            const int st = static_cast<int>(next(static_cast<std::uint32_t>(source.height())));
            const Rect from{sl, st, sl + 1 + static_cast<int>(next(static_cast<std::uint32_t>(source.width() - sl))),
                            st + 1 + static_cast<int>(next(static_cast<std::uint32_t>(source.height() - st)))};
            const int dl = static_cast<int>(next(60)) - 10;
            const int dt = static_cast<int>(next(60)) - 10;
            const Rect to{dl, dt, dl + 1 + static_cast<int>(next(50)), dt + 1 + static_cast<int>(next(50))};
            const int cl = static_cast<int>(next(30));
            const int ct = static_cast<int>(next(30));
            const Rect clip{cl, ct, cl + static_cast<int>(next(40)), ct + static_cast<int>(next(40))};
            verity::gfx::StretchOptions options;
            options.mirror_left_right = next(2) == 1;
            options.mirror_up_down = next(2) == 1;
            if (next(2) == 1) {
                const std::uint32_t low = next(8);
                options.key = ColorKey{low, low + next(3)};
            }
            verity::gfx::Stretch(fast, to, source, from, options, clip);
            ReferenceStretch(reference, to, source, from, options, clip);
            CHECK(SamePixels(fast, reference));

            // Copy with a key, to a place where it fits.
            const ColorKey key{next(8), next(8) + 4};
            const int x = static_cast<int>(next(static_cast<std::uint32_t>(48 - from.Width() + 1)));
            const int y = static_cast<int>(next(static_cast<std::uint32_t>(48 - from.Height() + 1)));
            verity::gfx::Copy(fast, x, y, source, from, key);
            for (int row = 0; row < from.Height(); ++row)
                for (int column = 0; column < from.Width(); ++column) {
                    const std::uint32_t value = source.Get(from.left + column, from.top + row);
                    if (!key.Matches(value))
                        reference.Set(x + column, y + row, value);
                }
            CHECK(SamePixels(fast, reference));
        }
    }
}
