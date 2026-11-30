// The graphics libraries the game opens (docs/client/ADAPTATIONS.md, platform table, "Reading the large data files"):
// a synthetic .egf this test writes is opened with LoadLibraryA and its bitmaps loaded with LoadFromResourceID, as the
// game's Timer1 slots do. The other case runs only when VERITY_ASSETS points at a folder holding the user's own 0.0.28
// data (gfx/*.egf); the data is never in the repository, so on a machine without it that case reports itself skipped.
#include "PeBuilder.h"

#include <vcl.h>

#include <Graphics.hpp>

#include <verity/res/Dib.h>
#include <verity/res/PeResources.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

std::vector<std::uint8_t> ReadAll(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A 24-bit bottom-up 2 x 2 DIB (each row padded to 8 bytes): the top row blue, the bottom row red.
std::vector<std::uint8_t> TwoRows()
{
    std::vector<std::uint8_t> dib(40, 0);
    verity::test::PeBuilder::Put32(dib, 0, 40);
    verity::test::PeBuilder::Put32(dib, 4, 2);
    verity::test::PeBuilder::Put32(dib, 8, 2);
    verity::test::PeBuilder::Put16(dib, 12, 1);
    verity::test::PeBuilder::Put16(dib, 14, 24);
    const std::uint8_t red[] = {0x00, 0x00, 0xFF, 0x00, 0x00, 0xFF, 0x00, 0x00};
    const std::uint8_t blue[] = {0xFF, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00};
    dib.insert(dib.end(), std::begin(red), std::end(red)); // the file's first row is the picture's bottom one
    dib.insert(dib.end(), std::begin(blue), std::end(blue));
    return dib;
}

} // namespace

TEST_CASE("a graphics library opens with LoadLibraryA and gives its bitmaps to LoadFromResourceID")
{
    std::filesystem::create_directories("verity-egf-test");
    verity::test::PeBuilder builder;
    builder.Add(101, TwoRows());
    {
        const std::vector<std::uint8_t> image = builder.Build();
        std::ofstream("verity-egf-test/gfx901.egf", std::ios::binary)
            .write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
        std::ofstream("verity-egf-test/gfx902.egf", std::ios::binary) << "not a library";
    }

    // The game names its libraries with backslashes (Fileprotection.cpp): either separator opens the file.
    HMODULE library = LoadLibraryA(".\\verity-egf-test\\gfx901.egf");
    REQUIRE(library != nullptr);
    // The game keeps the handle in an int (SEMANTICS.md #21).
    const auto handle = static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(library));
    Graphics::TBitmap bitmap;
    bitmap.LoadFromResourceID(handle, 101);
    CHECK(bitmap.Width == 2);
    CHECK(bitmap.Height == 2);
    // TColor is 0x00BBGGRR; the top row is the DIB's last.
    CHECK((static_cast<int>(bitmap.Canvas->Pixels[0][0]) & 0xF8F8F8) == 0xF80000);
    CHECK((static_cast<int>(bitmap.Canvas->Pixels[1][1]) & 0xF8F8F8) == 0x0000F8);
    // A bitmap the library does not have raises EResNotFound, as the VCL did.
    CHECK_THROWS_AS(bitmap.LoadFromResourceID(handle, 102), Classes::EResNotFound);

    // The handle is a small positive number (platform/src/legacy/Runtime.h, AddModule), so the game's `(int)library`
    // keeps all of it on any pointer width: 64-bit native builds included.
    const auto value = reinterpret_cast<std::uintptr_t>(library);
    CHECK(value > 0);
    CHECK(value <= static_cast<std::uintptr_t>(INT32_MAX));
    const int as_int = static_cast<int>(value); // what `(int)library` holds
    Graphics::TBitmap again;
    again.LoadFromResourceID(static_cast<unsigned>(as_int), 101);
    CHECK(again.Width == 2);

    // A second library has its own number; a freed number names no library until a load reuses it.
    HMODULE second = LoadLibraryA("./verity-egf-test/gfx901.egf");
    REQUIRE(second != nullptr);
    CHECK(second != library);
    CHECK(FreeLibrary(library));
    CHECK_FALSE(FreeLibrary(library));
    CHECK_THROWS_AS(again.LoadFromResourceID(handle, 101), Classes::EResNotFound);
    HMODULE reused = LoadLibraryA("./verity-egf-test/gfx901.egf");
    CHECK(reused == library);
    CHECK(FreeLibrary(reused));
    CHECK(FreeLibrary(second));

    CHECK(LoadLibraryA("./verity-egf-test/gfx903.egf") == nullptr); // no such file
    CHECK(LoadLibraryA("./verity-egf-test/gfx902.egf") == nullptr); // not a PE file
    std::error_code ignored;
    std::filesystem::remove_all("verity-egf-test", ignored);
}

TEST_CASE("every RT_BITMAP in the user's .egf files parses" * doctest::skip(std::getenv("VERITY_ASSETS") == nullptr))
{
    const std::filesystem::path gfx = std::filesystem::path(std::getenv("VERITY_ASSETS")) / "gfx";
    REQUIRE(std::filesystem::is_directory(gfx));
    int files = 0;
    int bitmaps = 0;
    for (const auto& entry : std::filesystem::directory_iterator(gfx)) {
        if (entry.path().extension() != ".egf")
            continue;
        ++files;
        verity::res::PeResources resources(ReadAll(entry.path()));
        INFO(entry.path().string());
        REQUIRE(resources.error() == verity::res::PeError::None);
        for (std::uint16_t id : resources.Ids(verity::res::kResourceTypeBitmap)) {
            verity::res::DibImage image;
            CHECK(verity::res::ParsePackedDib(resources.Find(verity::res::kResourceTypeBitmap, id), image) ==
                  verity::res::DibError::None);
            ++bitmaps;
        }
    }
    MESSAGE("egf files: " << files << ", bitmaps: " << bitmaps);
    CHECK(files == 25);
    CHECK(bitmaps == 15580);
}
