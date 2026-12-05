// In the game, in the in-process world: A-LEVELUPKILL, [game] count_levelup_kills. A player holds a quest whose step
// is KilledNpcs(1, 1) and kills npc 1 with a swing or a spell. The kill that levels the player up gets the level-up
// reply (NPC CONFIRM, MAGIC's NPC CONFIRM for a spell), and the original returns right after it, before the quest
// triggers (Packets.cpp `Attack_Execute`, `Spell_Execute`). Off (the default): that kill leaves the step where it was,
// as in the original. On: the step advances, as after any kill. A kill that does not level the player up advances it
// either way. The killer gets the same packets for the kill on and off, so the switch adds no packet and moves none.
// (Families and actions: each World draws its random numbers from its own start-up's seed, so a miss, a damage or a
// level's HP differ from one World to the next.)
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Mapcontrol.h"
#include "Npc.h"
#include "Packets.h"
#include "Player.h"
#include "Players.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace verity::test {
namespace {

namespace fs = std::filesystem;

constexpr int kDown = 0;
constexpr int kRatExp = 10;
// Exp_RequiredForLevel(1) is 1.1 x 1.1 x 1.1 x 100 = 133: 130 is one rat short of level 1, 0 is far from it.
constexpr int kOneKillFromLevel1 = 130;
constexpr int kFarFromLevel1 = 0;
constexpr int kQuestId = 1;
constexpr int kHuntState = 0;
constexpr int kReportState = 1;

// quests/00001.txt (CR LF, as the tokenizer needs): kill one npc 1, then talk to npc 7.
const char* const kQuest = "Main\r\n"
                           "{\r\n"
                           "\tquestname\t\"Rat count\"\r\n"
                           "\tversion\t\t1\r\n"
                           "}\r\n"
                           "\r\n"
                           "state hunt\r\n"
                           "{\r\n"
                           "\tdesc\t\t\"Kill a rat\"\r\n"
                           "\trule\t\tKilledNpcs(1, 1) goto report\r\n"
                           "}\r\n"
                           "\r\n"
                           "state report\r\n"
                           "{\r\n"
                           "\tdesc\t\t\"Talk to the hunter\"\r\n"
                           "\trule\t\tTalkedToNpc(7) goto report\r\n"
                           "}\r\n";

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

// A still rat (spawn type 7, npc_type 1: it fights back only when hit) with 1 hp and kRatExp experience at (5, 5),
// the bolt spell, and the quest.
World::Options RatWorld(bool count)
{
    World::Options o;
    o.countLevelUpKills = count;
    o.data.npcs = {{"Rat", {{"npc_type", 1}, {"hp", 1}, {"experience", kRatExp}}, {}}};
    o.data.maps[1].npcs = {NpcSpawn{5, 5, 1, 7, 1, 1}};
    o.data.spells = {{"Bolt",
                      {{"skill_type", 1}, {"target_type", 0}, {"min_damage", 5}, {"max_damage", 5}, {"cast_time", 0}},
                      "zap"},
                     {"Last", {}, ""}};
    o.prepareFolder = [](const fs::path& root) {
        fs::create_directories(root / "quests");
        std::ofstream(root / "quests" / "00001.txt", std::ios::binary) << kQuest;
    };
    return o;
}

struct Kill {
    bool killed = false;
    int level = -1;
    int state = -1; // the quest's state after the kill; -1: no longer tracked
    int levelUpReplies = 0;
    int plainReplies = 0;
    std::vector<std::string> killPackets; // the killer's packets of the swing or cast that killed, as family:action
};

std::string Describe(const Packet& p)
{
    return std::to_string(p.family) + ":" + std::to_string(p.action);
}

// The player, with `experience` at level 0 and at the quest's hunt state, kills the rat: swings from (5, 4) or bolts
// from (6, 5).
Kill KillTheRat(bool count, int experience, bool spell)
{
    Kill k;
    World world(RatWorld(count));
    world.tick(3 * kTicksPerSecond); // the rat spawns
    std::map<std::string, std::string> columns{{"nav_map", "1"},
                                               {"level", "0"},
                                               {"experience", std::to_string(experience)},
                                               {"questcache", "1:0:1:0:0:0:0:0:EOF"}};
    if (spell) {
        columns.insert({{"nav_x", "6"}, {"nav_y", "5"}, {"skillblob", "1:1:EOF"}, {"mp_max", "50"}, {"mp_now", "50"}});
    } else {
        columns.insert({{"nav_x", "5"}, {"nav_y", "4"}});
    }
    InGame p = Join(world, "kill", columns);
    Player* player = world.gui().players->GetById(p.client->playerId);
    EXPECT_NE(player, nullptr);
    if (player == nullptr || player->quest_trackers.size() != 1U) {
        ADD_FAILURE() << "the quest is not tracked at login";
        return k;
    }
    EXPECT_EQ(player->quest_trackers[0].quest_id, kQuestId);
    EXPECT_EQ(player->quest_trackers[0].state_index, kHuntState);
    Npc* npc = world.gui().map_control->maps[0].npc_list[0];
    npc->spawn_time = 60000; // no respawn while the test runs
    npc->base_spawn_time = 60000;
    const int family = spell ? OP_M_NPC : OP_NPC;
    for (int attempt = 0; attempt < 100 && npc->alive; ++attempt) {
        std::vector<Packet> got;
        if (spell) {
            p.client->send(OP_MAGIC, AC_REQUEST, n(1, 2) + ActionClock());
            got = p.client->during(kActionGapTicks);
            p.client->send(OP_MAGIC, AC_TARGET, n(2, 1) + ActionClock() + n(1, 2) + n(npc->index, 2) + ActionClock());
            const std::vector<Packet> more = p.client->during(kActionGapTicks);
            got.insert(got.end(), more.begin(), more.end());
        } else {
            got = Swing(world, p, kDown);
        }
        if (!npc->alive) {
            for (const Packet& packet : got) {
                if (packet.family != OP_SECURITY) { // the connection's ping comes on its own clock
                    k.killPackets.push_back(Describe(packet));
                }
            }
        }
        k.levelUpReplies += static_cast<int>(Only(got, family, AC_CONFIRM).size());
        k.plainReplies += static_cast<int>(Only(got, family, AC_HIT).size());
    }
    k.killed = !npc->alive;
    k.level = player->level;
    k.state = player->quest_trackers.size() == 1U ? player->quest_trackers[0].state_index : -1;
    return k;
}

void ExpectLevelUpKill(bool spell)
{
    const Kill off = KillTheRat(false, kOneKillFromLevel1, spell);
    const Kill on = KillTheRat(true, kOneKillFromLevel1, spell);
    for (const Kill* k : {&off, &on}) {
        ASSERT_TRUE(k->killed) << "no kill in 100 tries";
        EXPECT_EQ(k->level, 1) << "the kill levels the player up";
        EXPECT_EQ(k->levelUpReplies, 1) << "the level-up reply";
        EXPECT_EQ(k->plainReplies, 0);
    }
    EXPECT_EQ(off.state, kHuntState) << "off: the original's, the level-up kill does not count";
    EXPECT_EQ(on.state, kReportState) << "on: the level-up kill counts, the step advances";
    EXPECT_EQ(on.killPackets, off.killPackets) << "the switch adds no packet and moves none";
    ASSERT_FALSE(on.killPackets.empty());
    EXPECT_EQ(on.killPackets.back(), std::to_string(spell ? OP_M_NPC : OP_NPC) + ":" + std::to_string(AC_CONFIRM))
        << "the level-up reply is the kill's last packet";
}

void ExpectPlainKill(bool spell)
{
    const Kill off = KillTheRat(false, kFarFromLevel1, spell);
    const Kill on = KillTheRat(true, kFarFromLevel1, spell);
    for (const Kill* k : {&off, &on}) {
        ASSERT_TRUE(k->killed) << "no kill in 100 tries";
        EXPECT_EQ(k->level, 0);
        EXPECT_EQ(k->levelUpReplies, 0);
        EXPECT_EQ(k->plainReplies, 1) << "the plain kill reply";
        EXPECT_EQ(k->state, kReportState) << "a kill that does not level the player up counts either way";
    }
    EXPECT_EQ(on.killPackets, off.killPackets);
}

TEST(WorldLevelUpKill, ASwingsLevelUpKillCountsForTheQuestOnlyWhenOn)
{
    ExpectLevelUpKill(false);
}

TEST(WorldLevelUpKill, ASpellsLevelUpKillCountsForTheQuestOnlyWhenOn)
{
    ExpectLevelUpKill(true);
}

TEST(WorldLevelUpKill, ASwingsPlainKillCountsOnAndOff)
{
    ExpectPlainKill(false);
}

TEST(WorldLevelUpKill, ASpellsPlainKillCountsOnAndOff)
{
    ExpectPlainKill(true);
}

} // namespace
} // namespace verity::test
