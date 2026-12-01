// A TrueType font, read just far enough to take a face's outlines into the artwork as paths (Face.h): the character
// map, the advances, the quadratic outlines (simple and composite glyphs), the single substitutions of a GSUB feature
// (a character variant such as Inter's cv08) and the pair kerning of GPOS's kern feature. TrueType outlines only
// (a glyf table); no hinting, no variations.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace verity::branding {

class Sfnt {
public:
    // Throws std::runtime_error when `bytes` is not a TrueType font with the tables this reads.
    explicit Sfnt(std::string bytes);

    int unitsPerEm() const { return unitsPerEm_; }
    // OS/2's sCapHeight.
    int capHeight() const { return capHeight_; }

    // The glyph the character map gives `c` (Unicode); 0 (.notdef) when it has none.
    std::uint16_t glyph(char32_t c) const;
    // `g` after the single substitutions of the feature `tag` (latn's, else DFLT's, default language system).
    std::uint16_t substitute(std::uint16_t g, std::string_view tag) const;
    std::uint16_t advance(std::uint16_t g) const;
    // The x-advance adjustment of the pair (left, right) from the kern feature's pair positioning, in font units.
    int kerning(std::uint16_t left, std::uint16_t right) const;
    // The outline as SVG path data in font units, y down (the baseline at y 0): M, L, Q and Z, the points' order
    // kept, an off-curve pair's implied on-curve point at its midpoint.
    std::string outline(std::uint16_t g) const;

private:
    struct Table {
        std::size_t offset = 0;
        std::size_t length = 0;
    };

    std::uint8_t u8(std::size_t at) const;
    std::uint16_t u16(std::size_t at) const;
    std::int16_t s16(std::size_t at) const;
    std::uint32_t u32(std::size_t at) const;
    Table table(std::string_view tag) const;
    std::size_t glyphOffset(std::uint16_t g, std::size_t& length) const;
    void appendOutline(std::uint16_t g, double a, double b, double c, double d, double dx, double dy, int depth,
                       std::string& out) const;
    // The lookups of `tag` in a GSUB or GPOS table at `base`, in lookup-list order.
    std::vector<std::size_t> lookups(std::size_t base, std::string_view tag) const;
    // The lookup's subtables, through extension lookups (GSUB type 7, GPOS type 9) when `extension` is that type;
    // each with its real type.
    std::vector<std::pair<std::uint16_t, std::size_t>> subtables(std::size_t lookup, std::uint16_t extension) const;
    // `g`'s index in the coverage table at `at`; -1 when it is not covered.
    int coverage(std::size_t at, std::uint16_t g) const;
    std::uint16_t glyphClass(std::size_t at, std::uint16_t g) const;

    std::string bytes_;
    int unitsPerEm_ = 0;
    int capHeight_ = 0;
    int glyphCount_ = 0;
    bool longLoca_ = false;
    std::uint16_t metrics_ = 0; // hhea's numberOfHMetrics
    std::size_t cmap_ = 0;      // the Unicode subtable (format 4 or 12)
};

} // namespace verity::branding
