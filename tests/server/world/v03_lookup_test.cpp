// #item and #npc, in the in-process world (the live twin: verity-flow v03's AdminLookup): A-V03-PAIRS's S7, ADMIN
// CONFIRM with what only the server knows, from a drop file the test writes (pub/dtd001.edf, Npcvalues.cpp).
#include "world/Game.h"
#include "world/Protocol.h"

#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

#include <fstream>

namespace verity::test {
namespace {

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

int at(const std::string& d, std::size_t from, std::size_t width)
{
    return from + width <= d.size() ? static_cast<int>(eo::DecodeNumber(d.substr(from, width))) : -1;
}

// Npc 1 drops item 1 at 16000 of 64000 (25 %, shown as 2500 hundredths) and item 2 at 640 (1 %, 100); it spawns
// twice on map 1, at one spot.
World::Options Lookups()
{
    World::Options o;
    o.clients.v0329 = true;
    o.data.items = {{"Fang", {}, {}}, {"Scale", {}, {}}, {"Last", {}, {}}};
    o.data.npcs = {{"Snake", {{"npc_type", 1}, {"hp", 10}}, {}}};
    o.data.maps[1].npcs = {NpcSpawn{6, 6, 1, 7, 1, 2}};
    o.prepareFolder = [](const std::filesystem::path& root) {
        const std::string drops = "EDF" + n(1, 2) + n(2, 2) + n(1, 2) + n(1, 3) + n(1, 3) + n(16000, 2) + n(2, 2) +
                                  n(1, 3) + n(2, 3) + n(640, 2);
        std::ofstream(root / "pub" / "dtd001.edf", std::ios::binary) << drops;
    };
    // NOLINTNEXTLINE(clang-analyzer-core.StackAddressEscape): MSVC's std::function points into its own buffer
    return o;
}

struct Confirmed {
    int kind = 0;
    std::vector<std::pair<int, int>> drops; // (npc or item, rate in hundredths of a percent)
    std::string rest;
};

Confirmed Lookup(InGame& p, int kind, int id)
{
    p.client->send(OP_ADMIN, AC_GET, n(kind, 1) + n(id, 2));
    const std::string d = p.client->expect(OP_ADMIN, AC_CONFIRM).data;
    Confirmed c;
    c.kind = at(d, 0, 1);
    const int count = at(d, 1, 1);
    for (int i = 0; i < count; ++i) {
        c.drops.emplace_back(at(d, 2 + 4 * static_cast<std::size_t>(i), 2),
                             at(d, 4 + 4 * static_cast<std::size_t>(i), 2));
    }
    c.rest = d.substr(std::min(d.size(), 2 + 4 * static_cast<std::size_t>(std::max(count, 0))));
    return c;
}

TEST(WorldV03Lookup, ItemGetsItsDropsAndEmptyShopQuestGatherAndChestLists)
{
    World world(Lookups());
    InGame p = Join(world, "look", {}, 0, 3, 29);
    const Confirmed item = Lookup(p, 1, 1);
    EXPECT_EQ(item.kind, 1);
    EXPECT_EQ(item.drops, (std::vector<std::pair<int, int>>{{1, 2500}}));
    // three empty name lists (crafts, sellers, quests), then 0 gather spots and 0 chests
    EXPECT_EQ(eo::Hex(item.rest), eo::Hex(n(0, 1) + n(0, 1) + n(0, 1) + n(0, 2) + n(0, 2)));
}

TEST(WorldV03Lookup, NpcGetsItsDropsAndItsSpawnMapsAndSpots)
{
    World world(Lookups());
    InGame p = Join(world, "looknp", {}, 0, 3, 29);
    const Confirmed npc = Lookup(p, 2, 1);
    EXPECT_EQ(npc.kind, 2);
    EXPECT_EQ(npc.drops, (std::vector<std::pair<int, int>>{{1, 2500}, {2, 100}}));
    ASSERT_EQ(npc.rest.size(), 4U);
    EXPECT_EQ(at(npc.rest, 0, 2), 1) << "one spawn map";
    EXPECT_GE(at(npc.rest, 2, 2), 1) << "its spots";
}

TEST(WorldV03Lookup, AnUnknownKindAndTheSwitchOffGetNoReplyAndKeepTheConnection)
{
    World::Options o = Lookups();
    o.v03.itemLookup = false;
    World world(o);
    InGame p = Join(world, "lookof", {}, 0, 3, 29);
    p.client->send(OP_ADMIN, AC_GET, n(1, 1) + n(1, 2));
    EXPECT_TRUE(Only(p.client->during(kActionGapTicks), OP_ADMIN, AC_CONFIRM).empty());
    p.client->send(OP_ADMIN, AC_GET, n(3, 1) + n(1, 2));
    EXPECT_TRUE(Only(p.client->during(kActionGapTicks), OP_ADMIN, AC_CONFIRM).empty());
    EXPECT_FALSE(p.client->closed());
}

} // namespace
} // namespace verity::test
