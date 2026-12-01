#include "Artwork.h"
#include "Face.h"
#include "Frame.h"
#include "Number.h"
#include "Png.h"
#include "Sfnt.h"

#include "verity/tools/Sha256.h"
#include "verity/tools/Text.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace verity::branding;

// ---------------------------------------------------------------- numbers

TEST(BrandingNumber, RoundsToOneDecimalTiesToEvenWithoutTrailingZero)
{
    // ties: 0.25, 0.75, 1.25 are exact in binary; 0.05, 0.15, 0.35, 0.95, 123.45, 99.95 are just above or below
    const std::vector<std::pair<double, const char*>> cases{
        {0.25, "0.2"},
        {0.75, "0.8"},
        {1.25, "1.2"},
        {-0.25, "-0.2"},
        {0.05, "0.1"},
        {0.15, "0.1"},
        {0.35, "0.3"},
        {0.95, "0.9"},
        {123.45, "123.5"},
        {99.95, "100"},
        {-99.95, "-100"},
        {10.0, "10"},
        {100.0, "100"},
        {0.5, "0.5"},
        {2.96, "3"},
        {-2.96, "-3"},
        {1234567.891, "1234567.9"},
        {0.0, "0"},
        {-0.0, "0"},
        {-0.04, "0"},
        {1e-9, "0"},
        {-1e-9, "0"},
    };
    for (const auto& [v, text] : cases) {
        EXPECT_EQ(Num(v), text) << v;
    }
}

TEST(BrandingNumber, ShortestKeepsAFraction)
{
    EXPECT_EQ(Shortest(600.0), "600.0");
    EXPECT_EQ(Shortest(1200 * 0.62), "744.0");
    EXPECT_EQ(Shortest(1198.5), "1198.5");
    EXPECT_EQ(Shortest(.55), "0.55");
    EXPECT_EQ(Shortest(0.95), "0.95");
    EXPECT_EQ(Shortest(RoundTo(44.0 / 34, 3)), "1.294");
    EXPECT_EQ(Shortest(RoundTo(6.6 / 31, 3)), "0.213");
}

TEST(BrandingNumber, RoundsWholeTiesToEven)
{
    EXPECT_EQ(RoundHalfEven(2.5), 2);
    EXPECT_EQ(RoundHalfEven(3.5), 4);
    EXPECT_EQ(RoundHalfEven(-2.5), -2);
    EXPECT_EQ(RoundHalfEven(0.5), 0);
    EXPECT_EQ(RoundHalfEven(1.5), 2);
    EXPECT_EQ(RoundHalfEven(26.4), 26);
    EXPECT_EQ(RoundHalfEven(72.8), 73);
}

// ---------------------------------------------------------------- the face

// Every word of the strip has its glyphs (the labels in SemiBold, the lines in Medium); a character with none is
// refused, not dropped
TEST(BrandingFace, SetsTheStripsWordsAndRefusesTheRest)
{
    for (const std::string_view text : StripTexts()) {
        EXPECT_TRUE(Typesettable(InterMedium(), text)) << text;
        EXPECT_TRUE(Typesettable(InterSemiBold(), text)) << text;
    }
    EXPECT_FALSE(Typesettable(InterMedium(), "Q"));
    EXPECT_FALSE(Typesettable(InterMedium(), "Play \xE2\x80\x94 host"));
    EXPECT_THROW(Typeset(InterMedium(), "Quit", 18), std::runtime_error);
    EXPECT_EQ(Utf32("a\xC2\xB7\xE2\x80\x94"), (std::u32string{U'a', U'·', U'—'}));
    EXPECT_THROW(Utf32("\xC2"), std::runtime_error);
    EXPECT_THROW(Utf32("\x80"), std::runtime_error);
}

// Typeset scales the font units to the cap height, puts the cap line at y 0, and adds each pair's kerning and the
// tracking (a fraction of the cap height) between letters, not after the last
TEST(BrandingFace, ScalesKernsAndTracksInFontUnits)
{
    const std::array<FaceGlyph, 3> glyphs{{
        {U'A', 600, "M0 0L300 -700L600 0Z"},
        {U'V', 600, "M0 -700L300 0L600 -700Z"},
        {U' ', 250, ""},
    }};
    const std::array<KernPair, 1> kerning{{{U'A', U'V', -100}}};
    const Face face{"test", 1000, 700, glyphs, kerning};
    const SetLine av = Typeset(face, "AV", 7);
    EXPECT_EQ(av.d, "M0 7L3 0L6 7ZM5 0L8 7L11 0Z");
    EXPECT_DOUBLE_EQ(av.width, 11.0);
    // tracking 0.1 of the cap height: 70 font units between letters
    const SetLine spaced = Typeset(face, "A A", 14, 0.1);
    EXPECT_EQ(spaced.d, "M0 14L6 0L12 14ZM19.8 14L25.8 0L31.8 14Z");
    EXPECT_DOUBLE_EQ(spaced.width, 31.8);
}

// Inter's own variants keep the capital I (cv08, with serifs), the lowercase l (cv05, with a tail) and the figure 1
// apart: three different outlines, the I more than a bar, the l curved
TEST(BrandingFace, CapitalILowercaseLAndOneAreDistinct)
{
    for (const Face* face : {&InterMedium(), &InterSemiBold()}) {
        const auto outline = [&](char32_t c) {
            for (const FaceGlyph& g : face->glyphs) {
                if (g.c == c) {
                    return std::string(g.d);
                }
            }
            return std::string();
        };
        const std::string i = outline(U'I');
        const std::string l = outline(U'l');
        const std::string one = outline(U'1');
        ASSERT_FALSE(i.empty());
        ASSERT_FALSE(l.empty());
        ASSERT_FALSE(one.empty());
        EXPECT_NE(i, l);
        EXPECT_NE(i, one);
        EXPECT_NE(l, one);
        EXPECT_GT(std::count(i.begin(), i.end(), 'L'), 4) << "the I is a plain bar";
        EXPECT_NE(l.find('Q'), std::string::npos) << "the l has no tail";
    }
}

// With Inter's TTFs at hand (VERITY_INTER_FONTS names extras/ttf/ of Inter-4.1.zip), the committed outlines are
// what the fonts give, byte for byte
TEST(BrandingFace, InterOutlinesComeFromThePinnedFonts)
{
    const char* dir = std::getenv("VERITY_INTER_FONTS");
    if (dir == nullptr) {
        GTEST_SKIP() << "VERITY_INTER_FONTS is not set";
    }
    std::vector<Sfnt> fonts;
    fonts.reserve(kInterFonts.size());
    for (const PinnedFont& pin : kInterFonts) {
        std::string bytes = verity::tools::ReadFile(std::filesystem::path(dir) / std::string(pin.file));
        ASSERT_EQ(verity::tools::Sha256Hex(bytes), pin.sha256);
        fonts.emplace_back(std::move(bytes));
    }
    std::vector<LoadedFont> loaded;
    loaded.reserve(fonts.size());
    for (std::size_t i = 0; i < fonts.size(); ++i) {
        loaded.push_back({kInterFonts[i], &fonts[i]});
    }
    std::u32string characters = U"Il1";
    for (const std::string_view text : StripTexts()) {
        characters += Utf32(text);
    }
    const std::string committed =
        verity::tools::ReadFile(std::filesystem::path(VERITY_SOURCE_ROOT) / "tools" / "branding" / "InterOutlines.cpp");
    EXPECT_TRUE(FaceSource(loaded, characters) == committed);
}

// ---------------------------------------------------------------- the .ico packer

// A PNG's first bytes with its IHDR size, and `tail` after them.
std::string FakePng(std::uint32_t w, std::uint32_t h, const std::string& tail = "data")
{
    std::string b("\x89PNG\r\n\x1a\n", 8);
    b += std::string("\0\0\0\x0dIHDR", 8);
    for (const std::uint32_t v : {w, h}) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            b += static_cast<char>((v >> static_cast<unsigned>(shift)) & 0xFFU);
        }
    }
    return b + tail;
}

std::uint32_t Le(const std::string& b, std::size_t at, int bytes)
{
    std::uint32_t v = 0;
    for (int i = bytes - 1; i >= 0; --i) {
        v = (v << 8U) | static_cast<unsigned char>(b[at + static_cast<std::size_t>(i)]);
    }
    return v;
}

TEST(BrandingIco, WritesTheDirectorySortedByWidthThenEachPngAsItIs)
{
    const std::string big = FakePng(256, 256, "big");
    const std::string a16 = FakePng(16, 16, "first sixteen");
    const std::string b16 = FakePng(16, 16, "second");
    const std::string w32 = FakePng(32, 24, "x");
    const std::string ico = PackIco({{"big", big}, {"a16", a16}, {"w32", w32}, {"b16", b16}});

    ASSERT_EQ(ico.size(), 6 + 16 * 4 + big.size() + a16.size() + b16.size() + w32.size());
    EXPECT_EQ(Le(ico, 0, 2), 0u);
    EXPECT_EQ(Le(ico, 2, 2), 1u);
    EXPECT_EQ(Le(ico, 4, 2), 4u);
    // by width; the two 16s keep their order
    const std::vector<const std::string*> order{&a16, &b16, &w32, &big};
    const std::vector<std::pair<unsigned, unsigned>> sides{{16, 16}, {16, 16}, {32, 24}, {0, 0}};
    std::size_t offset = 6 + 16 * 4;
    for (std::size_t i = 0; i < order.size(); ++i) {
        const std::size_t e = 6 + 16 * i;
        EXPECT_EQ(Le(ico, e, 1), sides[i].first) << i;
        EXPECT_EQ(Le(ico, e + 1, 1), sides[i].second) << i;
        EXPECT_EQ(Le(ico, e + 2, 1), 0u);
        EXPECT_EQ(Le(ico, e + 3, 1), 0u);
        EXPECT_EQ(Le(ico, e + 4, 2), 1u);
        EXPECT_EQ(Le(ico, e + 6, 2), 32u);
        EXPECT_EQ(Le(ico, e + 8, 4), order[i]->size());
        EXPECT_EQ(Le(ico, e + 12, 4), offset);
        EXPECT_EQ(ico.substr(offset, order[i]->size()), *order[i]) << i;
        offset += order[i]->size();
    }
}

TEST(BrandingIco, KeepsTheOrderOfImagesOfOneWidth)
{
    // enough images that a sort which is not stable reorders them
    std::vector<IcoImage> images;
    for (int i = 0; i < 64; ++i) {
        const std::string n = std::to_string(i);
        images.push_back({n, FakePng(i % 2 != 0 ? 16 : 32, 16, n + ".")});
    }
    const std::string ico = PackIco(images);
    std::vector<int> order;
    for (std::size_t e = 0; e < images.size(); ++e) {
        const std::size_t offset = Le(ico, 6 + 16 * e + 12, 4);
        const std::size_t size = Le(ico, 6 + 16 * e + 8, 4);
        const std::string tail = ico.substr(offset + 24, size - 25);
        order.push_back(std::stoi(tail));
    }
    std::vector<int> expected;
    for (int i = 1; i < 64; i += 2) {
        expected.push_back(i);
    }
    for (int i = 0; i < 64; i += 2) {
        expected.push_back(i);
    }
    EXPECT_EQ(order, expected);
}

TEST(BrandingIco, RefusesASideOver256)
{
    EXPECT_THROW(PackIco({{"wide", FakePng(257, 16)}}), std::runtime_error);
    EXPECT_THROW(PackIco({{"tall", FakePng(16, 300)}}), std::runtime_error);
    try {
        PackIco({{"a.png", FakePng(16, 16)}, {"b.png", FakePng(512, 512)}});
        FAIL() << "a 512 x 512 PNG was packed";
    } catch (const std::runtime_error& e) {
        EXPECT_STREQ(e.what(), "b.png: 512x512 is larger than 256");
    }
}

TEST(BrandingIco, RefusesAFileThatIsNotAPng)
{
    std::string badSignature = FakePng(16, 16);
    badSignature[1] = 'Q';
    std::string noIhdr = FakePng(16, 16);
    noIhdr[12] = 'X';
    for (const std::string& bytes : {badSignature, noIhdr, std::string("<svg/>"), std::string()}) {
        try {
            PackIco({{"x.png", bytes}});
            FAIL() << "not a PNG, packed";
        } catch (const std::runtime_error& e) {
            EXPECT_STREQ(e.what(), "x.png: not a PNG");
        }
    }
}

// ---------------------------------------------------------------- the frame

bool Has(const FramePage& page, const std::string& text)
{
    return page.html.find(text) != std::string::npos;
}

// A real terminal's columns: a long line wraps at exactly `cols` characters (UTF-8 code points), a tab goes to the
// next multiple of 8, \r and the other control characters are not shown, and one final newline ends the last line
TEST(BrandingFrame, TerminalLinesWrapAtTheColumnsAsATerminalDoes)
{
    EXPECT_EQ(TerminalLines("abcdefghij\n", 4), (std::vector<std::string>{"abcd", "efgh", "ij"}));
    EXPECT_EQ(TerminalLines("abcd\r\nx", 4), (std::vector<std::string>{"abcd", "x"}));
    EXPECT_EQ(TerminalLines("a\tb", 20), (std::vector<std::string>{"a       b"}));
    EXPECT_EQ(TerminalLines("\x01$ ls\n\n", 10), (std::vector<std::string>{"$ ls", ""}));
    EXPECT_EQ(TerminalLines("\xE2\x80\xA6\xE2\x80\xA6\xE2\x80\xA6", 2),
              (std::vector<std::string>{"\xE2\x80\xA6\xE2\x80\xA6", "\xE2\x80\xA6"}));
    EXPECT_THROW(TerminalLines("x", 0), std::runtime_error);
}

// --chrome terminal: the window is sized from the columns (Roboto Mono 13 px), the lines and the 56 px shadow pad;
// the title bar has the tool's icon and the title; the cursor follows the prompt; no caption, no wordmark
TEST(BrandingFrame, ATerminalWindowIsSizedFromItsColumnsAndLines)
{
    FrameOptions o;
    o.tool = "dbtool";
    o.title = "eo@verity: ~/world <ssh>";
    o.cols = 100;
    o.prompt = "eo@verity:~/world$ ";
    const FramePage page = MakeTerminalFrame(o, "1\n2\n3\n4\n5\n6\n7\n8\n9\n");
    // 112 + 14 + 100 x 7.80127 = 906.13 -> 907; 112 + 29 + 13 + 10 x 16
    EXPECT_EQ(page.width, 907);
    EXPECT_EQ(page.height, 314);
    EXPECT_TRUE(Has(page, "html,body{margin:0;background:transparent}"));
    EXPECT_TRUE(Has(page, ".win{position:relative;border-radius:10px;overflow:hidden;"));
    EXPECT_TRUE(
        Has(page, "box-shadow:0 0 0 .5px rgba(0,0,0,.55),0 22px 56px rgba(0,0,0,.42),0 6px 16px rgba(0,0,0,.22)"));
    EXPECT_TRUE(Has(page, ".lights{position:absolute;left:9px;display:flex;gap:8px;z-index:2}"));
    EXPECT_TRUE(Has(page, ".lights i{display:block;width:12px;height:12px;"));
    EXPECT_TRUE(Has(page, ".bar{height:28px;background:#383838;"));
    EXPECT_TRUE(Has(page, "font:600 13px/1 Inter,"));
    EXPECT_TRUE(Has(page, ".win{background:#1E1E1E;"));
    EXPECT_TRUE(Has(page, "font:400 13px/16px \"Roboto Mono\",Menlo,Consolas,monospace;color:#E6E6E6;"));
    EXPECT_TRUE(Has(page, "width:100ch;white-space:pre;min-height:160px}"));
    EXPECT_TRUE(
        Has(page, "<img src=\"../icons/verity-dbtool/verity-dbtool-32.svg\"><span>eo@verity: ~/world &lt;ssh&gt;"));
    EXPECT_TRUE(Has(page, "<pre>\n1\n2\n"));
    EXPECT_TRUE(Has(page, "\n9\neo@verity:~/world$ <span class=\"cur\"> </span></pre>"));
    EXPECT_FALSE(Has(page, "wordmark"));
    EXPECT_FALSE(Has(page, "class=\"cap\""));
    // a long line wraps, and so does a cursor with no column left; the default title is the program's
    FrameOptions narrow;
    narrow.cols = 4;
    const FramePage wrapped = MakeTerminalFrame(narrow, "abcdefgh");
    EXPECT_EQ(wrapped.height, 112 + 29 + 13 + 3 * 16);
    EXPECT_TRUE(Has(wrapped, "<pre>\nabcd\nefgh\n<span class=\"cur\"> </span></pre>"));
    EXPECT_TRUE(Has(wrapped, "<img src=\"../icons/verity-server/verity-server-32.svg\"><span>verity-server</span>"));
    // --rows: at least that many
    narrow.rows = 6;
    EXPECT_EQ(MakeTerminalFrame(narrow, "ab").height, 112 + 29 + 13 + 6 * 16);
    // a client terminal shows the favicon
    narrow.tool = "client";
    EXPECT_TRUE(Has(MakeTerminalFrame(narrow, "ab"), "<img src=\"../favicon.svg\"><span>verity-client</span>"));
}

// --chrome browser: a tab strip with the favicon tab, back, forward and reload, and the omnibox with --url (default
// localhost:8080) above the screenshot, which is never scaled; --chrome none: the screenshot alone (a phone's)
TEST(BrandingFrame, ABrowserWindowHoldsTheScreenshotAtItsSize)
{
    FrameOptions o;
    o.chrome = Chrome::Browser;
    const FramePage page = MakeImageFrame(o, {1280, 800}, "file:///C:/raw/town.png");
    EXPECT_EQ(page.width, 1392);
    EXPECT_EQ(page.height, 993);
    EXPECT_TRUE(Has(page, ".strip{height:40px;background:#DFE3E8;"));
    EXPECT_TRUE(Has(page, "<div class=\"tab\"><img src=\"../favicon.svg\"><span class=\"t\">EO Verity</span>"));
    EXPECT_TRUE(Has(page, "background:#EEF1F5;"));
    EXPECT_TRUE(Has(page, "<span class=\"u\">localhost:8080</span>"));
    EXPECT_TRUE(Has(page, "<path d=\"M19 12H5M11 6l-6 6 6 6\"/>"));             // back
    EXPECT_TRUE(Has(page, "<path d=\"M5 12h14M13 6l6 6-6 6\"/>"));              // forward
    EXPECT_TRUE(Has(page, "<path d=\"M20 11a8 8 0 1 0-2.3 5.7M20 5v6h-6\"/>")); // reload
    EXPECT_TRUE(Has(page, ".page{display:block;width:1280px;height:800px}"));
    EXPECT_TRUE(Has(page, "<img class=\"page\" src=\"file:///C:/raw/town.png\"></div></div></body></html>"));
    EXPECT_FALSE(Has(page, "8078"));
    EXPECT_FALSE(Has(page, "wordmark"));
    o.url = "play.example.org/?a=1&b=2";
    o.title = "Town";
    o.tool = "assets";
    const FramePage other = MakeImageFrame(o, {640, 480}, "u");
    EXPECT_TRUE(Has(other, "<span class=\"u\">play.example.org/?a=1&amp;b=2</span>"));
    EXPECT_TRUE(Has(other, "<img src=\"../icons/verity-assets/verity-assets-32.svg\"><span class=\"t\">Town</span>"));

    FrameOptions phone;
    phone.chrome = Chrome::None;
    const FramePage bare = MakeImageFrame(phone, {915, 412}, "file:///p.png");
    EXPECT_EQ(bare.width, 915);
    EXPECT_EQ(bare.height, 412);
    EXPECT_TRUE(Has(bare, "img{display:block;width:915px;height:412px}"));
    EXPECT_FALSE(Has(bare, "class=\"win\""));
    phone.chrome = Chrome::Terminal;
    EXPECT_THROW(MakeImageFrame(phone, {1, 1}, "u"), std::runtime_error);
}

TEST(BrandingFrame, TheToolIsOneOfTheFamily)
{
    EXPECT_EQ(ToolProgram("worldtool"), "verity-worldtool");
    EXPECT_EQ(ToolProgram("client"), "verity-client");
    EXPECT_THROW(ToolProgram("eoserv"), std::runtime_error);
    FrameOptions o;
    o.tool = "web";
    EXPECT_THROW(MakeTerminalFrame(o, "x"), std::runtime_error);
}

// ---------------------------------------------------------------- the committed artwork

std::string Committed(const std::string& path)
{
    return verity::tools::ReadFile(std::filesystem::path(VERITY_SOURCE_ROOT) / "branding" / path);
}

TEST(BrandingArtwork, RegeneratesEveryCommittedSvgByteForByte)
{
    const std::vector<GeneratedFile> files = Artwork();
    EXPECT_EQ(files.size(), 26u);
    for (const GeneratedFile& file : files) {
        EXPECT_TRUE(file.text == Committed(file.path)) << file.path << " differs from the committed file";
    }
}

TEST(BrandingArtwork, RegeneratesTheReleaseHeaderTemplate)
{
    const GeneratedFile file = ReleaseHeaderTemplate();
    EXPECT_EQ(file.path, "release/release-header-template.svg");
    EXPECT_TRUE(file.text == Committed(file.path));
    // a release's header is the template with its version and title
    const GeneratedFile release = ReleaseHeader("1.3.0");
    EXPECT_EQ(release.path, "release/release-header-1.3.0.svg");
    EXPECT_TRUE(release.text == file.text);
    EXPECT_NE(ReleaseHeader("1.4.0-RELEASE").text.find("<title>EO Verity 1.4.0-RELEASE</title>"), std::string::npos);
    EXPECT_THROW(ReleaseHeader("2.0.0-rc1"), std::runtime_error);
    EXPECT_FALSE(DrawableVersion("v1"));
}

} // namespace
