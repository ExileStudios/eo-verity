// <ExtCtrls.hpp> of C++Builder 5: TTimer, as far as the 0.0.28 client uses it.
//
// A TTimer posted WM_TIMER to its window; the message loop ran OnTimer on the main thread, at most once per
// pending WM_TIMER (Windows coalesces them) and never faster than USER_TIMER_MINIMUM (10 ms). The platform keeps
// that: a due timer fires once on the main thread between loop passes, however late it is.
#pragma once
#include <vcl.h> // the VCL core and Win32 names every unit had before this header

#include <compat/Classes.h>
#include <compat/Property.h>

namespace Extctrls {

class TTimer : public Classes::TComponent {
public:
    explicit TTimer(Classes::TComponent* owner = nullptr);
    ~TTimer() override;

    bool GetEnabled() const { return enabled_; }
    void SetEnabled(bool value);
    unsigned GetInterval() const { return interval_; }
    void SetInterval(unsigned value);

    compat::Property<TTimer, bool, &TTimer::GetEnabled, &TTimer::SetEnabled> Enabled{this};
    compat::Property<TTimer, unsigned, &TTimer::GetInterval, &TTimer::SetInterval> Interval{this};
    Classes::TNotifyEvent OnTimer;

private:
    // Starts or stops the platform timer for the current Enabled and Interval.
    void Rearm();

    bool enabled_ = true;
    unsigned interval_ = 1000;
    unsigned timer_id_ = 0;
};

} // namespace Extctrls

using namespace Extctrls; // NOLINT(google-global-names-in-headers): the VCL opened its namespaces the same way
