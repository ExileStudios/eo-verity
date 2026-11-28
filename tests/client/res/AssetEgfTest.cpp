// Runs only when VERITY_ASSETS points at a folder holding the user's own 0.0.28 data (gfx/*.egf). The data is never
// in the repository, so on a machine without it the test reports itself skipped.
#include <verity/res/Dib.h>
#include <verity/res/PeResources.h>

#include <doctest/doctest.h>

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

} // namespace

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
