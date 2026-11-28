#include "Artwork.h"
#include "Number.h"
#include "Png.h"

#include "verity/tools/Text.h"

#include <gtest/gtest.h>

#include <cstdint>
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

// ---------------------------------------------------------------- the .ico packer

// A PNG's first bytes with its IHDR size, and `tail` after them.
std::string FakePng(std::uint32_t w, std::uint32_t h, const std::string& tail = "data")
{
    std::string b("\x89PNG\r\n\x1a\n", 8);
    b += std::string("\0\0\0\x0dIHDR", 8);
    for (const std::uint32_t v : {w, h}) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            b += static_cast<char>((v >> shift) & 0xFF);
        }
    }
    return b + tail;
}

std::uint32_t Le(const std::string& b, std::size_t at, int bytes)
{
    std::uint32_t v = 0;
    for (int i = bytes - 1; i >= 0; --i) {
        v = (v << 8) | static_cast<unsigned char>(b[at + static_cast<std::size_t>(i)]);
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
        images.push_back({n, FakePng(i % 2 ? 16 : 32, 16, n + ".")});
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

TEST(BrandingFrame, SizesTheMatAndFooterFromTheScreenshot)
{
    // 1200 x 1000: mat round(26.4) = 26, footer round(72.8) = 73, wordmark round(43.8) = 44, caption round(15.33)
    const FramePage page = MakeFrame({1200, 1000}, "file:///shot.png", "a &middot; b");
    EXPECT_EQ(page.width, 1252);
    EXPECT_EQ(page.height, 1099);
    EXPECT_NE(page.html.find("html,body{margin:0;width:1252px;height:1099px;overflow:hidden}\n"), std::string::npos);
    EXPECT_NE(page.html.find(".shot{position:absolute;left:25px;top:25px;"), std::string::npos);
    EXPECT_NE(page.html.find("box-shadow:0 10px 31px rgba"), std::string::npos);
    EXPECT_NE(page.html.find("top:1026px;height:73px;"), std::string::npos);
    EXPECT_NE(page.html.find(".cap{font:500 15px/1 "), std::string::npos);
    EXPECT_NE(page.html.find(".foot img{height:44px;display:block}"), std::string::npos);
    EXPECT_NE(page.html.find("<img src=\"file:///shot.png\">"), std::string::npos);
    EXPECT_NE(page.html.find("<div class=\"cap\">a &middot; b</div>"), std::string::npos);
    EXPECT_TRUE(page.html.ends_with("</body></html>"));
    // a small shot keeps the 24 px mat and the 13 px caption
    const FramePage small = MakeFrame({16, 16}, "u", "");
    EXPECT_EQ(small.width, 64);
    EXPECT_EQ(small.height, 107);
    EXPECT_NE(small.html.find(".cap{font:500 14px/1 "), std::string::npos);
}

// ---------------------------------------------------------------- the committed artwork

std::string Committed(const std::string& path)
{
    return verity::tools::ReadFile(std::filesystem::path(VERITY_SOURCE_ROOT) / "branding" / path);
}

TEST(BrandingArtwork, RegeneratesEveryCommittedSvgByteForByte)
{
    const std::vector<GeneratedFile> files = Artwork();
    EXPECT_EQ(files.size(), 25u);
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
