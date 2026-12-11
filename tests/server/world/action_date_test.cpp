// In the game, in the in-process world: A-ACTIONDATE, [game] action_timer_counts_date. A player's last action was
// yesterday at a later time of day than now (idle overnight). Off (the default): the original subtracts the times of
// day alone, so the gap is negative: the step is queued, and the queue (Players::Tick) does not run it until the clock
// passes yesterday's time of day. On: the date counts, the step is taken at once, and a step already queued runs at
// the players' next tick.
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Players.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <string>
#include <string_view>

namespace verity::test {
namespace {

constexpr int kDown = 0;
constexpr int kHourMs = 3600000;
constexpr int kDayMs = 86400000;

const std::map<std::string, std::string>& onTheMap()
{
    static const std::map<std::string, std::string> fields{{"nav_map", "1"}, {"nav_x", "3"}, {"nav_y", "2"}};
    return fields;
}

World::Options Timer(bool countsDate)
{
    World::Options o;
    o.actionTimerCountsDate = countsDate;
    return o;
}

// The player's last action: `days` ago, three hours later in the day than now (the world's clock is a morning).
void LastActedDaysAgoLater(Player* player, int days)
{
    Sysutils::TTimeStamp last = Sysutils::DateTimeToTimeStamp(Sysutils::Now());
    last.Date -= days;
    last.Time = std::min(last.Time + 3 * kHourMs, kDayMs - 1);
    player->last_action_tick = last;
}

// One step after the last action `days` ago at a later time of day; true when the server took it.
bool StepAfterDays(bool countsDate, int days)
{
    World world(Timer(countsDate));
    InGame p = Join(world, "idle", onTheMap());
    Player* player = world.gui().players->GetById(p.client->playerId);
    if (player == nullptr || Refresh(world, p).y != 2) {
        ADD_FAILURE() << "not in the game at (3, 2)";
        return false;
    }
    LastActedDaysAgoLater(player, days);
    Step(world, p, kDown, 3, 2);
    const bool taken = player->action_queue.empty() && Refresh(world, p).y == 3;
    if (taken) {
        Step(world, p, kDown, 3, 3); // and the next steps go on as before
        EXPECT_EQ(Refresh(world, p).y, 4);
    }
    return taken;
}

// A step in the queue, as the walk handler puts one there, then the players' next tick; true when it ran.
bool QueuedStepAfterDays(bool countsDate, int days)
{
    World world(Timer(countsDate));
    InGame p = Join(world, "queued", onTheMap());
    Player* player = world.gui().players->GetById(p.client->playerId);
    if (player == nullptr || Refresh(world, p).y != 2) {
        ADD_FAILURE() << "not in the game at (3, 2)";
        return false;
    }
    // MOVE SET: direction, the client's clock, x, y
    const std::string step =
        eo::EncodeNumber(kDown, 1) + ActionClock() + eo::EncodeNumber(3, 1) + eo::EncodeNumber(3, 1);
    player->action_queue.push_back(PlayerCommand(OP_MOVE, AC_SET, String(std::string_view(step))));
    LastActedDaysAgoLater(player, days);
    world.tick(10); // Players::Tick runs every tenth fire of the game timer (MainForm.cpp timerTimer)
    return player->action_queue.empty() && Refresh(world, p).y == 3;
}

TEST(WorldActionDate, OnAStepTheDayAfterALaterTimeOfDayIsTaken)
{
    EXPECT_TRUE(StepAfterDays(true, 1));
    EXPECT_TRUE(StepAfterDays(true, 3));
}

TEST(WorldActionDate, OnAQueuedStepRunsAtTheNextTickTheDayAfter)
{
    EXPECT_TRUE(QueuedStepAfterDays(true, 1));
    EXPECT_TRUE(QueuedStepAfterDays(true, 3));
}

TEST(WorldActionDate, OffTheOriginalsStepWaitsInTheQueue)
{
    EXPECT_FALSE(StepAfterDays(false, 1));
    EXPECT_FALSE(QueuedStepAfterDays(false, 1));
}

} // namespace
} // namespace verity::test
