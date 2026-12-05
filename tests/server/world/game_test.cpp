// In the game, in the in-process world: A-STEPSYNC's refused step and A-V03-BOSS's boss bars, on a test map whose
// npc stands still (the live twins: verity-flow walk's refused step, verity-flow v03's BossBar).
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

namespace verity::test {
namespace {

constexpr int kFamilyBoss = 52; // the 0.3.29K client's BOSS family (V03Packets.cpp)
constexpr int kRight = 3;

// Map 1 with one npc standing at (4, 2); a player at (3, 2) has it on the right.
WorldData OneNpc(const PubRecord& npc)
{
    WorldData data;
    data.npcs = {npc};
    data.maps[1].npcs = {NpcSpawn{4, 2, 1}};
    return data;
}

const std::map<std::string, std::string>& besideTheNpc()
{
    static const std::map<std::string, std::string> fields{{"nav_map", "1"}, {"nav_x", "3"}, {"nav_y", "2"}};
    return fields;
}

TEST(WorldStepSync, AStepOntoAnNpcIsAnsweredWithTheServersOwnTile)
{
    World::Options o;
    o.data = OneNpc({"Snake", {{"npc_type", 1}, {"hp", 10}}, {}});
    World world(o);
    world.tick(3 * kTicksPerSecond); // the npcs spawn (each spawn's time: 1 s)
    InGame p = Join(world, "step", besideTheNpc());
    const View before = Refresh(world, p);
    ASSERT_EQ(before.x, 3);
    ASSERT_EQ(before.npcs.size(), 1U);
    EXPECT_EQ(before.npcs.begin()->second.x, 4);
    const auto answers = Step(world, p, kRight, 3, 2);
    const auto refreshes = Only(answers, OP_REFRESH, AC_RESULT);
    EXPECT_TRUE(Only(answers, OP_MOVE, AC_RESULT).empty());
    ASSERT_EQ(refreshes.size(), 1U) << "A-STEPSYNC: the refused step gets the refresh";
    const View after = Refresh(world, p);
    EXPECT_EQ(after.x, 3);
    EXPECT_EQ(after.y, 2);
}

TEST(WorldStepSync, WithTheSettingOffTheRefusedStepGetsNoAnswerAsInTheOriginal)
{
    World::Options o;
    o.refusedStepRefresh = false;
    o.data = OneNpc({"Snake", {{"npc_type", 1}, {"hp", 10}}, {}});
    World world(o);
    world.tick(3 * kTicksPerSecond); // the npcs spawn (each spawn's time: 1 s)
    InGame p = Join(world, "stoff", besideTheNpc());
    Refresh(world, p);
    const auto answers = Step(world, p, kRight, 3, 2);
    EXPECT_TRUE(Only(answers, OP_REFRESH, AC_RESULT).empty());
    EXPECT_TRUE(Only(answers, OP_MOVE, AC_RESULT).empty());
    const View after = Refresh(world, p);
    EXPECT_EQ(after.x, 3);
}

TEST(WorldStepSync, AStepOntoAFreeTileIsTaken)
{
    World::Options o;
    o.data = OneNpc({"Snake", {{"npc_type", 1}, {"hp", 10}}, {}});
    World world(o);
    world.tick(3 * kTicksPerSecond); // the npcs spawn (each spawn's time: 1 s)
    InGame p = Join(world, "free", besideTheNpc());
    Refresh(world, p);
    const auto answers = Step(world, p, 0, 3, 2); // down, to (3, 3)
    EXPECT_TRUE(Only(answers, OP_REFRESH, AC_RESULT).empty());
    const View after = Refresh(world, p);
    EXPECT_EQ(after.y, 3);
}

// BOSS SYN1 as the 0.3.29K client reads it: the npc's index (2), its id (2), the damage (3), the health percent (1)
// and the state (1: killed).
struct Bar {
    int index, id, damage, percent, state;
    bool operator==(const Bar&) const = default;
};
Bar ReadBar(const std::string& d)
{
    auto n = [&](std::size_t at, std::size_t w) { return static_cast<int>(eo::DecodeNumber(d.substr(at, w))); };
    return {n(0, 2), n(2, 2), n(4, 3), n(7, 1), n(8, 1)};
}

TEST(WorldBossBars, EachHitOnABossGivesTheZeroThreePlayersOnTheMapABarAndTheZeroZeroPlayerNone)
{
    World::Options o;
    o.clients.v0329 = true;
    o.data = OneNpc({"Boss", {{"npc_type", 1}, {"hp", 3}, {"boss", 1}}, {}});
    World world(o);
    world.tick(3 * kTicksPerSecond); // the npcs spawn (each spawn's time: 1 s)
    InGame mate = Join(world, "mate", {{"nav_x", "1"}, {"nav_y", "1"}}, 0, 3, 29);
    InGame oldie = Join(world, "olden", {{"nav_x", "1"}, {"nav_y", "3"}});
    InGame boss =
        Join(world, "boss", {{"nav_x", "3"}, {"nav_y", "2"}, {"stat_constitution", "40"}, {"hp_now", "60"}}, 0, 3, 29);
    mate.client->during(1);
    oldie.client->during(1);
    std::vector<Bar> sent;
    std::vector<Bar> seenByAttacker;
    bool killed = false;
    for (int swing = 0; swing < 200 && !killed; ++swing) {
        for (const Packet& got : Swing(world, boss, kRight)) {
            if (got.family == kFamilyBoss && got.action == AC_SYN1) {
                seenByAttacker.push_back(ReadBar(got.data));
            } else if (got.family == OP_NPC && got.action == AC_RESULT) {
                const auto& d = got.data; // the attacker, the direction, the index, the damage, the health
                sent.push_back({static_cast<int>(eo::DecodeNumber(d.substr(3, 2))), 1,
                                static_cast<int>(eo::DecodeNumber(d.substr(5, 3))),
                                static_cast<int>(eo::DecodeNumber(d.substr(8, 2))), 0});
            } else if (got.family == OP_NPC && (got.action == AC_HIT || got.action == AC_CONFIRM)) {
                const auto& d = got.data; // the kill: the index at 3, the damage after the drop's fields
                sent.push_back({static_cast<int>(eo::DecodeNumber(d.substr(3, 2))), 1,
                                static_cast<int>(eo::DecodeNumber(d.substr(15, 3))), 0, 1});
                killed = true;
            }
        }
    }
    ASSERT_TRUE(killed) << "no kill in 200 swings";
    EXPECT_EQ(seenByAttacker, sent) << "one BOSS SYN1 per hit, as the hit reply has it, and state 1 on the kill";
    std::vector<Bar> seenByMate;
    for (const Packet& got : mate.client->during(10)) {
        if (got.family == kFamilyBoss && got.action == AC_SYN1) {
            seenByMate.push_back(ReadBar(got.data));
        }
    }
    for (const Packet& got : mate.client->skipped) {
        if (got.family == kFamilyBoss && got.action == AC_SYN1) {
            seenByMate.push_back(ReadBar(got.data));
        }
    }
    EXPECT_EQ(seenByMate.size(), sent.size()) << "another 0.3 player on the map gets the same bars";
    int oldBoss = 0;
    for (const Packet& got : oldie.client->during(10)) {
        oldBoss += got.family == kFamilyBoss ? 1 : 0;
    }
    EXPECT_EQ(oldBoss, 0) << "a 0.0.28 player on the map gets no BOSS packet";
    EXPECT_FALSE(oldie.client->closed());
}

TEST(WorldBossBars, OffSendsNoBar)
{
    World::Options o;
    o.clients.v0329 = true;
    o.v03.bossBars = false;
    o.data = OneNpc({"Boss", {{"npc_type", 1}, {"hp", 3}, {"boss", 1}}, {}});
    World world(o);
    world.tick(3 * kTicksPerSecond); // the npcs spawn (each spawn's time: 1 s)
    InGame boss = Join(world, "bsoff", {{"nav_x", "3"}, {"nav_y", "2"}, {"stat_constitution", "40"}}, 0, 3, 29);
    int bars = 0;
    int answered = 0;
    for (int swing = 0; swing < 20; ++swing) {
        for (const Packet& got : Swing(world, boss, kRight)) {
            bars += got.family == kFamilyBoss ? 1 : 0;
            answered += got.family == OP_NPC ? 1 : 0;
        }
    }
    EXPECT_GT(answered, 0);
    EXPECT_EQ(bars, 0);
}

// A-UNINIT-4: the constructor's first ping compares each new value with the last three, which the original never set
// (the zeroed heap's 0); every packet's sequence is then checked against them (Packets.cpp's "one of the last three").
// The zeroed operator new hides a missing set; valgrind, whose operator new replaces it, shows both reads before the
// fix.
TEST(WorldUninit, ThePingHistoryStartsAtZeroAndAPacketIsCheckedAgainstIt)
{
    World world(World::Options{});
    const Packets& server = *world.gui().server_ctrl;
    EXPECT_GE(server.ping_history[0], 10);
    EXPECT_LE(server.ping_history[0], 211);
    EXPECT_EQ(server.ping_history[1], 0);
    EXPECT_EQ(server.ping_history[2], 0);
    InGame p = Join(world, "ping", {{"nav_x", "3"}, {"nav_y", "2"}});
    EXPECT_EQ(Refresh(world, p).x, 3) << "the refresh's sequence was one of the last three";
}

} // namespace
} // namespace verity::test
