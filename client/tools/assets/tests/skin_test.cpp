// The interface themes (Skin.h, SkinArt.h): Synchro's bitmaps drawn new on the original's layout in each of its three
// variants, the library otherwise byte for byte, and each variant's ini file as 0.3.29K's FileThemes reads it.
#include "Fixtures.h"

#include "Skin.h"
#include "SkinArt.h"
#include "SkinKit.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace verity::tools::assets {
namespace {

using test::Bitmaps;
using test::Dib;
using test::Folder;
using test::Le;
using test::Library;

// A 16-bit 5-6-5 DIB (BI_BITFIELDS, the masks after the header) whose pixels are `pixels`, row by row from the bottom.
std::string Dib565(int width, int height, const std::vector<std::uint16_t>& pixels)
{
    const int stride = (width * 2 + 3) / 4 * 4;
    std::string dib = Le(40, 4) + Le(static_cast<std::uint32_t>(width), 4) + Le(static_cast<std::uint32_t>(height), 4) +
                      Le(1, 2) + Le(16, 2) + Le(3, 4) + Le(static_cast<std::uint32_t>(stride * height), 4) +
                      std::string(16, '\0') + Le(0xF800, 4) + Le(0x07E0, 4) + Le(0x001F, 4);
    for (int row = 0; row < height; ++row) {
        std::string line;
        for (int column = 0; column < width; ++column) {
            line += Le(pixels[static_cast<std::size_t>(row * width + column)], 2);
        }
        line.resize(static_cast<std::size_t>(stride), '\0');
        dib += line;
    }
    return dib;
}

std::uint16_t Pixel16(const std::string& dib, int width, int index)
{
    const int stride = (width * 2 + 3) / 4 * 4;
    return U16(dib, static_cast<std::size_t>(52 + index / width * stride + index % width * 2), "a pixel");
}

// A picture of `width` x `height` in mid grey, drawn where `drawn` says.
synchro::Picture Grey(int width, int height, const std::function<bool(int, int)>& drawn)
{
    synchro::Picture p;
    p.width = width;
    p.height = height;
    p.pixels.assign(static_cast<std::size_t>(width * height), synchro::Colour{128, 128, 128});
    p.opaque.assign(p.pixels.size(), 0);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            p.opaque[p.At(x, y)] = drawn(x, y) ? 1 : 0;
        }
    }
    return p;
}

bool OpsOwnShape(const synchro::BitmapSpec& spec);

// Whether the bitmap draws shapes of its own (lettering on transparent, sprites drawn new): it makes its own mask.
bool OwnShape(const synchro::BitmapSpec& spec)
{
    if (synchro::kit::Painted(spec.library, spec.id)) {
        return synchro::kit::PaintedOwnShape(spec.library, spec.id);
    }
    return OpsOwnShape(spec);
}

bool OpsOwnShape(const synchro::BitmapSpec& spec)
{
    return std::any_of(spec.ops.begin(), spec.ops.end(), [](const synchro::Op& op) {
        using synchro::OpKind;
        return (op.kind == OpKind::kText && op.b >= 20) || op.kind == OpKind::kErase || op.kind == OpKind::kArt ||
               op.kind == OpKind::kFill || op.kind == OpKind::kEmote || op.kind == OpKind::kScrollPart ||
               op.kind == OpKind::kBadge || op.kind == OpKind::kDigits || op.kind == OpKind::kSegments;
    });
}

TEST(SynchroArt, GlyphsAndIconsAreWhole)
{
    for (char c = ' '; c <= 'Z'; ++c) {
        const auto& big = synchro::Glyph5x7(c);
        if (!big.empty()) {
            ASSERT_EQ(big.size(), 7U) << c;
            for (const std::string& row : big) {
                EXPECT_EQ(row.size(), 5U) << c;
                EXPECT_EQ(row.find_first_not_of("#."), std::string::npos) << c;
            }
        }
        const auto& small = synchro::Glyph3x5(c);
        if (!small.empty()) {
            ASSERT_EQ(small.size(), 5U) << c;
            for (const std::string& row : small) {
                EXPECT_EQ(row.size(), 3U) << c;
                EXPECT_EQ(row.find_first_not_of("#."), std::string::npos) << c;
            }
        }
    }
    for (const char c : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")) {
        EXPECT_FALSE(synchro::Glyph5x7(c).empty()) << c;
    }
    const std::vector<std::string> names = synchro::IconNames();
    EXPECT_FALSE(names.empty());
    for (const std::string& name : names) {
        // most icons are 13 x 11; the sprites drawn at the game's own small rectangles are smaller, and the NPC
        // menu pictures (32 x 31 keys) 15 x 13
        const auto& rows = synchro::IconRows(name);
        ASSERT_FALSE(rows.empty()) << name;
        EXPECT_LE(rows.size(), 13U) << name;
        for (const std::string& row : rows) {
            EXPECT_EQ(row.size(), rows.front().size()) << name;
            EXPECT_LE(row.size(), 15U) << name;
            EXPECT_EQ(row.find_first_not_of("#+."), std::string::npos) << name;
        }
    }
    EXPECT_TRUE(synchro::IconRows("no such icon").empty());
}

TEST(SynchroArt, PixelArtIsRectangularInThePalette)
{
    const std::vector<std::string> names = synchro::ArtNames();
    EXPECT_GT(names.size(), 60U);
    for (const std::string& name : names) {
        const auto& rows = synchro::ArtRows(name);
        ASSERT_FALSE(rows.empty()) << name;
        for (const std::string& row : rows) {
            EXPECT_EQ(row.size(), rows[0].size()) << name;
            for (const char c : row) {
                synchro::Colour colour;
                EXPECT_TRUE(c == '.' || c == 'X' || synchro::ArtColour(c, colour)) << name << " '" << c << "'";
            }
        }
    }
    synchro::Colour colour;
    EXPECT_FALSE(synchro::ArtColour('?', colour));
    EXPECT_TRUE(synchro::ArtRows("no such art").empty());
}

TEST(SynchroArt, SpecsAreUniqueAndKnowTheirLettersAndIcons)
{
    std::set<std::pair<int, std::uint32_t>> seen;
    for (const synchro::BitmapSpec& spec : synchro::Specs()) {
        EXPECT_TRUE(spec.library == 1 || spec.library == 2) << spec.id;
        EXPECT_TRUE(seen.insert({spec.library, spec.id}).second) << spec.library << "/" << spec.id;
        for (const synchro::Op& op : spec.ops) {
            if (op.kind == synchro::OpKind::kIcon) {
                EXPECT_FALSE(synchro::IconRows(op.text).empty()) << spec.id << " " << op.text;
            }
            if (op.kind == synchro::OpKind::kArt) {
                EXPECT_FALSE(synchro::ArtRows(op.text).empty()) << spec.id << " " << op.text;
            }
            if (op.kind == synchro::OpKind::kText) {
                for (const char c : std::string(op.text)) {
                    EXPECT_TRUE(c == ' ' || !synchro::Glyph5x7(c).empty()) << spec.id << " '" << c << "'";
                }
            }
        }
    }
    EXPECT_TRUE(synchro::SpecOf(2, 999999).ops.empty());
}

TEST(SynchroArt, EveryBitmapKeepsItsSizeAndMask)
{
    // a panel with a hole and a few small sprites beside it
    const auto panel = Grey(120, 90, [](int x, int y) {
        const bool hole = x > 40 && x < 80 && y > 30 && y < 60;
        const bool sprite = x > 100 && y < 10;
        return (x < 96 && !hole) || sprite;
    });
    for (const SynchroTheme& theme : kSynchroThemes) {
        for (const synchro::BitmapSpec& spec : synchro::Specs()) {
            const synchro::Picture out = synchro::Draw(spec.library, spec.id, panel, theme.variant);
            ASSERT_EQ(out.width, panel.width) << spec.id;
            ASSERT_EQ(out.height, panel.height) << spec.id;
            ASSERT_EQ(out.pixels.size(), panel.pixels.size()) << spec.id;
            ASSERT_EQ(out.opaque.size(), panel.opaque.size()) << spec.id;
            if (spec.base == synchro::Base::kScene) { // a title screen fills the whole screen
                EXPECT_EQ(std::count(out.opaque.begin(), out.opaque.end(), 0), 0) << spec.id;
            } else if (!OwnShape(spec)) {
                EXPECT_EQ(out.opaque, panel.opaque) << theme.stem << " " << spec.library << "/" << spec.id;
            }
        }
    }
}

TEST(SynchroArt, EachVariantInItsOwnColours)
{
    const auto panel = Grey(120, 90, [](int x, int y) { return x < 96 || y < 10; });
    const synchro::Picture original = synchro::Draw(2, 101, panel, synchro::Variant::kOriginal);
    const synchro::Picture modern = synchro::Draw(2, 101, panel, synchro::Variant::kModern);
    const synchro::Picture mono = synchro::Draw(2, 101, panel, synchro::Variant::kMono);
    EXPECT_EQ(modern.opaque, original.opaque);
    EXPECT_EQ(mono.opaque, original.opaque);
    bool modernDiffers = false;
    bool coloured = false;
    for (std::size_t i = 0; i < original.pixels.size(); ++i) {
        if (original.opaque[i] == 0) {
            continue;
        }
        const synchro::Colour a = original.pixels[i];
        const synchro::Colour b = modern.pixels[i];
        const synchro::Colour c = mono.pixels[i];
        modernDiffers = modernDiffers || a.r != b.r || a.g != b.g || a.b != b.b;
        coloured = coloured || a.r != a.g || a.g != a.b;
        EXPECT_TRUE(c.r == c.g && c.g == c.b) << i; // Mono: greys only
    }
    EXPECT_TRUE(modernDiffers);
    EXPECT_TRUE(coloured);
}

TEST(SynchroArt, FillsTheOriginalsThinHolesAndLettersOnly)
{
    // gfx002 bitmap 163's caption lies at 24, 2 (200 x 14). A panel with a letter-shaped hole inside the caption, a
    // groove (1 px wide, long) and a window (wide) below it, and a notch from the left edge into it.
    const auto letter = [](int x, int y) { return x >= 30 && x <= 34 && y >= 5 && y <= 10; };
    const auto groove = [](int x, int y) { return x >= 40 && x <= 240 && y == 24; };
    const auto window = [](int x, int y) { return x >= 100 && x <= 124 && y >= 28 && y <= 36; };
    const auto notch = [](int x, int y) { return x <= 26 && y >= 6 && y <= 8; };
    const auto panel =
        Grey(300, 40, [&](int x, int y) { return !letter(x, y) && !groove(x, y) && !window(x, y) && !notch(x, y); });
    for (const SynchroTheme& theme : kSynchroThemes) {
        const synchro::Picture out = synchro::Draw(2, 163, panel, theme.variant);
        EXPECT_TRUE(out.Drawn(32, 7));    // filled: the original's letter does not show through
        EXPECT_TRUE(out.Drawn(150, 24));  // filled: the wooden skin's black groove
        EXPECT_FALSE(out.Drawn(110, 32)); // a window: the mask's own
        EXPECT_FALSE(out.Drawn(10, 7));   // open to the edge: the mask's own
    }
}

TEST(SynchroArt, ReshadesTheCharacterArtKeepingItsMaskAndShading)
{
    // a figure whose tone runs dark to light across it, with a one-pixel black line (a see-through key) inside
    synchro::Picture art;
    art.width = 64;
    art.height = 48;
    art.pixels.assign(static_cast<std::size_t>(art.width * art.height), synchro::Colour{});
    art.opaque.assign(art.pixels.size(), 0);
    for (int y = 4; y < 44; ++y) {
        for (int x = 4; x < 60; ++x) {
            if (x == 30) {
                continue;
            }
            const auto v = static_cast<std::uint8_t>(16 + (x - 4) * 4);
            art.pixels[art.At(x, y)] =
                synchro::Colour{v, static_cast<std::uint8_t>(v / 2), static_cast<std::uint8_t>(255 - v)};
            art.opaque[art.At(x, y)] = 1;
        }
    }
    for (const std::uint32_t id : {141U, 144U, 161U, 168U}) {
        for (const SynchroTheme& theme : kSynchroThemes) {
            const synchro::Picture out = synchro::Draw(1, id, art, theme.variant);
            EXPECT_EQ(out.opaque, art.opaque) << theme.stem << " " << id; // the key exactly, its thin line too
            std::set<int> levels;
            int darkest = 255;
            int lightest = 0;
            for (std::size_t i = 0; i < out.pixels.size(); ++i) {
                if (out.opaque[i] == 0) {
                    continue;
                }
                const synchro::Colour c = out.pixels[i];
                EXPECT_FALSE(c.r == 0 && c.g == 0 && c.b == 0) << i; // never the transparent key
                const int luma = (c.r * 299 + c.g * 587 + c.b * 114) / 1000;
                levels.insert(luma);
                darkest = std::min(darkest, luma);
                lightest = std::max(lightest, luma);
                if (theme.variant == synchro::Variant::kMono) {
                    EXPECT_TRUE(c.r == c.g && c.g == c.b) << i;
                } else if (std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b}) <= 8) {
                    EXPECT_TRUE(c.r == c.g && c.g == c.b) << i; // a grey is neutral, never leaning red
                }
            }
            EXPECT_GE(levels.size(), 12U) << theme.stem << " " << id; // shaded, not a flat silhouette
            EXPECT_LE(darkest, 24) << theme.stem << " " << id;        // the full range, ground to light
            EXPECT_GE(lightest, 180) << theme.stem << " " << id;
        }
    }
}

TEST(SynchroArt, DrawsNewArtNotTheOriginal)
{
    const auto panel = Grey(120, 90, [](int x, int y) { return x < 96 || y < 10; });
    const synchro::Picture out = synchro::Draw(2, 999999, panel);
    EXPECT_EQ(out.opaque, panel.opaque);
    std::set<std::uint32_t> colours;
    for (std::size_t i = 0; i < out.pixels.size(); ++i) {
        if (out.opaque[i] == 0) {
            continue;
        }
        const synchro::Colour c = out.pixels[i];
        colours.insert(static_cast<std::uint32_t>(c.r) << 16 | static_cast<std::uint32_t>(c.g) << 8 | c.b);
        EXPECT_FALSE(c.r == 128 && c.g == 128 && c.b == 128) << i;
    }
    EXPECT_GE(colours.size(), 2U); // the frame and the panel, not one flat fill
}

TEST(SynchroArt, DrawsTheSameEachTime)
{
    const auto panel = Grey(64, 40, [](int x, int y) { return x + y > 6; });
    const synchro::Picture a = synchro::Draw(1, 118, panel);
    const synchro::Picture b = synchro::Draw(1, 118, panel);
    ASSERT_EQ(a.pixels.size(), b.pixels.size());
    EXPECT_EQ(a.opaque, b.opaque);
    for (std::size_t i = 0; i < a.pixels.size(); ++i) {
        ASSERT_TRUE(a.pixels[i].r == b.pixels[i].r && a.pixels[i].g == b.pixels[i].g && a.pixels[i].b == b.pixels[i].b)
            << i;
    }
}

TEST(SynchroDib, KeepsTheTransparentBlackAndDrawsNoOtherBlack)
{
    std::vector<std::uint16_t> pixels(16 * 12, 0x8410); // mid grey, then black (transparent) in one corner
    pixels[0] = 0x0000;
    pixels[1] = 0x0001;
    std::string dib = Dib565(16, 12, pixels);
    const std::string before = dib;
    for (const SynchroTheme& theme : kSynchroThemes) {
        dib = before;
        SynchroDib(dib, 2, 999999, theme.variant);
        ASSERT_EQ(dib.size(), before.size());
        EXPECT_EQ(dib.substr(0, 52), before.substr(0, 52)); // header and masks unchanged
        EXPECT_EQ(Pixel16(dib, 16, 0), 0x0000);
        for (int i = 1; i < 16 * 12; ++i) {
            EXPECT_NE(Pixel16(dib, 16, i), 0x0000) << theme.stem << " " << i;
        }
        EXPECT_NE(dib, before);
    }
}

TEST(SynchroDib, RefusesWhatItCannotRead)
{
    std::string truncated = Dib(4, 4, 7).substr(0, 60);
    EXPECT_THROW(SynchroDib(truncated, 1, 101), AssetError);
    std::string core = Le(12, 4) + std::string(20, '\0');
    EXPECT_THROW(SynchroDib(core, 1, 101), AssetError);
    // 8 bits a pixel: the game's libraries have none
    std::string paletted = Le(40, 4) + Le(4, 4) + Le(1, 4) + Le(1, 2) + Le(8, 2) + Le(0, 4) + Le(4, 4) +
                           std::string(8, '\0') + Le(0, 4) + Le(0, 4) + std::string(4, '\x01');
    EXPECT_THROW(SynchroDib(paletted, 1, 101), AssetError);
}

TEST(SynchroLibrary, SameResourcesIdsAndSizes)
{
    const std::map<std::uint32_t, std::string> bitmaps = {{101, Dib(3, 2, 0x40)}, {102, Dib(400, 130, 0x90)}};
    const std::string egf = Library(test::BitmapTree(bitmaps));
    const std::string out = SynchroLibrary(egf, 1);
    ASSERT_EQ(out.size(), egf.size());
    const auto read = Bitmaps(out);
    ASSERT_EQ(read.size(), bitmaps.size());
    for (const auto& [id, dib] : bitmaps) {
        ASSERT_EQ(read.at(id).size(), dib.size());
        EXPECT_EQ(read.at(id).substr(0, 40), dib.substr(0, 40));
        EXPECT_NE(read.at(id), dib);
    }
    // nothing outside the bitmaps' bytes changed
    std::string masked = out;
    std::string original = egf;
    for (const BitmapResource& resource : BitmapResources(egf)) {
        masked.replace(resource.offset, resource.size, resource.size, '\0');
        original.replace(resource.offset, resource.size, resource.size, '\0');
    }
    EXPECT_EQ(masked, original);
    EXPECT_EQ(SynchroLibrary(egf, 1), out); // reproducible
}

TEST(SynchroIni, NamedForFileThemes)
{
    for (const SynchroTheme& theme : kSynchroThemes) {
        const std::string ini = SynchroIni(theme);
        const std::vector<std::string> lines = {"ThemeName = " + std::string(theme.name) + "\n",
                                                "ThemeAuthor = EO Verity\n",
                                                "ThemeVersion = 2.00\n",
                                                "TargetMajorVersion = 0\n",
                                                "TargetMinorVersion = 3\n",
                                                "[ FONT COLORS :: CHAT LINES ]\n",
                                                "FontColorChatDefault = "};
        for (const std::string& line : lines) {
            EXPECT_NE(ini.find(line), std::string::npos) << theme.stem << " " << line;
        }
    }
    EXPECT_EQ(std::string(kSynchroThemes[0].name), "Synchro: Original");
    EXPECT_EQ(std::string(kSynchroThemes[1].stem), "synchromodern");
    EXPECT_EQ(std::string(kSynchroThemes[2].stem), "synchromono");
}

TEST(WriteSynchro, ThreeThemesFromTheClientsLibraries)
{
    Folder folder;
    const std::filesystem::path gfx = folder.path() / "gfx";
    std::filesystem::create_directories(gfx);
    EXPECT_THROW(WriteSynchro(gfx), AssetError);
    for (const char* name : {"gfx001.egf", "gfx002.egf"}) {
        WriteBytes(gfx / name, Library(test::BitmapTree({{101, Dib(2, 2, 0x55)}})));
    }
    EXPECT_EQ(WriteSynchro(gfx), 6U);
    for (const SynchroTheme& theme : kSynchroThemes) {
        const std::filesystem::path themes = gfx / "themes";
        const std::string stem = theme.stem;
        EXPECT_EQ(ReadBytes(themes / (stem + "001.egf")),
                  SynchroLibrary(ReadBytes(gfx / "gfx001.egf"), 1, theme.variant));
        EXPECT_EQ(ReadBytes(themes / (stem + "002.egf")),
                  SynchroLibrary(ReadBytes(gfx / "gfx002.egf"), 2, theme.variant));
        EXPECT_EQ(ReadBytes(themes / (stem + "000.ini")), SynchroIni(theme));
    }
}

} // namespace
} // namespace verity::tools::assets
