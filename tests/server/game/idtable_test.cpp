// ADAPTATIONS.md A-IDTABLE: Players::by_id, with BCB5's zero padding in front of the array.
#include <gtest/gtest.h>

#include <memory>

#include "Players.h"

namespace {

TEST(PlayersById, MinusOneIsTheNullPaddingInFront)
{
    auto players = std::make_unique<Players>(nullptr, nullptr);
    // A player with no trade partner (trade_partner_id == -1) finds no one: the trade handlers return false.
    EXPECT_EQ(players->by_id[-1], nullptr);
    // A closed socket's handle is -1: clearing its slot writes the padding, which keeps it.
    auto* marker = reinterpret_cast<Player*>(players.get());
    players->by_id[-1] = marker;
    EXPECT_EQ(players->by_id[-1], marker);
    players->by_id[-1] = nullptr;
}

TEST(PlayersById, TheArrayIsUnchanged)
{
    auto players = std::make_unique<Players>(nullptr, nullptr);
    for (int id : {0, 1, 64008, MAX_PLAYER_ID - 1}) {
        EXPECT_EQ(players->by_id[id], nullptr) << id; // the constructor clears every slot
    }
    auto* marker = reinterpret_cast<Player*>(players.get());
    players->by_id[64008] = marker;
    EXPECT_EQ(players->by_id[64008], marker);
    EXPECT_EQ(players->by_id[64007], nullptr);
}

TEST(PlayersById, FurtherOutsideIsAnAccessViolation)
{
    auto players = std::make_unique<Players>(nullptr, nullptr);
    EXPECT_THROW(players->by_id[-2], Sysutils::EAccessViolation);
    EXPECT_THROW(players->by_id[MAX_PLAYER_ID], Sysutils::EAccessViolation);
}

} // namespace
