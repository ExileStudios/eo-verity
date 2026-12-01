// Original quirks pinned in the in-process world (docs/QUIRKS.md): a change to one of them must be deliberate.
#include "world/Game.h"
#include "world/Protocol.h"

#include "Itemvalues.h"
#include "MainForm.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Players.h"
#include "Questengine.h"
#include "Queststate.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

namespace verity::test {
namespace {

std::vector<Packet> Equip(InGame& p, int item)
{
    p.client->send(OP_PAPERDOLL, AC_ADD,
                   eo::EncodeNumber(static_cast<unsigned long>(item), 2) + eo::EncodeNumber(0, 1));
    std::vector<Packet> out;
    for (const Packet& got : p.client->during(kActionGapTicks)) {
        if (got.family == OP_PAPERDOLL) {
            out.push_back(got);
        }
    }
    return out;
}

// ItemValues::GetType answers only while GetCount() > item_id, so the item file's last record reads as type 0
// (static): a weapon there cannot be equipped. The other world tests end their item lists with a filler record.
TEST(WorldQuirks, TheItemFilesLastRecordReadsAsTypeZero)
{
    World::Options o;
    o.data.items = {{"Stick", {{"type", 10}}, {}}, {"Club", {{"type", 10}}, {}}};
    World world(o);
    EXPECT_EQ(world.gui().item_values->GetType(1), 10);
    EXPECT_EQ(world.gui().item_values->GetType(2), 0) << "the last record";
    InGame p = Join(world, "quirk", {{"invblob", "1:1:2:1:EOF"}});
    EXPECT_TRUE(Equip(p, 2).empty()) << "the last item, a weapon by its record, is not put on";
    EXPECT_FALSE(Equip(p, 1).empty()) << "the first, the same record but for its name, is";
}

// A rule's goto that names no state of the quest keeps the goto_state_index its QuestRule was made with: the zeroed
// heap's 0 (ZeroedHeap.cpp; Questengine.cpp resolves the names after the load, Queststate.cpp sets no index). So
// `Always() goto Missing` restarts the quest at its first state, whose actions run again: the archive's quest 17 has
// a `goto Reset` with no Reset state (docs/QUIRKS.md).
TEST(WorldQuirks, AGotoNamingNoStateRestartsTheQuestAtItsFirstState)
{
    World::Options o;
    o.data.items = {{"Gold", {}, {}}, {"Filler", {}, {}}};
    o.prepareFolder = [](const std::filesystem::path& root) {
        std::filesystem::create_directories(root / "quests");
        // the original's quest files end their lines with CR LF (Questengine.cpp drops the byte before each LF)
        std::ofstream(root / "quests" / "00001.txt", std::ios::binary)
            << "questname Restart\r\nversion 1\r\n"
               "state Begin\r\n{\r\n    GiveItem(1, 7);\r\n}\r\n"
               "state Waiting\r\n{\r\n    Always() goto Missing\r\n}\r\n";
    };
    World world(o);
    QuestState* waiting = world.gui().server_ctrl->quest_engine->GetState(1, 1);
    ASSERT_NE(waiting, nullptr) << "the quest file was not loaded";
    ASSERT_EQ(waiting->rules.size(), 1U);
    EXPECT_EQ(std::string(waiting->rules[0]->goto_name.c_str()), "Missing");
    EXPECT_EQ(waiting->rules[0]->goto_state_index, 0) << "no state is named Missing: the zeroed heap's value stays";

    // the player is on the quest, in its second state (questcache: id, state, version, five counters)
    InGame p = Join(world, "quest", {{"questcache", "1:1:1:0:0:0:0:0:EOF"}});
    Player* player = world.gui().players->GetById(p.client->playerId);
    ASSERT_NE(player, nullptr);
    ASSERT_EQ(player->quest_trackers.size(), 1U);
    ASSERT_EQ(player->quest_trackers[0].state_index, 1);
    (void)p.client->during(10); // what the entry sent

    world.gui().server_ctrl->Player_FireQuestTriggers(player, QuestCondition_AnyEvent, 0);
    ASSERT_EQ(player->quest_trackers.size(), 1U);
    EXPECT_EQ(player->quest_trackers[0].state_index, 0) << "back at the first state";
    const std::vector<Packet> given = Only(p.client->during(10), OP_ITEM, AC_GIVE);
    ASSERT_EQ(given.size(), 1U) << "the first state's GiveItem ran again";
    EXPECT_EQ(given[0].data.substr(0, 5), eo::EncodeNumber(1, 2) + eo::EncodeNumber(7, 3));
}

} // namespace
} // namespace verity::test
