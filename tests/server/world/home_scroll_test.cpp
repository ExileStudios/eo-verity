// A teleport scroll with no map of its own (the Scroll of Recall), Player_Warp's own guard and the inn's night, in the
// in-process world: A-SCROLLHOME, A-WARPGUARD and A-INNSLEEP. The scroll takes its reader to the inn's spawn, and the
// original reads the map of that spawn without the range check it makes for the scroll's own map: a reader whose
// home is past the inns of pub/din001.eid read maps[-2]. That is the crash of eshost on Dec 3 2026 (SIGSEGV in
// Player_HandlePacket, ITEM DO, a 0.3.29K bot reading a Scroll of Recall; 2666 of the live world's characters have a
// home past its 6 inns). Each case runs with [server] view_edge_updates off and on: the live server had it on, and it
// is not on the path.
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Players.h"
#include "Shopvalues.h" // MapCoord

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace verity::test {
namespace {

// The scroll is item 1: a teleport (type 4) with no map and no spot, as the live world's Scroll Of Recall.
constexpr int kScroll = 1;
constexpr int kTypeTeleport = 4;
constexpr int kTeleportReply = 4; // ITEM RESULT's first byte for a scroll (Packets.cpp, teleport_item_reply)
constexpr int kTypeInn = 7;       // NpcType_Inn
constexpr int kGold = 1;          // the inn's night is paid in item 1

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

int at(const std::string& d, std::size_t from, std::size_t width)
{
    return from + width <= d.size() ? static_cast<int>(eo::DecodeNumber(d.substr(from, width))) : -1;
}

// One inn of pub/din001.eid as InnValues::LoadInns reads it: its id and name, where its citizens spawn, where its
// guests sleep, no alternate spawn, and its three questions with their answers.
std::string Inn(int id, const std::string& name, int spawnMap, int spawnX, int spawnY, int sleepMap = 0, int sleepX = 0,
                int sleepY = 0)
{
    std::string r = n(id, 2) + n(static_cast<int>(name.size()), 1) + name;
    r += n(spawnMap, 2) + n(spawnX, 1) + n(spawnY, 1);
    r += n(sleepMap, 2) + n(sleepX, 1) + n(sleepY, 1);
    r += n(0, 1) + n(0, 2) + n(0, 1) + n(0, 1); // the alternate spawn's level, map, x and y
    for (int i = 0; i < 3; ++i) {
        r += n(1, 1) + "q" + n(1, 1) + "a";
    }
    return r;
}

struct Setup {
    bool viewEdge = false;
    std::vector<std::string> inns; // none: no pub/din001.eid, so no inn at all (InnValues has no records)
    std::string ini;               // config/server.ini's lines (none: no file, every key its default)
};

World::Options Options(const Setup& setup)
{
    World::Options o;
    o.clients.v0329 = true;
    o.viewEdgeUpdates = setup.viewEdge;
    o.data.items = {{"Recall", {{"type", kTypeTeleport}}, {}},
                    {"Last", {}, {}}}; // GetScrollMap and GetSpecXY need GetCount() > item_id
    o.data.maps[1] = MapSpec{20, 20};
    o.prepareFolder = [setup](const std::filesystem::path& root) {
        if (!setup.inns.empty()) {
            std::ofstream out(root / "pub" / "din001.eid", std::ios::binary);
            out << "EID";
            for (const std::string& inn : setup.inns) {
                out << inn;
            }
        }
        if (!setup.ini.empty()) {
            std::ofstream ini(root / "config" / "server.ini", std::ios::binary);
            ini << setup.ini;
        }
    };
    return o;
}

// A 0.3.29K reader (the live bots' client) on map 1 at (3, 3), its home `home`, holding one scroll.
InGame Reader(World& world, int home)
{
    return Join(world, "reader",
                {{"nav_x", "3"},
                 {"nav_y", "3"},
                 {"citizenship", std::to_string(home)},
                 {"level", "30"},
                 {"invblob", std::to_string(kScroll) + ":1:EOF"}},
                0, 3, 29);
}

// No line of the server's log is an unhandled exception or an access violation (the EAccessViolation the Windows
// build's translator raises, S-AV).
void ExpectNoException(World& world, const std::string& what)
{
    for (const std::string& line : world.log()) {
        EXPECT_EQ(line.find("unhandled exception"), std::string::npos) << what << ": " << line;
        EXPECT_EQ(line.find("Access violation"), std::string::npos) << what << ": " << line;
    }
}

const Player& Server(World& world, InGame& p)
{
    const Player* player = world.gui().players->GetById(p.client->playerId);
    EXPECT_NE(player, nullptr);
    return *player;
}

std::string Named(const std::string& what, bool viewEdge)
{
    return what + (viewEdge ? ", view edge on" : ", view edge off");
}

// Reads the scroll: the scroll's reply and a warp on map 1, which the reader takes, to (x, y).
void ExpectTakenTo(World& world, InGame& p, int x, int y, const std::string& what)
{
    p.client->send(OP_ITEM, AC_DO, n(kScroll, 2));
    const std::vector<Packet> got = p.client->during(kActionGapTicks);
    const auto results = Only(got, OP_ITEM, AC_RESULT);
    ASSERT_EQ(results.size(), 1U) << what;
    EXPECT_EQ(at(results[0].data, 0, 1), kTeleportReply) << what;
    const auto warps = Only(got, OP_MAP, AC_REQUEST);
    ASSERT_EQ(warps.size(), 1U) << what;
    EXPECT_EQ(at(warps[0].data, 0, 1), WarpType_Local) << what;
    EXPECT_EQ(at(warps[0].data, 1, 2), 1) << what;
    p.client->send(OP_MAP, AC_CONFIRM, n(1, 2) + n(at(warps[0].data, 3, 2), 2));
    p.client->during(10);
    EXPECT_EQ(Server(world, p).map_id, 1) << what;
    EXPECT_EQ(Server(world, p).x, x) << what;
    EXPECT_EQ(Server(world, p).y, y) << what;
    ExpectNoException(world, what);
}

// Reads the scroll, then reads it again: no reply and no warp, and the second read shows the first used it up (as the
// original uses up a scroll it refuses: ITEM DO takes the item before it looks at it).
void ExpectRefused(World& world, InGame& p, const std::string& what)
{
    p.client->send(OP_ITEM, AC_DO, n(kScroll, 2));
    const std::vector<Packet> first = p.client->during(kActionGapTicks);
    EXPECT_TRUE(Only(first, OP_ITEM, AC_RESULT).empty()) << what << ": no reply";
    EXPECT_TRUE(Only(first, OP_MAP, AC_REQUEST).empty()) << what << ": no warp";
    p.client->send(OP_ITEM, AC_DO, n(kScroll, 2));
    EXPECT_EQ(Only(p.client->during(kActionGapTicks), OP_ITEM, AC_UPDATE).size(), 1U) << what << ": used up";
    EXPECT_EQ(Server(world, p).map_id, 1) << what;
    EXPECT_EQ(Server(world, p).x, 3) << what;
    EXPECT_EQ(Server(world, p).y, 3) << what;
    EXPECT_FALSE(Server(world, p).warp_pending) << what;
    ExpectNoException(world, what);
}

// A world with no inn file: InnValues has no records and every home is past them. The original read the spawn's x
// through the empty vector (a fault on any build), then maps[-2]. The rescue spot is server.ini's (default 1, 1, 1).
TEST(WorldHomeScroll, WithNoInnsTheScrollTakesTheReaderToTheRescueSpot)
{
    for (const bool on : {false, true}) {
        World world(Options({on, {}, ""}));
        InGame p = Reader(world, 0);
        ExpectTakenTo(world, p, 1, 1, Named("no inns", on));
    }
}

// The live case: 6 inns, homes up to 41 in the live world. Here 2 inns and a home of 5 on a world of 282 maps as
// eshost's (the map list then takes 184 KB, which glibc maps on its own, so maps[-2] was on the page before it).
TEST(WorldHomeScroll, AHomePastTheInnsTakesTheReaderToTheRescueSpot)
{
    for (const bool on : {false, true}) {
        World world(Options({on,
                             {Inn(1, "Wanderer", 1, 5, 5), Inn(2, "Aeven", 1, 6, 6)},
                             "maxmaps=282\r\nrescuemap=1\r\nrescuex=7\r\nrescuey=8\r\n"}));
        InGame p = Reader(world, 5);
        ExpectTakenTo(world, p, 7, 8, Named("home 5 of 2 inns", on));
    }
}

// The rescue spot's map is not a map (server.ini's rescuemap past maxmaps): the scroll is refused, as the original
// refuses a scroll whose own map is not one.
TEST(WorldHomeScroll, ARescueMapThatIsNotThereIsRefused)
{
    for (const bool on : {false, true}) {
        World world(Options({on, {Inn(1, "Wanderer", 1, 5, 5)}, "maxmaps=282\r\nrescuemap=300\r\n"}));
        InGame p = Reader(world, 5);
        ExpectRefused(world, p, Named("rescue map 300 of 282", on));
    }
}

// An inn whose spawn map is not a map: 0, or past server.ini's maxmaps (256 here, the map list's whole capacity).
TEST(WorldHomeScroll, AnInnWhoseSpawnMapIsNotThereIsRefusedAsTheScrollsOwnMapIs)
{
    for (const bool on : {false, true}) {
        for (const int spawnMap : {0, 257}) {
            World world(Options({on, {Inn(1, "Nowhere", spawnMap, 5, 5)}, "maxmaps=256\r\n"}));
            InGame p = Reader(world, 0);
            ExpectRefused(world, p, Named("an inn spawning on map " + std::to_string(spawnMap), on));
        }
    }
}

// The scroll still works as the original's: a home in the inns takes its reader to the inn's spawn.
TEST(WorldHomeScroll, AHomeInTheInnsTakesTheReaderToItsSpawn)
{
    for (const bool on : {false, true}) {
        World world(Options({on, {Inn(1, "Wanderer", 1, 9, 9), Inn(2, "Aeven", 1, 5, 6)}, ""}));
        InGame p = Reader(world, 1);
        ExpectTakenTo(world, p, 5, 6, Named("home 1", on));
    }
}

// Player_Warp to a map that is not one: the original's guard (target_map < 1 && maps.size() < target_map) never
// holds, so it read maps[target_map - 1]. Called as the units call it, and by the idle warp (a player standing 12 s
// beside a warp tile whose map is 0 or past maxmaps: the step onto it checks the map, the idle warp does not).
TEST(WorldWarpGuard, AWarpToAMapThatIsNotThereDoesNothing)
{
    for (const bool on : {false, true}) {
        for (const int map : {0, -1, 257}) {
            const std::string what = Named("Player_Warp to map " + std::to_string(map), on);
            World world(Options({on, {}, "maxmaps=256\r\n"}));
            InGame p = Reader(world, 0);
            Player* player = world.gui().players->GetById(p.client->playerId);
            ASSERT_NE(player, nullptr) << what;
            MapCoord to;
            to.x = 5;
            to.y = 5;
            for (const char leave : {false, true}) {
                world.gui().server_ctrl->Player_Warp(player, map, to, WarpEffect_None, leave);
                EXPECT_TRUE(Only(p.client->during(10), OP_MAP, AC_REQUEST).empty()) << what;
                EXPECT_EQ(player->map_id, 1) << what << (leave ? ", leaving" : "");
                EXPECT_FALSE(player->warp_pending) << what;
            }
            ExpectNoException(world, what);
        }
        for (const int map : {0, 257}) {
            const std::string what = Named("the idle warp to map " + std::to_string(map), on);
            World::Options o = Options({on, {}, "maxmaps=256\r\n"});
            o.data.maps[1].warps = {{3, 4, map, 5, 5}};
            World world(o);
            InGame p = Reader(world, 0);
            EXPECT_TRUE(Only(p.client->during(14 * kTicksPerSecond), OP_MAP, AC_REQUEST).empty()) << what;
            EXPECT_EQ(Server(world, p).map_id, 1) << what;
            EXPECT_FALSE(Server(world, p).warp_pending) << what;
            ExpectNoException(world, what);
        }
    }
}

// The inn's night (INN CONFIRM) from an innkeeper whose inn (its behaviour id - 1) is `inn`, of the inns given: the
// innkeeper stands at (4, 3), beside a hurt guest at (3, 3) who holds gold.
std::vector<Packet> Night(World& world, InGame& p, int inn)
{
    const View view = Refresh(world, p);
    EXPECT_EQ(view.npcs.size(), 1U);
    const int index = view.npcs.empty() ? 0 : view.npcs.begin()->first;
    p.client->send(OP_INN, AC_OPEN, n(index, 2));
    const Packet open = p.client->expect(OP_INN, AC_OPEN);
    EXPECT_EQ(at(open.data, 0, 3), inn);
    p.client->send(OP_INN, AC_CONFIRM, n(at(open.data, 4, 2), 2) + n(inn, 2));
    return p.client->during(kActionGapTicks);
}

World::Options Innkeeper(bool on, int behaviour)
{
    World::Options o = Options({on, {Inn(1, "Wanderer", 1, 5, 5, 1, 9, 9), Inn(2, "Aeven", 1, 6, 6, 1, 9, 9)}, ""});
    o.data.items = {{"Gold", {}, {}}, {"Last", {}, {}}};
    o.data.npcs = {{"Innkeeper", {{"npc_type", kTypeInn}, {"behavior_id", behaviour}}, {}}};
    o.data.maps[1].npcs = {NpcSpawn{4, 3, 1}};
    return o;
}

InGame Guest(World& world)
{
    world.tick(3 * kTicksPerSecond); // the innkeeper spawns (its spawn's time: 1 s)
    return Join(world, "guest",
                {{"nav_x", "3"}, {"nav_y", "3"}, {"hp_now", "1"}, {"invblob", std::to_string(kGold) + ":1000:EOF"}});
}

// An innkeeper whose inn is one past the inns (behaviour id 3 of 2 inns): GetSleepMap(2) read the record after the
// last (its test was size < index). It now answers -1, and the night is refused as for an inn with no sleep map.
TEST(WorldInnSleep, AnInnOnePastTheInnsGivesNoNight)
{
    for (const bool on : {false, true}) {
        const std::string what = Named("inn 2 of 2", on);
        World world(Innkeeper(on, 3));
        InGame p = Guest(world);
        const std::vector<Packet> got = Night(world, p, 2);
        EXPECT_TRUE(Only(got, OP_INN, AC_CONFIRM).empty()) << what;
        EXPECT_TRUE(Only(got, OP_MAP, AC_REQUEST).empty()) << what;
        EXPECT_EQ(Server(world, p).x, 3) << what;
        ExpectNoException(world, what);
    }
}

// The night still works as the original's: the last inn (index 1 of 2) takes its gold and sends the guest to sleep.
TEST(WorldInnSleep, TheLastInnGivesTheNight)
{
    for (const bool on : {false, true}) {
        const std::string what = Named("inn 1 of 2", on);
        World world(Innkeeper(on, 2));
        InGame p = Guest(world);
        const std::vector<Packet> got = Night(world, p, 1);
        EXPECT_EQ(Only(got, OP_INN, AC_CONFIRM).size(), 1U) << what;
        const auto warps = Only(got, OP_MAP, AC_REQUEST);
        ASSERT_EQ(warps.size(), 1U) << what;
        EXPECT_EQ(at(warps[0].data, 1, 2), 1) << what;
        ExpectNoException(world, what);
    }
}

} // namespace
} // namespace verity::test
