#include "app/Timers.h"

#include <ExtCtrls.hpp>

#if defined(_WIN32)
// winmm's timeBeginPeriod/timeEndPeriod, declared here so that windows.h stays out of a unit that includes the VCL
// stand-ins (their names overlap).
extern "C" __declspec(dllimport) unsigned __stdcall timeBeginPeriod(unsigned period);
extern "C" __declspec(dllimport) unsigned __stdcall timeEndPeriod(unsigned period);
#endif

namespace verity::app {

TimerService::TimerService(boost::asio::io_context& io, double tickMs) : io_(io), tickMs_(tickMs)
{
#if defined(_WIN32)
    // Waits on Windows otherwise end on the 15.625 ms system tick: a 15.625 ms period would then often wake a whole
    // tick late and drop it. 1 ms keeps every wake-up within a fraction of a period, as on Linux; the schedule itself
    // comes from the steady clock either way. Since Windows 10 2004 this applies to this process only.
    timeBeginPeriod(1);
#endif
}

// boost's cancel() throws only when the OS refuses to cancel a timer it owns; that ends the process, as it always did.
TimerService::~TimerService() // NOLINT(bugprone-exception-escape): see above
{
    for (auto& [timer, entry] : timers_) {
        entry->active = false;
        entry->timer.cancel();
    }
#if defined(_WIN32)
    timeEndPeriod(1);
#endif
}

void TimerService::start(Extctrls::TTimer* timer, int intervalMs)
{
    stop(timer);
    // tick_ms replaces the 10 ms the original asks of its game timer.
    const double ms = timer == mainTimer_ && intervalMs == 10 ? tickMs_ : static_cast<double>(intervalMs);
    auto entry = std::make_shared<Entry>(io_, TickSchedule(TickSchedule::Period(ms), TickSchedule::Clock::now()));
    timers_[timer] = entry;
#if defined(VERITY_TEST_HOOKS)
    if (manual_ && timer == mainTimer_) {
        return; // fired by fireMain only
    }
#endif
    arm(timer, entry);
}

#if defined(VERITY_TEST_HOOKS)
void TimerService::fireMain(int count)
{
    for (int i = 0; i < count && mainTimer_ != nullptr && timers_.count(mainTimer_) != 0; ++i) {
        mainTimer_->fire();
    }
}
#endif

void TimerService::stopAll()
{
    for (auto& [owner, entry] : timers_) {
        static_cast<void>(owner);
        entry->active = false;
        entry->timer.cancel();
    }
    timers_.clear();
}

void TimerService::stop(Extctrls::TTimer* timer)
{
    const auto it = timers_.find(timer);
    if (it != timers_.end()) {
        it->second->active = false;
        it->second->timer.cancel();
        timers_.erase(it);
    }
}

void TimerService::arm(Extctrls::TTimer* owner, const std::shared_ptr<Entry>& entry)
{
    entry->timer.expires_at(entry->schedule.next());
    entry->timer.async_wait([this, owner, entry](const boost::system::error_code& ec) {
        if (ec || !entry->active) {
            return;
        }
        if (!entry->schedule.due(TickSchedule::Clock::now())) {
            arm(owner, entry); // woken early (never by asio, but cheap to be sure)
            return;
        }
        owner->fire(); // may stop or restart this timer
        if (entry->active) {
            arm(owner, entry);
        }
    });
}

} // namespace verity::app
