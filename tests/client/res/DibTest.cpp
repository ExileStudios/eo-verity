#include <verity/res/Dib.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

using verity::res::DibError;
using verity::res::DibImage;
using verity::res::ParseBmpFile;
using verity::res::ParsePackedDib;

namespace {

void Put32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
}

void Put16(std::vector<std::uint8_t>& b, std::size_t at, std::uint16_t v)
{
    b[at] = static_cast<std::uint8_t>(v);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
}

std::vector<std::uint8_t> Header(int width, int height, int bpp, std::uint32_t compression)
{
    std::vector<std::uint8_t> b(40, 0);
    Put32(b, 0, 40);
    Put32(b, 4, static_cast<std::uint32_t>(width));
    Put32(b, 8, static_cast<std::uint32_t>(height));
    Put16(b, 12, 1);
    Put16(b, 14, static_cast<std::uint16_t>(bpp));
    Put32(b, 16, compression);
    return b;
}

} // namespace

TEST_CASE("16 bpp BI_BITFIELDS bottom-up: rows flipped, masks read, stride padded")
{
    std::vector<std::uint8_t> dib = Header(3, 2, 16, 3);
    const std::uint32_t masks[3] = {0xF800, 0x07E0, 0x001F};
    for (std::uint32_t m : masks) {
        dib.resize(dib.size() + 4);
        Put32(dib, dib.size() - 4, m);
    }
    // stride = 8 bytes (3 pixels * 2 bytes = 6, padded to 8). Bottom row first.
    const std::uint16_t bottom[3] = {0x0001, 0x0002, 0x0003};
    const std::uint16_t top[3] = {0xF800, 0x07E0, 0x001F};
    for (const auto* row : {bottom, top}) {
        for (int x = 0; x < 3; ++x) {
            dib.resize(dib.size() + 2);
            Put16(dib, dib.size() - 2, row[x]);
        }
        dib.resize(dib.size() + 2);
    }
    DibImage image;
    REQUIRE(ParsePackedDib(dib, image) == DibError::None);
    CHECK(image.width == 3);
    CHECK(image.height == 2);
    CHECK(image.stride == 8);
    CHECK(image.red_mask == 0xF800);
    CHECK(image.green_mask == 0x07E0);
    const auto pixel = [&](int x, int y) {
        const std::uint8_t* p = image.Pixel(x, y);
        return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
    };
    CHECK(pixel(0, 0) == 0xF800);
    CHECK(pixel(2, 0) == 0x001F);
    CHECK(pixel(1, 1) == 0x0002);
}

TEST_CASE("16 bpp BI_RGB means 555")
{
    std::vector<std::uint8_t> dib = Header(2, 1, 16, 0);
    dib.resize(dib.size() + 4);
    DibImage image;
    REQUIRE(ParsePackedDib(dib, image) == DibError::None);
    CHECK(image.red_mask == 0x7C00);
    CHECK(image.green_mask == 0x03E0);
    CHECK(image.blue_mask == 0x001F);
}

TEST_CASE("24 bpp top-down keeps row order")
{
    std::vector<std::uint8_t> dib = Header(1, -2, 24, 0);
    const std::uint8_t rows[2][4] = {{1, 2, 3, 0}, {4, 5, 6, 0}};
    for (const auto& row : rows)
        dib.insert(dib.end(), row, row + 4);
    DibImage image;
    REQUIRE(ParsePackedDib(dib, image) == DibError::None);
    CHECK(image.Pixel(0, 0)[2] == 3);
    CHECK(image.Pixel(0, 1)[0] == 4);
}

TEST_CASE("bad input is reported")
{
    DibImage image;
    CHECK(ParsePackedDib(std::vector<std::uint8_t>(10, 0), image) == DibError::TooSmall);
    CHECK(ParsePackedDib(Header(2, 2, 8, 0), image) == DibError::UnsupportedFormat);
    CHECK(ParsePackedDib(Header(2, 2, 24, 1), image) == DibError::UnsupportedFormat);
    CHECK(ParsePackedDib(Header(4, 4, 32, 0), image) == DibError::Truncated);
}

TEST_CASE("BMP file: pixels read from bfOffBits")
{
    std::vector<std::uint8_t> file(14, 0);
    file[0] = 'B';
    file[1] = 'M';
    std::vector<std::uint8_t> dib = Header(1, 1, 32, 0);
    file.insert(file.end(), dib.begin(), dib.end());
    file.resize(file.size() + 6); // gap before the pixels
    Put32(file, 10, static_cast<std::uint32_t>(file.size()));
    file.insert(file.end(), {10, 20, 30, 0});
    DibImage image;
    REQUIRE(ParseBmpFile(file, image) == DibError::None);
    CHECK(image.Pixel(0, 0)[0] == 10);
    CHECK(image.Pixel(0, 0)[2] == 30);
}
