// The release's fonts (Fonts.h) and their comparison (FontCompare.h): a face moved into Arial's cell, the renamed
// Wine face, and, where verity_fontgen and the cached free fonts are there (Windows; no download is made), that the
// fonts are drawn the same every time and that the control characters' advances (0-31 and 127) are the font files'
// own, not Windows' text processing's (which can answer differently from one run to the next on the same machine).
#include "FontCompare.h"
#include "Fonts.h"

#include "test_folder.h"

#include "verity/tools/Text.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>

namespace verity::release::fonts {
namespace {

using tools::test::Folder;

const fs::path& Repo()
{
    static const fs::path repo = fs::path(reinterpret_cast<const char8_t*>(VERITY_SOURCE_ROOT));
    return repo;
}

void Put(std::string& out, std::int32_t value)
{
    for (unsigned shift = 0; shift < 32U; shift += 8U) {
        out += static_cast<char>((static_cast<std::uint32_t>(value) >> shift) & 0xFFU);
    }
}

std::int32_t At(const std::string& bytes, std::size_t at)
{
    std::uint32_t value = 0;
    for (std::size_t i = 4; i-- > 0;) {
        value = value << 8U | static_cast<unsigned char>(bytes[at + i]);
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
        pixels.replace(2 * static_cast<std::size_t>(inkRow), 4, "\1\1\1\1");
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
    std::size_t at = cell + 20 + std::size_t{65} * 16;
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

// The LGPL's text is the repository's own copy, pinned, so no build fetches it; other bytes or an unpinned name stop.
TEST(ReleaseFonts, AVerbatimFileMustBeItsPinnedBytes)
{
    const std::string lgpl = tools::ReadFile(Repo() / "tools" / "release" / "lgpl-2.1.txt");
    EXPECT_EQ(Verbatim("LICENSE-Wine-fonts.txt", lgpl), lgpl);
    EXPECT_THROW(Verbatim("LICENSE-Wine-fonts.txt", lgpl + "\n"), std::runtime_error);
    EXPECT_THROW(Verbatim("source/Wine-LICENSE", lgpl), std::runtime_error);
    EXPECT_THROW(Verbatim("source/unpinned.txt", lgpl), std::runtime_error);
}

TEST(ReleaseFonts, TheRestStopsAtAVerbatimFileOfOtherBytes)
{
    Folder folder;
    std::vector<std::string> asked;
    const auto from = [&asked](const std::string& name) {
        asked.push_back(name);
        return std::string("not the pinned bytes");
    };
    EXPECT_THROW(WriteRest(folder.path() / "fonts", Repo(), from), std::runtime_error);
    EXPECT_EQ(asked, std::vector<std::string>{"LICENSE-Wine-fonts.txt"});
    EXPECT_FALSE(fs::exists(folder.path() / "fonts" / "LICENSE-Wine-fonts.txt"));
}

// The SHA-256 of "abc" and of "def": two made-up faces' bytes.
constexpr const char* kAbc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
constexpr const char* kDef = "cb8379ac2098aa165029e3938a51da0bcecfc008fd6795f401178647f96c5b34";

TEST(ReleaseFonts, TakenFacesAreExactlyTheListedOnes)
{
    Folder folder;
    folder.write("faces/A-7.eofont", "abc");
    folder.write("faces/B-7.eofont", "def");
    folder.write("faces/README.txt", "not a face");
    const fs::path faces = folder.path() / "faces";
    const std::string list = std::string(kAbc) + "  A-7.eofont\r\n" + kDef + "  B-7.eofont\n";
    EXPECT_TRUE(FaceProblems(faces, list).empty());

    folder.write("out/Old-9.eofont", "stale");
    folder.write("out/README.txt", "kept");
    const fs::path out = folder.path() / "out";
    TakeFaces(out, faces, list);
    EXPECT_EQ(tools::ReadFile(out / "A-7.eofont"), "abc");
    EXPECT_EQ(tools::ReadFile(out / "B-7.eofont"), "def");
    EXPECT_FALSE(fs::exists(out / "Old-9.eofont"));
    EXPECT_EQ(tools::ReadFile(out / "README.txt"), "kept");
}

TEST(ReleaseFonts, AFaceOfOtherBytesAMissingOneOrAnUnlistedOneIsRefused)
{
    Folder folder;
    folder.write("faces/A-7.eofont", "abd");
    folder.write("faces/C-7.eofont", "abc");
    const fs::path faces = folder.path() / "faces";
    const std::string list = std::string(kAbc) + "  A-7.eofont\n" + kDef + "  B-7.eofont\n";
    const std::vector<std::string> problems = FaceProblems(faces, list);
    ASSERT_EQ(problems.size(), 3U);
    EXPECT_NE(problems[0].find("A-7.eofont: other bytes"), std::string::npos);
    EXPECT_NE(problems[1].find("C-7.eofont: not a face the list names"), std::string::npos);
    EXPECT_NE(problems[2].find("B-7.eofont: missing"), std::string::npos);

    EXPECT_THROW(TakeFaces(folder.path() / "out", faces, list), std::runtime_error);
    EXPECT_FALSE(fs::exists(folder.path() / "out"));
    EXPECT_FALSE(FaceProblems(folder.path() / "nowhere", list).empty());
}

TEST(ReleaseFonts, TheFacesListIsTheWindowsReleasesFiftySixFaces)
{
    const std::string list = tools::ReadFile(Repo() / "tools" / "release" / "faces.sha256");
    std::size_t lines = 0;
    for (const char c : list) {
        lines += c == '\n' ? 1 : 0;
    }
    EXPECT_EQ(lines, 56U);
    EXPECT_NE(list.find("  MS_Sans_Serif-8.eofont\n"), std::string::npos);
    EXPECT_NE(list.find("  Arial-20-bold.eofont\n"), std::string::npos);
}

// --- the drawn fonts ----------------------------------------------------------------------------------------------

constexpr std::array<int, 33> kControls = [] {
    std::array<int, 33> codes{};
    for (int c = 0; c < 32; ++c) {
        codes[static_cast<std::size_t>(c)] = c;
    }
    codes[32] = 127;
    return codes;
}();

std::uint32_t Big(const std::string& b, std::size_t at, int bytes)
{
    std::uint32_t value = 0;
    for (int i = 0; i < bytes; ++i) {
        value = value << 8U | static_cast<unsigned char>(b[at + static_cast<std::size_t>(i)]);
    }
    return value;
}

std::uint32_t Little(const std::string& b, std::size_t at, int bytes)
{
    std::uint32_t value = 0;
    for (int i = bytes; i-- > 0;) {
        value = value << 8U | static_cast<unsigned char>(b[at + static_cast<std::size_t>(i)]);
    }
    return value;
}

std::size_t TableAt(const std::string& ttf, const std::string& tag)
{
    for (std::uint32_t i = 0; i < Big(ttf, 4, 2); ++i) {
        if (ttf.compare(12 + 16 * i, 4, tag) == 0) {
            return Big(ttf, 12 + 16 * i + 8, 4);
        }
    }
    throw std::runtime_error("no " + tag + " table");
}

// Each code point's advance in font units, from the font's cmap (format 4, Windows Unicode) and hmtx; a code point
// the cmap does not map is glyph 0.
std::uint32_t TrueTypeAdvance(const std::string& ttf, int code)
{
    const std::size_t cmap = TableAt(ttf, "cmap");
    std::optional<std::size_t> subtable;
    for (std::size_t i = 0; i < Big(ttf, cmap + 2, 2); ++i) {
        if (Big(ttf, cmap + 4 + 8 * i, 2) == 3 && Big(ttf, cmap + 6 + 8 * i, 2) == 1) {
            subtable = cmap + Big(ttf, cmap + 8 + 8 * i, 4);
        }
    }
    if (!subtable.has_value() || Big(ttf, *subtable, 2) != 4) {
        ADD_FAILURE() << "the font has no format 4 Windows Unicode cmap";
        return 0;
    }
    const std::size_t segments = Big(ttf, *subtable + 6, 2) / 2;
    const std::size_t ends = *subtable + 14;
    const std::size_t starts = *subtable + 16 + 2 * segments;
    const std::size_t deltas = *subtable + 16 + 4 * segments;
    const std::size_t ranges = *subtable + 16 + 6 * segments;
    std::uint32_t glyph = 0;
    for (std::size_t i = 0; i < segments; ++i) {
        const auto c = static_cast<std::uint32_t>(code);
        if (Big(ttf, starts + 2 * i, 2) <= c && c <= Big(ttf, ends + 2 * i, 2)) {
            const std::uint32_t delta = Big(ttf, deltas + 2 * i, 2);
            const std::uint32_t range = Big(ttf, ranges + 2 * i, 2);
            if (range == 0) {
                glyph = (c + delta) & 0xFFFFU;
            } else {
                const std::size_t offset = range + 2 * static_cast<std::size_t>(c - Big(ttf, starts + 2 * i, 2));
                const std::uint32_t found = Big(ttf, ranges + 2 * i + offset, 2);
                glyph = found != 0 ? (found + delta) & 0xFFFFU : 0;
            }
            break;
        }
    }
    const std::uint32_t metrics = Big(ttf, TableAt(ttf, "hhea") + 34, 2);
    return Big(ttf, TableAt(ttf, "hmtx") + 4 * static_cast<std::size_t>(std::min(glyph, metrics - 1)), 2);
}

std::vector<int> Advances(const std::string& eofont)
{
    std::size_t at = 8;
    at += 1U + static_cast<unsigned char>(eofont[at]) + 4U + 1U + 5U * 4U;
    std::vector<int> out;
    for (int c = 0; c < 256; ++c) {
        out.push_back(static_cast<int>(Little(eofont, at, 4)));
        at += 16 + Little(eofont, at + 8, 4) * Little(eofont, at + 12, 4);
    }
    return out;
}

struct Strike {
    unsigned first = 0;
    unsigned last = 0;
    unsigned defaultChar = 0;
    std::vector<unsigned> widths;
    unsigned width(int code) const
    {
        const auto c = static_cast<unsigned>(code);
        return widths[(first <= c && c <= last ? c : defaultChar) - first];
    }
};

// Each strike of a .fon's FONT resources (Windows 2.x and 3.x font files: a 118- or 148-byte header, then the
// character table).
std::vector<Strike> RasterStrikes(const std::string& fon)
{
    const std::uint32_t ne = Little(fon, 0x3C, 4);
    const std::uint32_t table = ne + Little(fon, ne + 0x24, 2);
    const std::uint32_t shift = Little(fon, table, 2);
    std::size_t at = table + 2;
    std::vector<Strike> out;
    for (;;) {
        const std::uint32_t kind = Little(fon, at, 2);
        const std::uint32_t count = Little(fon, at + 2, 2);
        if (kind == 0) {
            return out;
        }
        at += 8;
        for (std::uint32_t i = 0; i < count; ++i, at += 12) {
            const std::size_t offset = static_cast<std::size_t>(Little(fon, at, 2)) << shift;
            if (kind != 0x8008) { // RT_FONT
                continue;
            }
            Strike strike;
            strike.first = static_cast<unsigned char>(fon[offset + 95]);
            strike.last = static_cast<unsigned char>(fon[offset + 96]);
            strike.defaultChar = strike.first + static_cast<unsigned char>(fon[offset + 97]);
            const bool v3 = Little(fon, offset, 2) >= 0x300;
            const std::size_t widthsAt = offset + (v3 ? 148 : 118);
            for (unsigned c = 0; c <= strike.last - strike.first; ++c) {
                strike.widths.push_back(Little(fon, widthsAt + static_cast<std::size_t>(v3 ? 6 : 4) * c, 2));
            }
            out.push_back(std::move(strike));
        }
    }
}

class FontsDrawn : public ::testing::Test {
protected:
    static void SetUpTestSuite()
    {
        const fs::path fontgen = Repo() / "build" / "client-native-release" / "verity_fontgen.exe";
        const fs::path cache = Repo() / "out" / "release-cache";
#ifndef _WIN32
        skip_ = "verity_fontgen draws through Windows' GDI";
        return;
#endif
        if (!fs::is_regular_file(fontgen)) {
            skip_ = "needs build/client-native-release/verity_fontgen.exe";
            return;
        }
        for (const Source* source : {&kWine, &kLiberation}) {
            if (!fs::is_regular_file(cache / source->name)) {
                skip_ = std::string("needs out/release-cache/") + source->name + " (verity-release downloads it)";
                return;
            }
        }
        const fs::path scratch = fs::temp_directory_path() / "verity-release-fonts-drawn";
        fs::remove_all(scratch);
        for (const char* run : {"first", "second"}) {
            const fs::path out = scratch / run;
            Make(out, fontgen, Repo(), [](std::string_view) {});
            std::map<std::string, std::string> faces;
            for (const auto& entry : fs::directory_iterator(out)) {
                if (entry.path().extension() == ".eofont") {
                    faces[tools::AsUtf8(entry.path().filename().string())] = tools::ReadFile(entry.path());
                }
            }
            draws_.push_back(std::move(faces));
        }
        fs::remove_all(scratch);
    }

    void SetUp() override
    {
        if (!skip_.empty()) {
            GTEST_SKIP() << skip_;
        }
    }

    static fs::path Work() { return Repo() / "out" / "release-cache" / "fonts-work"; }

    static inline std::string skip_;
    static inline std::vector<std::map<std::string, std::string>> draws_;
};

TEST_F(FontsDrawn, TwoDrawsAreTheSameBytes)
{
    EXPECT_EQ(draws_[0].size(), 56U);
    EXPECT_EQ(draws_[0], draws_[1]);
}

TEST_F(FontsDrawn, ArialsControlsAreLiberationsOwnAdvances)
{
    for (const std::string style : {"Regular", "Bold"}) {
        const std::string ttf = tools::ReadFile(Work() / ("LiberationSans-" + style + ".ttf"));
        const std::uint32_t em = Big(ttf, TableAt(ttf, "head") + 18, 2);
        for (int size = 7; size <= 20; ++size) {
            const std::string name = "Arial-" + std::to_string(size) + (style == "Bold" ? "-bold" : "") + ".eofont";
            const auto ppem = static_cast<std::uint32_t>((size * 96 + 36) / 72); // MulDiv(size, 96, 72)
            const std::vector<int> got = Advances(draws_[0].at(name));
            for (const int code : kControls) {
                const std::uint32_t units = TrueTypeAdvance(ttf, code);
                EXPECT_EQ(got[static_cast<std::size_t>(code)], static_cast<int>((units * ppem + em / 2) / em))
                    << name << " character " << code;
            }
        }
    }
}

TEST_F(FontsDrawn, MsSansSerifsControlsAreItsWidthTables)
{
    // GDI draws a size from one of the three strikes, scaled by a whole number, and bold one pixel wider. The strike
    // and scale are the ones that give every printable ASCII character its drawn advance; a control character then
    // has its own width in that strike's table or, outside the strike's range, the default character's.
    const std::vector<Strike> strikes = RasterStrikes(tools::ReadFile(Work() / "sserife-vs.fon"));
    ASSERT_EQ(strikes.size(), 3U);
    for (const auto& [name, data] : draws_[0]) {
        if (!name.starts_with("MS_Sans_Serif-")) {
            continue;
        }
        const std::vector<int> got = Advances(data);
        const int bold = name.ends_with("-bold.eofont") ? 1 : 0;
        std::optional<std::pair<const Strike*, int>> fit;
        for (const Strike& strike : strikes) {
            for (int scale = 1; scale <= 3 && !fit; ++scale) {
                bool all = true;
                for (int c = 32; c < 127; ++c) {
                    all = all && got[static_cast<std::size_t>(c)] == scale * static_cast<int>(strike.width(c)) + bold;
                }
                if (all) {
                    fit = {&strike, scale};
                }
            }
        }
        ASSERT_TRUE(fit) << name << ": no strike and scale give its printable advances";
        for (const int code : kControls) {
            EXPECT_EQ(got[static_cast<std::size_t>(code)],
                      fit->second * static_cast<int>(fit->first->width(code)) + bold)
                << name << " character " << code;
        }
    }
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
