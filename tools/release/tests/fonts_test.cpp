// The release's fonts (Fonts.h) and their comparison (FontCompare.h): a face moved into Arial's cell and the renamed
// Wine face.
#include "FontCompare.h"
#include "Fonts.h"

#include "test_folder.h"

#include <gtest/gtest.h>

#include <cstdint>

namespace verity::release::fonts {
namespace {

using tools::test::Folder;

void Put(std::string& out, std::int32_t value)
{
    for (int shift = 0; shift < 32; shift += 8) {
        out += static_cast<char>((static_cast<std::uint32_t>(value) >> shift) & 0xFF);
    }
}

std::int32_t At(const std::string& bytes, std::size_t at)
{
    std::uint32_t value = 0;
    for (std::size_t i = 4; i-- > 0;) {
        value = value << 8 | static_cast<unsigned char>(bytes[at + i]);
    }
    return static_cast<std::int32_t>(value);
}

// An .eofont of cell (height, ascent) whose glyph 'A' is two rows of ink at rows `inkRow` and inkRow + 1, every other
// glyph empty with advance 3.
std::string Face(int height, int ascent, int inkRow)
{
    std::string face = "EOFN";
    Put(face, 1);
    face += static_cast<char>(5);
    face += "Arial";
    Put(face, 7);
    face += '\0';
    for (const int value : {height, ascent, 10, 1, 0}) {
        Put(face, value);
    }
    for (int c = 0; c < 256; ++c) {
        if (c != 'A') {
            for (const int value : {3, 0, 0, 0}) {
                Put(face, value);
            }
            continue;
        }
        for (const int value : {5, 1, 2, height}) {
            Put(face, value);
        }
        std::string pixels(static_cast<std::size_t>(2 * height), '\0');
        pixels.replace(static_cast<std::size_t>(2 * inkRow), 4, "\1\1\1\1");
        face += pixels;
    }
    return face;
}

TEST(ReleaseFonts, AFaceMovesIntoArialsCell)
{
    const std::string moved = InCell(Face(10, 8, 6), Cell{12, 9, 10, 1});
    const std::size_t cell = 9 + 5 + 5;
    EXPECT_EQ(At(moved, cell), 12);
    EXPECT_EQ(At(moved, cell + 4), 9);
    // 'A': its rows shifted down by one (ascent 8 -> 9), its cell 12 rows high
    std::size_t at = cell + 20 + 65 * 16;
    EXPECT_EQ(At(moved, at), 5);
    EXPECT_EQ(At(moved, at + 4), 1);
    EXPECT_EQ(At(moved, at + 12), 12);
    const std::string pixels = moved.substr(at + 16, 24);
    EXPECT_EQ(pixels.find('\1'), 14U); // row 7
    EXPECT_EQ(pixels.rfind('\1'), 17U);
    // an empty glyph stays empty, its advance kept
    EXPECT_EQ(At(moved, cell + 20), 3);
    EXPECT_EQ(At(moved, cell + 20 + 12), 0);
    // ink the cell cannot hold is an error
    EXPECT_THROW(InCell(Face(10, 8, 0), Cell{12, 6, 10, 1}), std::runtime_error);
}

TEST(ReleaseFonts, TheWineFaceIsRenamedEverywhere)
{
    const std::string name("MS Sans Serif\0", 14);
    const std::string renamed = RenamedSserife("MZ" + name + "strike" + name);
    EXPECT_EQ(renamed, "MZ" + std::string("VS Sans Serif\0", 14) + "strike" + std::string("VS Sans Serif\0", 14));
    EXPECT_THROW(RenamedSserife("no face here"), std::runtime_error);
    EXPECT_THROW(RenamedSserife(renamed + name), std::runtime_error);
}

TEST(ReleaseFonts, ArialsCellsCoverEverySizeTheAssetStepDraws)
{
    EXPECT_EQ(ArialCells().size(), 28U);
    EXPECT_EQ(ArialCells().at({7, false}).height, 12);
    EXPECT_EQ(ArialCells().at({20, true}).underlineThickness, 3);
}

TEST(ReleaseFonts, AFetchUsesTheCacheWhenItsHashMatches)
{
    Folder cache;
    cache.write("pinned.txt", "abc");
    const Source source{"https://example.invalid/never", "pinned.txt",
                        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"};
    EXPECT_EQ(Fetch(source, cache.path()), "abc");
}

} // namespace
} // namespace verity::release::fonts

namespace verity::release::fontcompare {
namespace {

Face Blank(int advance)
{
    Face face;
    face.height = 2;
    face.ascent = 2;
    face.glyphs.assign(256, Glyph{advance, 0, 1, 2, std::string("\1\0", 2)});
    return face;
}

TEST(ReleaseFontCompare, GlyphsCountAsIdenticalPixelsOnlyOrAnotherAdvance)
{
    const Face original = Blank(4);
    Face other = original;
    other.glyphs['A'].pixels = std::string("\0\1", 2);
    other.glyphs['B'].advance = 5;
    other.glyphs[1].advance = 9; // a control character is not compared
    const Comparison r = Compare(original, other);
    EXPECT_EQ(r.glyphs, 191);
    EXPECT_EQ(r.identical, 189);
    EXPECT_EQ(r.pixelsOnly, 1);
    EXPECT_EQ(r.otherAdvance, 1);
    EXPECT_EQ(LineWidth(original), 4 * 63);
}

TEST(ReleaseFontCompare, TheSheetIsAPngOfTwiceTheSize)
{
    const std::vector<std::vector<Rgb>> sheet = Sheet({{Blank(4), Blank(4)}});
    // per pair: 2 + 2 gap rows, 2 + 2, 2 difference rows, 1 rule and 4 gap rows; all at 2x
    EXPECT_EQ(sheet.size(), 2U * 15);
    EXPECT_EQ(sheet[0].size(), 2U * (4 * 63 + 2));
    const std::string png = Png(sheet);
    EXPECT_EQ(png.substr(0, 8), std::string("\x89PNG\r\n\x1A\n", 8));
    EXPECT_EQ(png.substr(12, 4), "IHDR");
    EXPECT_EQ(png.substr(png.size() - 8, 4), "IEND");
}

} // namespace
} // namespace verity::release::fontcompare
