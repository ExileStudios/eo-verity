#include "PeBuilder.h"

#include <verity/res/PeResources.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

using verity::res::kResourceTypeBitmap;
using verity::res::PeError;
using verity::res::PeResources;
using verity::test::PeBuilder;

TEST_CASE("finds RT_BITMAP resources by integer id")
{
    PeBuilder builder;
    builder.Add(101, {1, 2, 3});
    builder.Add(205, {9, 8, 7, 6});
    PeResources resources(builder.Build());
    REQUIRE(resources.error() == PeError::None);
    const auto first = resources.Find(kResourceTypeBitmap, 101);
    REQUIRE(first.size() == 3);
    CHECK(first[0] == 1);
    CHECK(first[2] == 3);
    const auto second = resources.Find(kResourceTypeBitmap, 205);
    REQUIRE(second.size() == 4);
    CHECK(second[3] == 6);
    CHECK(resources.Find(kResourceTypeBitmap, 102).empty());
    CHECK(resources.Find(3, 101).empty());
    CHECK(resources.Ids(kResourceTypeBitmap) == std::vector<std::uint16_t>{101, 205});
}

TEST_CASE("rejects files that are not PE images")
{
    CHECK(PeResources({}).error() == PeError::TooSmall);
    CHECK(PeResources(std::vector<std::uint8_t>(64, 0)).error() == PeError::NoDosHeader);
    std::vector<std::uint8_t> mz(256, 0);
    mz[0] = 'M';
    mz[1] = 'Z';
    mz[0x3C] = 0x80;
    CHECK(PeResources(mz).error() == PeError::NoPeHeader);
}

TEST_CASE("a truncated resource section is reported, not read past")
{
    PeBuilder builder;
    builder.Add(1, std::vector<std::uint8_t>(32, 0xAB));
    std::vector<std::uint8_t> image = builder.Build();
    image.resize(image.size() - 40);
    PeResources resources(std::move(image));
    CHECK(resources.Find(kResourceTypeBitmap, 1).empty());
}
