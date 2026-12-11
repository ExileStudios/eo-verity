// A-ACTIONDATE: [game] action_timer_counts_date, the gap since a player's last action (verity_port.h).
#include "verity_port.h"

#include <compat/SysUtils.h>

#include <atomic>

namespace verity::port {

namespace {
std::atomic<bool> g_actionTimerCountsDate{false};
} // namespace

bool ActionTimerCountsDate()
{
    return g_actionTimerCountsDate.load();
}

void SetActionTimerCountsDate(bool on)
{
    g_actionTimerCountsDate.store(on);
}

long long ActionGapMs(const Sysutils::TTimeStamp& now, const Sysutils::TTimeStamp& last)
{
    const long long ms = static_cast<long long>(now.Time) - last.Time;
    if (!g_actionTimerCountsDate.load()) {
        return ms; // the original's: the times of day alone
    }
    const long long gap = (static_cast<long long>(now.Date) - last.Date) * Sysutils::kMSecsPerDay + ms;
    return gap < 0 ? kActionGapUnknownMs : gap;
}

} // namespace verity::port
