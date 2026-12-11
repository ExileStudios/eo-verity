// The client's action timer counts the date (ActionDate.h). Both clients.
#include <vcl.h>
#pragma hdrstop

#include "ActionDate.h"

#include "Fixes.h"

namespace {

// A day in the hundredths of a second CanAct counts.
constexpr long long kTicksPerDay = 8640000;

struct ActionStamp {
    int date = 0;
    int tick = 0;
    bool set = false;
};

ActionStamp g_approved;
ActionStamp g_last;

} // namespace

int VerityActionElapsed(const Sysutils::TTimeStamp& now, int last_tick, int elapsed)
{
    if (!VerityFixOn(VerityFix::ActionTimerCountsDate))
        return elapsed;
    if (!g_last.set || g_last.tick != last_tick)
        return elapsed; // no action of ours at that tick (the constructor's 9000000): the original's
    const long long gap = (static_cast<long long>(now.Date) - g_last.date) * kTicksPerDay + now.Time / 10 - last_tick;
    if (gap < 0 || gap > kTicksPerDay)
        return static_cast<int>(kTicksPerDay);
    return static_cast<int>(gap);
}

void VerityActionApproved(const Sysutils::TTimeStamp& now)
{
    g_approved.date = now.Date;
    g_approved.tick = now.Time / 10;
    g_approved.set = true;
}

void VerityActionCommitted()
{
    if (g_approved.set)
        g_last = g_approved;
}

void VerityResetActionDateForTest()
{
    g_approved = ActionStamp{};
    g_last = ActionStamp{};
}
