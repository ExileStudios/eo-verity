// SEMANTICS.md S-TIMER: the game timer's schedule comes from the clock, never from the OS timer, so the game runs at
// the same speed on every platform; a late wake-up drops the missed ticks, as WM_TIMER did.
#include "app/Timers.h"

#include <ExtCtrls.hpp>

#include <boost/asio/io_context.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

using verity::app::TickSchedule;
using Clock = TickSchedule::Clock;
using namespace std::chrono_literals;

namespace {

// Drives a schedule with a fake clock: each wake-up comes `lateness()` after the boundary it waited for. Returns the
// ticks fired for the boundaries in the first `seconds`.
template <class Lateness> std::int64_t simulate(double tickMs, int seconds, Lateness lateness)
{
    const Clock::time_point start{};
    TickSchedule schedule(TickSchedule::Period(tickMs), start);
    const Clock::time_point end = start + std::chrono::seconds(seconds);
    std::int64_t ticks = 0;
    while (true) {
        if (schedule.next() > end) {
            return ticks;
        }
        const Clock::time_point wake = schedule.next() + lateness();
        if (schedule.due(wake)) {
            ++ticks;
        }
    }
}

} // namespace

TEST(TickSchedule, PeriodsAreExact)
{
    EXPECT_EQ(TickSchedule::Period(15.625), 15625us);
    EXPECT_EQ(TickSchedule::Period(10), 10ms);
    EXPECT_EQ(TickSchedule::Period(1000), 1s);
}

// On time, or late by less than a period (any OS's wake-up jitter at 1 ms resolution): every boundary ticks once.
// The count depends on the period alone: 64 a second at 15.625 ms, 100 at 10 ms.
TEST(TickSchedule, TheTickCountDependsOnThePeriodOnly)
{
    EXPECT_EQ(simulate(15.625, 600, [] { return Clock::duration::zero(); }), 64 * 600);
    EXPECT_EQ(simulate(10.0, 600, [] { return Clock::duration::zero(); }), 100 * 600);
    std::mt19937 rng(1); // NOLINT(bugprone-random-generator-seed): fixed seed, the same jitter every run
    std::uniform_int_distribution<int> jitterUs(0, 15000);
    EXPECT_EQ(simulate(15.625, 600, [&] { return std::chrono::microseconds(jitterUs(rng)); }), 64 * 600);
    EXPECT_EQ(simulate(10.0, 600, [&] { return std::chrono::microseconds(jitterUs(rng) % 9000); }), 100 * 600);
}

// Each tick on time moves the next boundary by exactly one period: the boundaries are start + k * 15.625 ms, with
// no rounding that adds up (64 of them are exactly 1 s).
TEST(TickSchedule, BoundariesAreOnTheGrid)
{
    TickSchedule s(TickSchedule::Period(15.625), Clock::time_point{});
    for (int k = 1; k <= 64; ++k) {
        ASSERT_EQ(s.next(), Clock::time_point{} + k * 15625us) << "boundary " << k;
        ASSERT_TRUE(s.due(s.next()));
    }
    EXPECT_EQ(s.next(), Clock::time_point{} + 1s + 15625us);
}

// A wake-up a whole period or more late fires once and drops the missed ticks: no catching up.
TEST(TickSchedule, MissedTicksAreDroppedNotCaughtUp)
{
    TickSchedule s(TickSchedule::Period(15.625), Clock::time_point{});
    EXPECT_FALSE(s.due(Clock::time_point{} + 15ms));
    EXPECT_TRUE(s.due(Clock::time_point{} + 100ms));     // boundaries 15.625 ... 93.75 passed: one tick
    EXPECT_EQ(s.next(), Clock::time_point{} + 109375us); // the first boundary after 100 ms
    EXPECT_FALSE(s.due(Clock::time_point{} + 109ms));
    EXPECT_TRUE(s.due(Clock::time_point{} + 109375us));
    // Late by 3.5 periods every time: the ticks wait for boundaries 1, 5, 9, ... periods: one in four.
    EXPECT_EQ(simulate(15.625, 60, [] { return 54687500ns; }), 64 * 60 / 4);
}

// The real service's ticks, at most 129 or as many as come in 6 s: when it started, and the time of each tick.
namespace {
struct RealRun {
    Clock::time_point start;
    std::vector<Clock::time_point> ticks;
};

RealRun RealTicks()
{
    boost::asio::io_context io;
    verity::app::TimerService service(io, 15.625);
    Extctrls::TTimer timer; // no scheduler is installed here: the service is driven directly
    service.setMainTimer(&timer);
    RealRun run;
    timer.OnTimer = [&](auto* /*sender*/) {
        run.ticks.push_back(Clock::now());
        if (run.ticks.size() == 129) {
            service.stop(&timer);
            io.stop();
        }
    };
    run.start = Clock::now();  // the schedule's start is a few microseconds later, inside start()
    service.start(&timer, 10); // the game timer's 10 ms runs at tick_ms
    io.run_for(6s);
    return run;
}

} // namespace

// The real service on this platform, a smoke test: the ticks come on the 15.625 ms grid from its start, at roughly
// that rate. The rate to the microsecond is the fake-clock tests' (above): a real run on a busy host, at idle
// priority, wakes late by whatever the host makes it, and a test that fails there proves nothing about the rule.
// Each tick falls in one period of the grid, (time since the start) / 15.625 ms rounded down. A tick's time is read
// after the service decided to fire, and the run's start a little before the service's own, so a tick that woke just
// before a boundary can read just past it: a tick read less than 2 ms past a boundary may belong to the period before.
// Each tick takes the first period open to it after the previous tick's. What any host meets:
// - at most one tick per period: a late wake-up drops the missed ticks, never catches up (a 10 ms service puts two
//   ticks in one period within a few ticks, most of them far from a boundary);
// - at least 16 pairs of ticks in consecutive periods (a service at twice the period has none);
// - the median gap of those pairs within 5 ms of 15.625 ms. The median, as a busy host's late wake-ups move single
//   gaps by up to a period either way; a service 5 ms off the rate is wrong on every gap.
// Dropped ticks are by design (WM_TIMER dropped them too) and only reported.
TEST(TimerService, TicksFollowTheGridOnABusyHost)
{
    const RealRun run = RealTicks();
    const double period = 0.015625;
    const double readLate = 0.002; // how far past a boundary a tick of the period before may be read
    std::vector<std::int64_t> periods;
    periods.reserve(run.ticks.size());
    for (const auto tick : run.ticks) {
        const double since = std::chrono::duration<double>(tick - run.start).count();
        const auto latest = static_cast<std::int64_t>(std::floor(since / period));
        const auto earliest = static_cast<std::int64_t>(std::floor((since - readLate) / period));
        periods.push_back(periods.empty() ? latest : std::clamp(periods.back() + 1, earliest, latest));
    }
    std::vector<double> gaps;
    std::int64_t dropped = 0;
    for (std::size_t i = 1; i < periods.size(); ++i) {
        EXPECT_GT(periods[i], periods[i - 1]) << "two ticks in period " << periods[i];
        if (periods[i] == periods[i - 1] + 1) {
            gaps.push_back(std::chrono::duration<double>(run.ticks[i] - run.ticks[i - 1]).count());
        } else if (periods[i] > periods[i - 1]) {
            dropped += periods[i] - periods[i - 1] - 1;
        }
    }
    ASSERT_GE(gaps.size(), 16U) << run.ticks.size() << " ticks in 6 s, " << dropped << " dropped by a busy host";
    std::nth_element(gaps.begin(), gaps.begin() + static_cast<std::ptrdiff_t>(gaps.size() / 2), gaps.end());
    EXPECT_NEAR(gaps[gaps.size() / 2], period, 0.005)
        << gaps.size() << " consecutive pairs, " << dropped << " ticks dropped by a busy host";
}
