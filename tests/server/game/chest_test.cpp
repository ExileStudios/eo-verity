// ADAPTATIONS.md A-ITERERASE: MapContainer::TakeChestItem erased a slot and then incremented the erased iterator.
// BCB5's vector iterator was a pointer, so the loop stepped on and ended on `found`; the standard leaves the
// increment undefined and MSVC's checked iterators abort on it ("can't increment invalidated vector iterator": the
// LAN play session's crash, and oracle run F's chest take). These tests take player-added slots, the ones that are
// erased, in every position; they must not abort under debug iterators or AddressSanitizer.
#include <gtest/gtest.h>

#include <vector>

#include "Itemchest.h"
#include "Mapchest.h"
#include "Mapcontrol.h"
#include "Settings.h"
#include "Shopvalues.h" // MapCoord

namespace {

class ChestSlots : public ::testing::Test {
protected:
    ChestSlots()
    {
        // no maps folder here: every map loads empty, and map 1 gets one chest at (5,5)
        maps_.maps.at(0).chest_list.push_back(MapChest(5, 5, 0));
    }

    std::vector<int> slotIds()
    {
        std::vector<int> ids;
        for (const ChestItem& slot : maps_.maps.at(0).chest_list.at(0).slots) {
            ids.push_back(slot.item_id);
        }
        return ids;
    }

    MapCoord at_{};
    Settings settings_;
    MapContainer maps_{&settings_};
};

TEST_F(ChestSlots, TakingAnAddedItemErasesOnlyItsSlot)
{
    at_.x = 5;
    at_.y = 5;
    maps_.AddChestItem(1, at_, 151, 2);
    maps_.AddChestItem(1, at_, 152, 3);
    maps_.AddChestItem(1, at_, 153, 4);
    EXPECT_EQ(slotIds(), (std::vector<int>{151, 152, 153}));

    MapCoord taken = maps_.TakeChestItem(1, at_, 152); // a middle slot
    EXPECT_EQ(taken.x, 152);
    EXPECT_EQ(taken.y, 3);
    EXPECT_EQ(slotIds(), (std::vector<int>{151, 153}));

    taken = maps_.TakeChestItem(1, at_, 153); // the last slot: the erased iterator was the end
    EXPECT_EQ(taken.x, 153);
    EXPECT_EQ(slotIds(), (std::vector<int>{151}));

    taken = maps_.TakeChestItem(1, at_, 151); // the only slot
    EXPECT_EQ(taken.x, 151);
    EXPECT_EQ(taken.y, 2);
    EXPECT_TRUE(slotIds().empty());

    taken = maps_.TakeChestItem(1, at_, 151); // nothing left
    EXPECT_EQ(taken.x, -1);
}

} // namespace
