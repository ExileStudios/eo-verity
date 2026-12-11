// The small VCL pieces: Application, TApplicationEvents, MessageDlg, TTimer (ADAPTATIONS.md A-APP, A-TIMER).
#include <AppEvnts.hpp>
#include <Dialogs.hpp>
#include <ExtCtrls.hpp>
#include <Forms.hpp>
#include <verity_port.h>

#include <algorithm>
#include <atomic>
#include <exception>
#include <utility>

namespace Forms {

namespace {
// NOLINTNEXTLINE(bugprone-throwing-static-initialization,cert-err58-cpp): the VCL's Application, built before main
TApplication g_application;
} // namespace

TApplication* Application = &g_application;

void TApplication::Terminate()
{
    Terminated = true;
    if (onTerminate) {
        onTerminate();
    }
}

// TApplication.HandleException: a VCL exception (not EAbort) goes to OnException, or is shown; anything else is
// shown. "Shown" is the port's log.
void TApplication::HandleException(TObject* sender)
{
    const std::exception_ptr current = std::current_exception();
    if (!current) {
        return;
    }
    try {
        std::rethrow_exception(current);
    } catch (Sysutils::Exception& e) {
        bool handled = false;
        for (auto* events : Appevnts::TApplicationEvents::all()) {
            if (events->OnException) {
                events->OnException(sender, &e);
                handled = true;
            }
        }
        if (!handled && onUnhandled) {
            onUnhandled(e.Message);
        }
    } catch (const std::exception& e) {
        if (onUnhandled) {
            onUnhandled(AnsiString("Exception: ") + e.what());
        }
    } catch (...) {
        if (onUnhandled) {
            onUnhandled("Unknown exception");
        }
    }
}

} // namespace Forms

namespace Appevnts {

namespace {
std::vector<TApplicationEvents*>& registry()
{
    static std::vector<TApplicationEvents*> instances;
    return instances;
}
} // namespace

TApplicationEvents::TApplicationEvents(TComponent* owner) : TComponent(owner)
{
    registry().push_back(this);
}

TApplicationEvents::~TApplicationEvents()
{
    auto& r = registry();
    r.erase(std::remove(r.begin(), r.end(), this), r.end());
}

const std::vector<TApplicationEvents*>& TApplicationEvents::all()
{
    return registry();
}

} // namespace Appevnts

namespace Dialogs {

namespace {
std::function<void(TMsgDlgType, const AnsiString&)>& sink()
{
    static std::function<void(TMsgDlgType, const AnsiString&)> s;
    return s;
}
} // namespace

// The box is not shown; the text goes to the log and the call returns as if OK was pressed.
int MessageDlg(const AnsiString& msg, TMsgDlgType type, TMsgDlgButtons /*buttons*/, int /*helpContext*/)
{
    if (sink()) {
        sink()(type, msg);
    }
    constexpr int kMrOk = 1;
    return kMrOk;
}

void SetMessageDlgSink(std::function<void(TMsgDlgType type, const AnsiString& msg)> s)
{
    sink() = std::move(s);
}

} // namespace Dialogs

namespace Extctrls {

namespace {
TTimer::Scheduler& scheduler()
{
    static TTimer::Scheduler s;
    return s;
}
} // namespace

TTimer::TTimer(TComponent* owner) : TComponent(owner), Enabled(this), Interval(this) {}

TTimer::~TTimer()
{
    if (scheduler().stop) {
        scheduler().stop(this);
    }
}

void TTimer::SetScheduler(Scheduler s)
{
    scheduler() = std::move(s);
}

void TTimer::SetEnabled(bool value)
{
    if (value == enabled_) {
        return;
    }
    enabled_ = value;
    restart();
}

void TTimer::SetInterval(int value)
{
    if (value == interval_) {
        return;
    }
    interval_ = value;
    restart();
}

// TTimer.UpdateTimer: the timer runs while Enabled, Interval > 0 and OnTimer is assigned.
void TTimer::restart()
{
    if (scheduler().stop) {
        scheduler().stop(this);
    }
    if (enabled_ && interval_ > 0 && OnTimer && scheduler().start) {
        scheduler().start(this, interval_);
    }
}

void TTimer::fire()
{
    if (!enabled_ || !OnTimer) {
        return;
    }
    try {
        OnTimer(this);
    } catch (...) {
        Forms::Application->HandleException(this);
    }
}

} // namespace Extctrls

namespace verity::port {

namespace {
std::atomic<bool> g_licenceRequired{false};
std::atomic<bool> g_refusedStepRefresh{true};
std::atomic<bool> g_viewEdgeUpdates{false};
std::atomic<bool> g_countLevelUpKills{false};
std::atomic<bool> g_restoreHpOnRespawn{false};
std::atomic<bool> g_dropStaleTrades{false};
std::atomic<bool> g_guildCreateAllMembers{false};
} // namespace

bool LicenceRequired()
{
    return g_licenceRequired.load();
}

void SetLicenceRequired(bool required)
{
    g_licenceRequired.store(required);
}

bool RefusedStepRefresh()
{
    return g_refusedStepRefresh.load();
}

void SetRefusedStepRefresh(bool refresh)
{
    g_refusedStepRefresh.store(refresh);
}

bool ViewEdgeUpdates()
{
    return g_viewEdgeUpdates.load();
}

void SetViewEdgeUpdates(bool on)
{
    g_viewEdgeUpdates.store(on);
}

bool CountLevelUpKills()
{
    return g_countLevelUpKills.load();
}

void SetCountLevelUpKills(bool on)
{
    g_countLevelUpKills.store(on);
}

bool RestoreHpOnRespawn()
{
    return g_restoreHpOnRespawn.load();
}

void SetRestoreHpOnRespawn(bool on)
{
    g_restoreHpOnRespawn.store(on);
}

bool DropStaleTrades()
{
    return g_dropStaleTrades.load();
}

void SetDropStaleTrades(bool on)
{
    g_dropStaleTrades.store(on);
}

bool GuildCreateAllMembers()
{
    return g_guildCreateAllMembers.load();
}

void SetGuildCreateAllMembers(bool on)
{
    g_guildCreateAllMembers.store(on);
}

} // namespace verity::port
