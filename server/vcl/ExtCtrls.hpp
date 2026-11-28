// <ExtCtrls.hpp>: TPanel (a caption only) and TTimer on the port's event loop (ADAPTATIONS.md A-TIMER).
#pragma once

#include <vcl.h>

#include <compat/Property.h>

#include <functional>

namespace Extctrls {

class TPanel : public TComponent {
public:
    explicit TPanel(TComponent* owner = nullptr) : TComponent(owner) {}
    AnsiString Caption; // NOLINT(misc-non-private-member-variables-in-classes)
    AnsiString Hint;    // NOLINT(misc-non-private-member-variables-in-classes)
};

// Fires OnTimer every Interval ms while Enabled. Like WM_TIMER, a late tick is not repeated to catch up: the next
// one is due one interval after the tick ran.
class TTimer : public TComponent {
public:
    explicit TTimer(TComponent* owner = nullptr);
    ~TTimer() override;

    bool GetEnabled() const { return enabled_; }
    void SetEnabled(bool value);
    int GetInterval() const { return interval_; }
    void SetInterval(int value);

    compat::Property<TTimer, bool, &TTimer::GetEnabled, &TTimer::SetEnabled> Enabled;
    compat::Property<TTimer, int, &TTimer::GetInterval, &TTimer::SetInterval> Interval;
    TNotifyEvent OnTimer; // NOLINT(misc-non-private-member-variables-in-classes)

    // The scheduler the application installs: start(intervalMs) / stop(). Port internals.
    struct Scheduler {
        std::function<void(TTimer* timer, int intervalMs)> start;
        std::function<void(TTimer* timer)> stop;
    };
    static void SetScheduler(Scheduler scheduler);
    void fire();

private:
    void restart();
    bool enabled_ = true;
    int interval_ = 1000; // the VCL default
};

} // namespace Extctrls

using namespace Extctrls; // NOLINT(google-global-names-in-headers): the VCL did the same
