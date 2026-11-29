// Original quirks pinned in the in-process world (docs/QUIRKS.md): a change to one of them must be deliberate.
#include "world/Game.h"
#include "world/Protocol.h"

#include "Itemvalues.h"
#include "MainForm.h"
#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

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

} // namespace
} // namespace verity::test
