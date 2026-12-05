// In the game, in the in-process world: A-WARPLEVELS, [game] ignore_warp_levels. A level-0 player steps onto a warp
// that asks for level 5. Off (the default): the original's refusal, no warp. On: the warp to the other map, whose id
// in the warp request is the changed one, and the file the server hands out for it carries that id and no warp level,
// so a client's own check of the level (Ctrl_game.cpp, from the map file) passes as well.
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Mapcontrol.h"
#include "Packets.h"
#include "Playercommand.h"

#include "maps/WarpLevels.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

namespace verity::test {
namespace {

constexpr int kRight = 3;
constexpr int kWarpType_MapSwitch = 2; // Packets.cpp WarpType_MapSwitch

// Map 1 with a warp at (4, 2) to map 2's (1, 1) for level 5 and up, and one at (4, 3) to the same for every level;
// map 2 with a warp back for level 7 and up. Each file has the id (1, 1) (EncodeMap).
WorldData TwoMaps()
{
    WorldData data;
    data.maps[1].warps = {WarpSpec{4, 2, 2, 1, 1, 5}, WarpSpec{4, 3, 2, 1, 1, 0}};
    data.maps[2] = MapSpec{};
    data.maps[2].warps = {WarpSpec{0, 0, 1, 1, 1, 7}};
    return data;
}

const std::map<std::string, std::string>& besideTheWarp()
{
    static const std::map<std::string, std::string> fields{{"nav_map", "1"}, {"nav_x", "3"}, {"nav_y", "2"}};
    return fields;
}

// The level of the warp at (x, y) in a map file's bytes, as MapController::LoadMapFile (both clients) and
// MapContainer::LoadMap read it; -1 when the file has no warp there.
int WarpLevelInFile(const std::string& emf, int x, int y)
{
    auto n = [&](std::size_t at, std::size_t w) { return static_cast<int>(eo::DecodeNumber(emf.substr(at, w))); };
    std::size_t at = 46;
    at += 1 + 8 * static_cast<std::size_t>(n(at, 1));  // npc spawns
    at += 1 + 4 * static_cast<std::size_t>(n(at, 1));  // door keys
    at += 1 + 12 * static_cast<std::size_t>(n(at, 1)); // chest spawns
    for (const std::size_t record : {std::size_t{2}, std::size_t{8}}) {
        const int rows = n(at, 1);
        at += 1;
        for (int row = 0; row < rows; ++row) {
            const int rowY = n(at, 1);
            const int count = n(at + 1, 1);
            at += 2;
            for (int i = 0; i < count; ++i, at += record) {
                if (record == 8 && rowY == y && n(at, 1) == x) {
                    return n(at + 5, 1);
                }
            }
        }
    }
    return -1;
}

// The bytes MAP GET and WELCOME AGREE send for a map (Packets.cpp: ReadRawFile): map 1, the start map, from the
// copy LoadMap kept; any other from maps/<id>.emf as it is asked for (server.ini's memorymap is off).
std::string ServedFile(World& world, int mapId)
{
    return world.gui().map_control->ReadRawFile(mapId).str();
}

TEST(WorldWarpLevels, OffALevelledWarpRefusesALowerPlayerAsTheOriginal)
{
    World::Options o;
    o.data = TwoMaps();
    World world(o);
    InGame p = Join(world, "wloff", besideTheWarp());
    Refresh(world, p);
    const auto answers = Step(world, p, kRight, 3, 2);
    EXPECT_TRUE(Only(answers, OP_MAP, AC_REQUEST).empty()) << "level 0 < 5: no warp";
    const std::string served = ServedFile(world, 1);
    EXPECT_EQ(served, EncodeMap(o.data.maps.at(1))) << "the file is served as it is on disk";
    EXPECT_EQ(WarpLevelInFile(served, 4, 2), 5);
    EXPECT_EQ(world.gui().map_control->GetWarpLevelReq(1, 4, 2), 5);
}

TEST(WorldWarpLevels, OffAWarpWithoutALevelStillTakesThePlayer)
{
    World::Options o;
    o.data = TwoMaps();
    World world(o);
    InGame p = Join(world, "wlfree", {{"nav_map", "1"}, {"nav_x", "3"}, {"nav_y", "3"}});
    Refresh(world, p);
    const auto warps = Only(Step(world, p, kRight, 3, 3), OP_MAP, AC_REQUEST);
    ASSERT_EQ(warps.size(), 1U);
    // the original's id of map 2, (1, 1)
    EXPECT_EQ(eo::DecodeNumber(warps[0].data.substr(3, 2)), 1U);
    EXPECT_EQ(eo::DecodeNumber(warps[0].data.substr(5, 2)), 1U);
}

TEST(WorldWarpLevels, OnTheSameWarpTakesThePlayerAndEveryFileServedHasNoLevelAndAChangedId)
{
    World::Options o;
    o.ignoreWarpLevels = true;
    o.data = TwoMaps();
    World world(o);
    InGame p = Join(world, "wlon", besideTheWarp());
    Refresh(world, p);
    const auto warps = Only(Step(world, p, kRight, 3, 2), OP_MAP, AC_REQUEST);
    ASSERT_EQ(warps.size(), 1U) << "the levelled warp takes a level-0 player";
    const std::string& d = warps[0].data; // type, map (2), id (2, 2), size (3), session (2)
    EXPECT_EQ(eo::DecodeNumber(d.substr(0, 1)), static_cast<unsigned long>(kWarpType_MapSwitch));
    EXPECT_EQ(eo::DecodeNumber(d.substr(1, 2)), 2U);
    const maps::MapId changed = maps::ChangedMapId({1, 1});
    EXPECT_NE(changed, (maps::MapId{1, 1}));
    EXPECT_EQ(eo::DecodeNumber(d.substr(3, 2)), static_cast<unsigned long>(changed.high));
    EXPECT_EQ(eo::DecodeNumber(d.substr(5, 2)), static_cast<unsigned long>(changed.low));
    // the file a client downloads for map 2 (MAP GET, Packets.cpp: ReadRawFile): the id the warp named, the size it
    // named, and the warp back without its level
    const std::string served = ServedFile(world, 2);
    EXPECT_EQ(eo::DecodeNumber(served.substr(3, 2)), static_cast<unsigned long>(changed.high));
    EXPECT_EQ(eo::DecodeNumber(served.substr(5, 2)), static_cast<unsigned long>(changed.low));
    EXPECT_EQ(eo::DecodeNumber(d.substr(7, 3)), served.size());
    EXPECT_EQ(served.size(), EncodeMap(o.data.maps.at(2)).size());
    EXPECT_EQ(WarpLevelInFile(served, 0, 0), 0);
    EXPECT_EQ(WarpLevelInFile(ServedFile(world, 1), 4, 2), 0);
    // the server's own map, and the file on disk untouched
    EXPECT_EQ(world.gui().map_control->GetWarpLevelReq(2, 0, 0), 0);
    EXPECT_EQ(world.gui().map_control->maps[1].checksum_high, changed.high);
    std::ifstream disk(world.root() / "maps" / "00002.emf", std::ios::binary);
    const std::string onDisk{std::istreambuf_iterator<char>(disk), std::istreambuf_iterator<char>()};
    EXPECT_EQ(onDisk, EncodeMap(o.data.maps.at(2)));
}

TEST(WorldWarpLevels, OnAMapWithoutALevelledWarpKeepsItsBytesAndItsId)
{
    World::Options o;
    o.ignoreWarpLevels = true;
    o.data.maps[1].warps = {WarpSpec{4, 3, 1, 1, 1, 0}};
    World world(o);
    EXPECT_EQ(ServedFile(world, 1), EncodeMap(o.data.maps.at(1)))
        << "a client holding the original file downloads nothing";
}

TEST(WorldWarpLevels, OnAMapReadAgainByTheAdminsReloadStaysWithoutLevels)
{
    World::Options o;
    o.ignoreWarpLevels = true;
    o.data = TwoMaps();
    World world(o);
    ASSERT_TRUE(world.gui().map_control->ReloadMap(1)); // what $r map runs (Packets.cpp)
    EXPECT_EQ(world.gui().map_control->GetWarpLevelReq(1, 4, 2), 0);
    EXPECT_EQ(world.gui().map_control->maps[0].checksum_high, maps::ChangedMapId({1, 1}).high);
}

} // namespace
} // namespace verity::test
