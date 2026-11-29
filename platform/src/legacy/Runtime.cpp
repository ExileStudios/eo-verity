#include "Runtime.h"

#include <compat/BorlandRandom.h>
#include <verity/legacy/Loop.h>

#include <algorithm>
#include <cmath>

namespace verity::legacy {

Display& Display::Instance()
{
    static Display display;
    return display;
}

void Display::SetPrimary(std::shared_ptr<gfx::PixelBuffer> primary, bool fullscreen)
{
    primary_ = std::move(primary);
    fullscreen_ = fullscreen;
    dirty_ = true;
}

void Display::ClearPrimary()
{
    primary_.reset();
    dirty_ = true;
}

Scheduler& Scheduler::Instance()
{
    static Scheduler scheduler;
    return scheduler;
}

unsigned Scheduler::Add(Kind kind, std::uint32_t interval_ms, std::function<void()> callback)
{
    double interval = std::max<double>(interval_ms, 1.0);
    if (kind == Kind::kWindowMessage)
        interval = std::max<double>(interval, kMinimumTimerMs);
    const unsigned id = next_id_++;
    timers_.push_back(Timer{id, kind, interval, interval, -1.0, std::move(callback)});
    return id;
}

double Scheduler::ClockPeriodMs() const
{
    const bool high_resolution =
        std::any_of(timers_.begin(), timers_.end(), [](const Timer& t) { return t.kind == Kind::kMultimedia; });
    return high_resolution ? kHighResolutionTickMs : kSystemTickMs;
}

double Scheduler::SleepDeadlineMs(double now_ms, std::uint32_t ms) const
{
    if (ms == 0)
        return now_ms;
    const double period = ClockPeriodMs();
    return std::ceil((now_ms + ms) / period) * period;
}

double Scheduler::NextDueMs(double now_ms, double none_ms) const
{
    double next = none_ms;
    for (const Timer& timer : timers_)
        next = std::min(next, timer.due_ms < 0 ? now_ms : timer.due_ms);
    return next;
}

double Scheduler::NextDueMs(Kind kind, double now_ms, double none_ms) const
{
    double next = none_ms;
    for (const Timer& timer : timers_) {
        if (timer.kind == kind)
            next = std::min(next, timer.due_ms < 0 ? now_ms : timer.due_ms);
    }
    return next;
}

bool Scheduler::Has(Kind kind) const
{
    return std::any_of(timers_.begin(), timers_.end(), [kind](const Timer& t) { return t.kind == kind; });
}

bool Scheduler::Remove(unsigned id)
{
    const auto found = std::find_if(timers_.begin(), timers_.end(), [id](const Timer& t) { return t.id == id; });
    if (found == timers_.end())
        return false;
    timers_.erase(found);
    return true;
}

int Scheduler::RunDue(std::uint64_t now_ms)
{
    const double now = static_cast<double>(now_ms);
    int ran = 0;
    // Callbacks may add or remove timers: walk by id over a snapshot of the ids.
    std::vector<unsigned> ids;
    ids.reserve(timers_.size());
    for (const Timer& timer : timers_)
        ids.push_back(timer.id);
    for (const unsigned id : ids) {
        auto find = [&]() {
            return std::find_if(timers_.begin(), timers_.end(), [id](const Timer& t) { return t.id == id; });
        };
        auto timer = find();
        if (timer == timers_.end())
            continue;
        // A window timer counts whole clock interrupts: its period is the interval rounded up to them, taken again
        // at each re-arm (the resolution changes with the multimedia timer's lifetime).
        if (timer->kind == Kind::kWindowMessage && (timer->due_ms < 0 || now >= timer->due_ms)) {
            const double period = ClockPeriodMs();
            timer->interval_ms = std::ceil(timer->requested_ms / period - 1e-9) * period;
        }
        if (timer->due_ms < 0)
            timer->due_ms = now + timer->interval_ms;
        if (now < timer->due_ms)
            continue;
        int owed = static_cast<int>((now - timer->due_ms) / timer->interval_ms) + 1;
        if (timer->kind == Kind::kWindowMessage)
            owed = 1;
        else if (owed > kMaxOwedTicks) {
            dropped_ticks_ += static_cast<std::uint64_t>(owed - kMaxOwedTicks);
            owed = kMaxOwedTicks;
        }
        // The next due time keeps the timer's phase; a dropped or coalesced backlog moves it past now.
        const double next_due =
            timer->due_ms + timer->interval_ms * std::floor((now - timer->due_ms) / timer->interval_ms + 1.0);
        const Kind kind = timer->kind;
        const double interval = timer->interval_ms;
        timer->due_ms = next_due;
        for (int tick = 0; tick < owed; ++tick) {
            if (kind == Kind::kMultimedia) {
                const double late = now - (next_due - interval * (owed - tick));
                late_sum_ms_ += late;
                late_max_ms_ = std::max(late_max_ms_, late);
                ++multimedia_ticks_;
                last_multimedia_tick_ms_ = next_due - interval * (owed - tick);
            } else {
                ++window_ticks_;
            }
            const std::function<void()> callback = timer->callback;
            callback();
            ++ran;
            timer = find();
            if (timer == timers_.end())
                break;
        }
    }
    return ran;
}

Keyboard& Keyboard::Instance()
{
    static Keyboard keyboard;
    return keyboard;
}

void Keyboard::Apply(const host::Event& event)
{
    using host::EventType;
    if ((event.type == EventType::kKeyDown || event.type == EventType::kKeyUp) && event.scan_code > 0 &&
        event.scan_code < static_cast<int>(keys_.size()))
        keys_[static_cast<std::size_t>(event.scan_code)] = event.type == EventType::kKeyDown;
    // A window losing the focus gets no key-up for the keys still held.
    if (event.type == EventType::kFocusLost)
        keys_.fill(false);
}

bool Keyboard::Down(int scan_code) const
{
    return scan_code > 0 && scan_code < static_cast<int>(keys_.size()) && keys_[static_cast<std::size_t>(scan_code)];
}

std::vector<Scktcomp::TClientSocket*>& LiveSockets()
{
    static std::vector<Scktcomp::TClientSocket*> sockets;
    return sockets;
}

namespace {
std::vector<std::function<void()>>& BeforeIdleHooks()
{
    static std::vector<std::function<void()>> hooks;
    return hooks;
}
std::vector<std::function<void()>>& AfterIdleHooks()
{
    static std::vector<std::function<void()>> hooks;
    return hooks;
}
std::vector<std::function<void()>>& MessageHooks()
{
    static std::vector<std::function<void()>> hooks;
    return hooks;
}
std::vector<std::function<void()>>& MouseButtonHooks()
{
    static std::vector<std::function<void()>> hooks;
    return hooks;
}
} // namespace

void AddMouseButtonHook(std::function<void()> hook)
{
    if (hook)
        MouseButtonHooks().push_back(std::move(hook));
}

void RunMouseButtonHooks()
{
    for (const std::function<void()>& hook : MouseButtonHooks())
        hook();
}

void AddMessageHook(std::function<void()> hook)
{
    if (hook)
        MessageHooks().push_back(std::move(hook));
}

void RunMessageHooks()
{
    for (const std::function<void()>& hook : MessageHooks())
        hook();
}

void AddIdleHooks(std::function<void()> before, std::function<void()> after)
{
    if (before)
        BeforeIdleHooks().push_back(std::move(before));
    if (after)
        AfterIdleHooks().push_back(std::move(after));
}

void RunBeforeIdleHook()
{
    for (const std::function<void()>& hook : BeforeIdleHooks())
        hook();
}

void RunAfterIdleHook()
{
    for (const std::function<void()>& hook : AfterIdleHooks())
        hook();
}

namespace {
bool text_entry = false;
} // namespace

void SetTextEntry(bool active)
{
    text_entry = active;
}

bool TextEntry()
{
    return text_entry;
}

std::uint64_t MultimediaTicks()
{
    return Scheduler::Instance().multimedia_ticks();
}

double LastMultimediaTickMs()
{
    return Scheduler::Instance().last_multimedia_tick_ms();
}

void RunOnTimerThreadSeed(const std::function<void()>& callback)
{
    static compat::borland::RandomState timer_thread; // a new thread's seed: lo = 1, hi = 0
    compat::borland::SetThreadState(&timer_thread);
    try {
        callback();
    } catch (...) {
        compat::borland::SetThreadState(nullptr);
        throw;
    }
    compat::borland::SetThreadState(nullptr);
}

} // namespace verity::legacy
