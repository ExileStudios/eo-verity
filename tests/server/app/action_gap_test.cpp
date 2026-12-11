// ADAPTATIONS.md A-ACTIONDATE, [game] action_timer_counts_date: the gap since a player's last action. Off (the
// default): the original's, the times of day alone. On: the date counted as well, so an action on a later day at an
// earlier time of day is long after the last, not before it.
#include <vcl.h>

#include "verity_port.h"

#include <gtest/gtest.h>

namespace {

using verity::port::ActionGapMs;

constexpr int kDay = 86400000;
constexpr int kHour = 3600000;
constexpr int kToday = 733000; // a date as DateTimeToTimeStamp gives it: days since 0001-01-01, plus one

Sysutils::TTimeStamp At(int date, int time)
{
    Sysutils::TTimeStamp stamp{};
    stamp.Date = date;
    stamp.Time = time;
    return stamp;
}

// The callers' rule (Packets.cpp's handlers, Players.cpp Tick): a gap past the sanity limit (7500000 ms) counts as
// just in time; below their 350 ms (300 in the queue) the action waits.
bool JustInTime(long long gap)
{
    return gap > 7500000;
}

class ActionGap : public ::testing::TestWithParam<bool> {
protected:
    void SetUp() override { verity::port::SetActionTimerCountsDate(GetParam()); }
    void TearDown() override { verity::port::SetActionTimerCountsDate(false); }
    bool on() const { return GetParam(); }
};

TEST_P(ActionGap, OnTheSameDayItIsTheTimesOfDayApartEitherWay)
{
    EXPECT_EQ(ActionGapMs(At(kToday, 10 * kHour + 350), At(kToday, 10 * kHour)), 350);
    EXPECT_EQ(ActionGapMs(At(kToday, 10 * kHour + 100), At(kToday, 10 * kHour)), 100);
    EXPECT_EQ(ActionGapMs(At(kToday, 10 * kHour), At(kToday, 10 * kHour)), 0);
    EXPECT_EQ(ActionGapMs(At(kToday, kDay - 1), At(kToday, 0)), kDay - 1);
    EXPECT_FALSE(JustInTime(ActionGapMs(At(kToday, 10 * kHour + 200), At(kToday, 10 * kHour)))); // still queued
}

TEST_P(ActionGap, AcrossMidnight)
{
    // 23:59:59.900 yesterday, then 00:00:00.100 today. Off: 100 - 86399900, negative, so the queue waits a whole day.
    // On: 200 ms, a step too soon, spaced like any other.
    const long long gap = ActionGapMs(At(kToday, 100), At(kToday - 1, kDay - 100));
    if (on()) {
        EXPECT_EQ(gap, 200);
        EXPECT_EQ(ActionGapMs(At(kToday, 250), At(kToday - 1, kDay - 100)), 350);
        EXPECT_EQ(ActionGapMs(At(kToday, kHour), At(kToday - 1, 23 * kHour)), 2LL * kHour); // 23:00 to 01:00
    } else {
        EXPECT_EQ(gap, 100LL - (kDay - 100));
        EXPECT_FALSE(JustInTime(gap));
    }
}

TEST_P(ActionGap, IdleSinceYesterdayAtALaterTimeOfDay)
{
    // The live report: the last action yesterday at 22:00, the next today at 09:00.
    const long long gap = ActionGapMs(At(kToday, 9 * kHour), At(kToday - 1, 22 * kHour));
    if (on()) {
        EXPECT_EQ(gap, 11LL * kHour);
        EXPECT_TRUE(JustInTime(gap));
        // A week idle at a later time of day, and 400 days: no int overflows on the way.
        EXPECT_EQ(ActionGapMs(At(kToday, kHour), At(kToday - 7, 2 * kHour)), 7LL * kDay - kHour);
        EXPECT_EQ(ActionGapMs(At(kToday, 0), At(kToday - 400, 0)), 400LL * kDay);
    } else {
        EXPECT_EQ(gap, -13LL * kHour); // the original's: every action waits until 22:00 today
        EXPECT_FALSE(JustInTime(gap));
    }
}

TEST_P(ActionGap, ADefaultTickIsLongAgo)
{
    // A player whose last action tick was never set (zero-filled, as the units' allocations are: S-UNINIT).
    const Sysutils::TTimeStamp never{};
    EXPECT_TRUE(JustInTime(ActionGapMs(At(kToday, 9 * kHour), never))); // 9 h of the day: past the limit either way
    if (on()) {
        EXPECT_EQ(ActionGapMs(At(kToday, 9 * kHour), never), static_cast<long long>(kToday) * kDay + 9LL * kHour);
        EXPECT_TRUE(JustInTime(ActionGapMs(At(kToday, 100), never)));
    } else {
        EXPECT_EQ(ActionGapMs(At(kToday, 100), never), 100); // the original's: just after midnight, too soon
    }
}

TEST_P(ActionGap, AClockSetBack)
{
    // A local clock moved back an hour (the end of daylight saving time) right after an action.
    const long long gap = ActionGapMs(At(kToday, kHour + 30000), At(kToday, 2 * kHour + 10000));
    if (on()) {
        EXPECT_EQ(gap, verity::port::kActionGapUnknownMs);
        EXPECT_TRUE(JustInTime(gap));
    } else {
        EXPECT_LT(gap, 0); // the original's: the actions wait the hour out
    }
}

INSTANTIATE_TEST_SUITE_P(Switch, ActionGap, ::testing::Values(false, true),
                         [](const ::testing::TestParamInfo<bool>& switch_info) {
                             return switch_info.param ? "On" : "Off";
                         });

} // namespace
