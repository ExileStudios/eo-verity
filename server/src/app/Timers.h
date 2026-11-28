// TTimer on the event loop (SEMANTICS.md S-TIMER).
//
// The original's timers were WM_TIMER: a tick comes on each period boundary, and a tick that could not run on time is
// not repeated. The game timer asks for 10 ms but, on a standard Windows host (64 Hz timer), ran every 15.625 ms;
// [server] tick_ms sets its period, 15.625 by default. The schedule is computed from a steady clock and never from
// the host's timer granularity, so the game runs at the same speed on Windows, Linux and in Docker.
#pragma once

#include <boost/asio/io_context.hpp>
#include <boost/asio/steady_timer.hpp>

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>

namespace Extctrls {
class TTimer;
}

namespace verity::app {

// One timer's period boundaries: start + period, start + 2 * period, ... A wake-up at `now` fires once if a boundary
// has passed, and the next boundary is the first one still ahead: ticks missed by a late wake-up are dropped, not
// caught up (WM_TIMER's rule). Pure arithmetic on time points, so it can be driven by a fake clock.
class TickSchedule {
public:
    using Clock = std::chrono::steady_clock;

    TickSchedule(Clock::duration period, Clock::time_point start) : period_(period), next_(start + period) {}

    // The boundary the timer waits for.
    Clock::time_point next() const { return next_; }

    // True when a tick is due at `now` (then the schedule moves to the first boundary after `now`).
    bool due(Clock::time_point now)
    {
        if (now < next_) {
            return false;
        }
        const auto late = now - next_;
        next_ += period_ * (late / period_ + 1);
        return true;
    }

    // A period in milliseconds (fractions allowed: 15.625) as the clock's duration, exactly where it can be.
    static Clock::duration Period(double ms)
    {
        return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(ms));
    }

private:
    Clock::duration period_;
    Clock::time_point next_;
};

// Every TTimer of the units, on one io_context. The game timer (the main timer's Interval = 10) runs at tick_ms.
class TimerService {
public:
    TimerService(boost::asio::io_context& io, double tickMs);
    TimerService(const TimerService&) = delete;
    TimerService& operator=(const TimerService&) = delete;
    TimerService(TimerService&&) = delete;
    TimerService& operator=(TimerService&&) = delete;
    ~TimerService();

    void setMainTimer(Extctrls::TTimer* timer) { mainTimer_ = timer; }
    void start(Extctrls::TTimer* timer, int intervalMs);
    void stop(Extctrls::TTimer* timer);
    // Every timer stops for good (the process is ending: Application->Terminate).
    void stopAll();
#if defined(VERITY_TEST_HOOKS)
    // Lockstep replays (compat/TestHooks.h): the game timer fires only through fireMain, as often as the original's
    // trace says; the other timers keep their schedule.
    void setManual(bool manual) { manual_ = manual; }
    void fireMain(int count);
#endif

private:
    struct Entry {
        Entry(boost::asio::io_context& io, TickSchedule s) : timer(io), schedule(s) {}
        boost::asio::steady_timer timer;
        TickSchedule schedule;
        bool active = true;
    };
    void arm(Extctrls::TTimer* owner, const std::shared_ptr<Entry>& entry);

    boost::asio::io_context& io_;
    double tickMs_;
    Extctrls::TTimer* mainTimer_ = nullptr;
    std::map<Extctrls::TTimer*, std::shared_ptr<Entry>> timers_;
#if defined(VERITY_TEST_HOOKS)
    bool manual_ = false;
#endif
};

} // namespace verity::app
