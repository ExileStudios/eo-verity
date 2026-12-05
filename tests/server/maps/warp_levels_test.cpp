// A-WARPLEVELS: a map file's bytes with its warp levels cleared (src/maps/WarpLevels.h). The whole server's use of
// it, with [game] ignore_warp_levels, is world_tests WorldWarpLevels.*.
#include "maps/WarpLevels.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <vector>

namespace {

using verity::maps::ChangedMapId;
using verity::maps::ClearWarpLevels;
using verity::maps::MapId;

// EO_EncodeNumber: base 253, each digit + 1, padded with 254.
std::string n(int value, int width)
{
    std::string out;
    for (int i = 0; i < width; ++i) {
        if (value > 0 || i == 0) {
            out += static_cast<char>(value % 253 + 1);
            value /= 253;
        } else {
            out += static_cast<char>(254);
        }
    }
    return out;
}

struct Warp {
    int x, y, level;
};

// An EMF as Mapcontrol.cpp LoadMap reads it: the header with the id (high, low), one npc spawn, one door key, one
// chest spawn, a row of two special tiles, the warps by row (one row each here), then `tail` (the graphics layers
// that follow in a real file).
std::string Emf(int high, int low, const std::vector<Warp>& warps, const std::string& tail = "layers")
{
    std::string header(46, static_cast<char>(254));
    header.replace(0, 3, "EMF");
    header.replace(3, 2, n(high, 2));
    header.replace(5, 2, n(low, 2));
    std::string out = header;
    out += n(1, 1) + n(2, 1) + n(3, 1) + n(1, 2) + n(7, 1) + n(1, 2) + n(1, 1);            // npc spawn
    out += n(1, 1) + n(5, 1) + n(5, 1) + n(9, 2);                                          // door key
    out += n(1, 1) + n(1, 1) + n(1, 1) + n(0, 2) + n(0, 1) + n(1, 2) + n(60, 2) + n(1, 3); // chest spawn
    out += n(1, 1) + n(4, 1) + n(2, 1) + n(1, 1) + n(1, 1) + n(2, 1) + n(1, 1);            // special tiles
    out += n(static_cast<int>(warps.size()), 1);
    for (const Warp& w : warps) {
        out += n(w.y, 1) + n(1, 1) + n(w.x, 1) + n(2, 2) + n(1, 1) + n(1, 1) + n(w.level, 1) + n(0, 2);
    }
    return out + tail;
}

TEST(WarpLevels, EveryWarpLosesItsLevelAndTheFileItsId)
{
    std::string file = Emf(1234, 567, {{1, 2, 5}, {3, 4, 0}, {6, 7, 250}});
    const std::string original = file;
    ASSERT_TRUE(ClearWarpLevels(file));
    const MapId changed = ChangedMapId({1234, 567});
    EXPECT_EQ(file, Emf(changed.high, changed.low, {{1, 2, 0}, {3, 4, 0}, {6, 7, 0}}));
    EXPECT_EQ(file.size(), original.size()) << "the size the server sends with the id stays the file's";
}

TEST(WarpLevels, AFileWithoutALevelledWarpIsLeftAsItIs)
{
    for (const std::string& file : {Emf(1, 1, {}), Emf(1, 1, {{1, 1, 0}, {2, 2, 0}})}) {
        std::string copy = file;
        EXPECT_FALSE(ClearWarpLevels(copy));
        EXPECT_EQ(copy, file);
    }
}

TEST(WarpLevels, ClearingTwiceChangesNothingMore)
{
    std::string file = Emf(10, 20, {{1, 2, 9}});
    ASSERT_TRUE(ClearWarpLevels(file));
    const std::string once = file;
    EXPECT_FALSE(ClearWarpLevels(file));
    EXPECT_EQ(file, once);
}

TEST(WarpLevels, AFileThatIsNotEmfOrIsCutShortIsLeftAsItIs)
{
    const std::string whole = Emf(1, 1, {{1, 2, 5}, {3, 4, 6}}, "");
    for (std::size_t cut = 0; cut < whole.size(); ++cut) {
        std::string file = whole.substr(0, cut);
        EXPECT_FALSE(ClearWarpLevels(file)) << "cut at " << cut;
        EXPECT_EQ(file, whole.substr(0, cut));
    }
    std::string notEmf = whole;
    notEmf[0] = 'X';
    EXPECT_FALSE(ClearWarpLevels(notEmf));
    std::string full = whole;
    EXPECT_TRUE(ClearWarpLevels(full)) << "the whole file, with nothing after its warps";
}

TEST(WarpLevels, TheChangedIdIsNeverTheOriginalAndAlwaysTheSame)
{
    for (int high = 0; high < 253 * 253; high += 7) {
        const MapId original{high, 4321};
        const MapId changed = ChangedMapId(original);
        EXPECT_NE(changed, original);
        EXPECT_GE(changed.high, 0);
        EXPECT_LT(changed.high, 253 * 253) << "two bytes hold it";
        EXPECT_EQ(changed, ChangedMapId(original));
    }
    EXPECT_NE(ChangedMapId({253 * 253 - 1, 0}), (MapId{253 * 253 - 1, 0}));
}

} // namespace
