// VCL Forms, Controls, Dialogs, ExtCtrls and AppEvnts stand-ins: the form's virtual window, the application loop,
// the screen cursor, the mouse, message boxes, TTimer and TApplicationEvents.
#include <vcl.h>

#include <AppEvnts.hpp>
#include <ExtCtrls.hpp>
#include <ScktComp.hpp>

#include "KeyPacing.h"
#include "Runtime.h"
#include "TypingHold.h"

#include <verity/host/Host.h>
#include <verity/legacy/Loop.h>
#include <verity/net/Resume.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <string>
#include <vector>

namespace {

using verity::legacy::kCaptionHeight;
using verity::legacy::kDesktopHeight;
using verity::legacy::kDesktopWidth;

// The window frame of each border style (docs/client/ARCHITECTURE.md, "Window"): a caption above the client
// area, nothing at the sides or below. bsNone has no frame.
int CaptionHeight(Forms::TFormBorderStyle style)
{
    return style == Forms::bsNone ? 0 : kCaptionHeight;
}

std::vector<Appevnts::TApplicationEvents*>& EventComponents()
{
    static std::vector<Appevnts::TApplicationEvents*> components;
    return components;
}

Classes::TShiftState ShiftOf(unsigned bits)
{
    Classes::TShiftState shift;
    if (bits & verity::host::kShiftShift)
        shift << Classes::ssShift;
    if (bits & verity::host::kShiftAlt)
        shift << Classes::ssAlt;
    if (bits & verity::host::kShiftCtrl)
        shift << Classes::ssCtrl;
    if (bits & verity::host::kShiftLeft)
        shift << Classes::ssLeft;
    if (bits & verity::host::kShiftRight)
        shift << Classes::ssRight;
    if (bits & verity::host::kShiftMiddle)
        shift << Classes::ssMiddle;
    return shift;
}

bool g_active = true;           // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
Windows::TPoint g_cursor{0, 0}; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): screen coordinates

} // namespace

namespace Controls {

TMouse* Mouse = new TMouse; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

Windows::TPoint TMouse::GetCursorPos() const
{
    return g_cursor;
}

void TMouse::SetCursorPos(Windows::TPoint position)
{
    g_cursor = position;
}

} // namespace Controls

BOOL SetCursorPos(int x, int y)
{
    // The page cannot move the player's pointer; the position the game set is what it reads back until the
    // pointer moves again (ADAPTATIONS.md, platform stand-ins).
    g_cursor = Windows::TPoint(x, y);
    return 1;
}

namespace Forms {

TApplication* Application = new TApplication; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
TScreen* Screen = new TScreen;                // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

// TForm

TForm::TForm(Classes::TComponent* owner) : TControl(owner), font_(std::make_unique<Graphics::TFont>())
{
    Font = font_.get();
}

TForm::~TForm()
{
    DestroyComponents();
}

void TForm::DestroyComponents()
{
    while (!components_.empty())
        components_.pop_back();
}

void TForm::SetLeft(int value)
{
    left_ = value;
}

void TForm::SetTop(int value)
{
    top_ = value;
}

void TForm::SetWidth(int value)
{
    width_ = value;
    if (position_ == poScreenCenter)
        left_ = (kDesktopWidth - width_) / 2;
}

void TForm::SetHeight(int value)
{
    height_ = value;
    if (position_ == poScreenCenter)
        top_ = (kDesktopHeight - height_) / 2;
}

int TForm::GetClientWidth() const
{
    return width_;
}

void TForm::SetClientWidth(int value)
{
    SetWidth(value);
}

int TForm::GetClientHeight() const
{
    return height_ - CaptionHeight(border_style_);
}

void TForm::SetClientHeight(int value)
{
    SetHeight(value + CaptionHeight(border_style_));
}

TRect TForm::GetBoundsRect() const
{
    return TRect(left_, top_, left_ + width_, top_ + height_);
}

void TForm::SetBoundsRect(TRect value)
{
    left_ = value.left;
    top_ = value.top;
    width_ = value.right - value.left;
    height_ = value.bottom - value.top;
}

void TForm::SetPosition(TPosition value)
{
    position_ = value;
    if (position_ == poScreenCenter) {
        left_ = (kDesktopWidth - width_) / 2;
        top_ = (kDesktopHeight - height_) / 2;
    }
}

void TForm::SetBorderStyle(TFormBorderStyle value)
{
    // TCustomForm.SetBorderStyle recreates the window from the form's Left, Top, Width and Height, so the bounds stay
    // and the client area shrinks or grows by the frame. Dx_Draw1Create relies on it: it sets bsSingle on the
    // 640 x 480 form and sizes the offscreen surface from Width x Height, 640 x 480, the size of the client area the
    // window gets once FormCreate sets Height = 500.
    border_style_ = value;
}

void TForm::SetCaption(AnsiString value)
{
    caption_ = value;
}

HWND TForm::GetHandle() const
{
    return const_cast<TForm*>(this); // NOLINT(cppcoreguidelines-pro-type-const-cast): a handle names the window
}

void __fastcall TForm::Close()
{
    TCloseAction action = caHide;
    if (OnClose)
        OnClose(this, action);
    if (action != caNone && Application->GetMainForm() == this)
        Application->Terminate();
}

// TApplication

TApplication::TApplication() = default;

TApplication::~TApplication() = default;

bool TApplication::GetActive() const
{
    return g_active;
}

AnsiString TApplication::GetExeName() const
{
    // The program lives in the asset folder's root, where the original's Endless.exe sat beside its data.
    return ".\\Endless.exe";
}

HWND TApplication::GetHandle() const
{
    return const_cast<TApplication*>(this); // NOLINT(cppcoreguidelines-pro-type-const-cast)
}

void __fastcall TApplication::Initialize() {}

void TApplication::FormLoaded(TForm* form)
{
    if (form->OnCreate)
        form->OnCreate(form);
    form->VerityAfterCreate();
    if (!main_form_)
        main_form_ = form;
}

void __fastcall TApplication::Terminate()
{
    terminated_ = true;
}

void __fastcall TApplication::ShowException(Sysutils::Exception* e)
{
    verity::host::Current().ShowMessage(title_.c_str(), e ? e->Message.c_str() : "");
}

namespace {

// TApplication.HandleException: OnException handlers, else the standard message box.
void HandleException(TApplication& application, Sysutils::Exception& e)
{
    bool handled = false;
    for (Appevnts::TApplicationEvents* events : EventComponents())
        if (events->OnException) {
            events->OnException(&application, &e);
            handled = true;
        }
    if (!handled && application.OnException) {
        application.OnException(&application, &e);
        handled = true;
    }
    if (!handled)
        application.ShowException(&e);
}

template <class Action> void RunGuarded(TApplication& application, Action action)
{
    try {
        action();
    } catch (Sysutils::Exception& e) {
        HandleException(application, e);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "verity: uncaught %s\n", e.what());
        throw;
    }
}

void DeliverEvent(TApplication& application, TForm& form, const verity::host::Event& event)
{
    using verity::host::EventType;
    const Classes::TShiftState shift = ShiftOf(event.shift);
    switch (event.type) {
    case EventType::kKeyDown:
        if (form.OnKeyDown && event.virtual_key) {
            unsigned short key = static_cast<unsigned short>(event.virtual_key);
            form.OnKeyDown(&form, key, shift);
        }
        break;
    case EventType::kKeyUp:
        break;
    case EventType::kMouseDown:
    case EventType::kMouseUp: {
        const auto button = static_cast<Controls::TMouseButton>(event.button);
        auto& handler = event.type == EventType::kMouseDown ? form.OnMouseDown : form.OnMouseUp;
        if (handler)
            handler(&form, button, shift, event.x, event.y);
        verity::legacy::RunMouseButtonHooks();
        break;
    }
    case EventType::kMouseMove:
        if (form.OnMouseMove)
            form.OnMouseMove(&form, shift, event.x, event.y);
        break;
    case EventType::kMouseWheel: {
        Windows::TPoint position(event.x, event.y);
        bool handled = false;
        auto& handler = event.wheel > 0 ? form.OnMouseWheelUp : form.OnMouseWheelDown;
        if (handler)
            handler(&form, shift, position, handled);
        break;
    }
    case EventType::kFocusGained:
        g_active = true;
        for (Appevnts::TApplicationEvents* events : EventComponents())
            if (events->OnActivate)
                events->OnActivate(&application);
        if (application.OnActivate)
            application.OnActivate(&application);
        break;
    case EventType::kFocusLost:
        g_active = false;
        for (Appevnts::TApplicationEvents* events : EventComponents())
            if (events->OnDeactivate)
                events->OnDeactivate(&application);
        if (application.OnDeactivate)
            application.OnDeactivate(&application);
        break;
    case EventType::kMinimized:
        if (application.OnMinimize)
            application.OnMinimize(&application);
        break;
    case EventType::kRestored:
        if (application.OnRestore)
            application.OnRestore(&application);
        break;
    case EventType::kCloseRequested:
        form.Close();
        break;
    case EventType::kPaste:
        break;
    }
}

void TrackCursor(const TForm& form, const verity::host::Event& event)
{
    using verity::host::EventType;
    if (event.type == EventType::kMouseMove || event.type == EventType::kMouseDown ||
        event.type == EventType::kMouseUp || event.type == EventType::kMouseWheel) {
        const TRect bounds = form.GetBoundsRect();
        g_cursor = Windows::TPoint(bounds.left + event.x, bounds.top + CaptionHeight(form.GetBorderStyle()) + event.y);
    }
}

void PresentDisplay(const TForm* form, std::uint64_t passes)
{
    auto& display = verity::legacy::Display::Instance();
    if (!display.TakeDirty() || !display.Primary())
        return;
    const auto& primary = *display.Primary();
    verity::gfx::Rect area = verity::gfx::Bounds(primary);
    if (!display.Fullscreen() && form) {
        const TRect bounds = form->GetBoundsRect();
        const int top = bounds.top + CaptionHeight(form->GetBorderStyle());
        area = verity::gfx::Intersect(verity::gfx::Rect{bounds.left, top, bounds.right, bounds.bottom},
                                      verity::gfx::Bounds(primary));
    }
    verity::host::Current().Present(primary, area);
    const auto& scheduler = verity::legacy::Scheduler::Instance();
    verity::host::Current().ReportTiming({passes, scheduler.multimedia_ticks(), scheduler.window_ticks(),
                                          scheduler.late_sum_ms(), scheduler.late_max_ms()});
}

} // namespace

void __fastcall TApplication::Run()
{
    // TApplication.Run: until Terminate, handle the messages that arrived (input, socket notifications, timers),
    // then call OnIdle while it asks for more (Done = false), else wait for the next message.
    // Input and timer ticks are handled in time order: the ticks due before an event arrived run first, with the
    // keys and cursor as they were, so a long pass (a slow frame) does not show its later input to earlier ticks.
    // Ticks run no later than the time the input is known up to (Host::InputKnownMs): in a browser, a key let go
    // during a long pass is not yet delivered, and a tick past that moment would see it still held (XP's
    // DirectInput read the device as it stood at each tick); those ticks run on the next pass, after it. While the game
    // has a text box focused, a held text key also holds the ticks back until its release or the system's key repeat
    // has arrived (TypingHold.h): its release may still be on its way to the page.
    verity::host::Host& host = verity::host::Current();
    verity::legacy::Scheduler& scheduler = verity::legacy::Scheduler::Instance();
    // TApplication.Run shows the main form first (ShowMainForm): its OnShow.
    if (main_form_ && main_form_->OnShow)
        main_form_->OnShow(main_form_);
    constexpr std::uint32_t kWaitMs = 1;
    // A host that wakes for input and socket messages waits until the next timer is due, at most this long (a
    // window resize or the like wakes nothing).
    constexpr double kLongestWaitMs = 100;
    // Every key state the game acts on is seen by at least one multimedia tick, however late the input arrives: a
    // change that would replace a state no tick has polled waits for the next multimedia tick (KeyPacing.h). If that
    // tick is already due it runs first, otherwise the change and every event after it (order is kept) wait for the
    // next pass, and that pass's catch-up stops at the tick: the ticks owed past it run after the change, so a loop
    // that is behind does not hold a tapped key (or arrow) down through them. Input that arrives in time keeps its
    // own times: a tick already lies between changes 12 ms or more apart.
    using verity::host::EventType;
    verity::legacy::KeyPacing pacing;
    verity::legacy::TypingHold typing_hold;
    // How far the ticks may run: as far as the input is known, and not past a text key whose release may be late.
    const auto known_up_to = [&] {
        const std::uint64_t now = host.NowMs();
        return typing_hold.Limit(std::min(host.InputKnownMs(), now), now, verity::legacy::TextEntry());
    };
    std::vector<verity::host::Event> held; // input waiting for a tick, oldest first
    // While the client reconnects (Resume.h) the game underneath is logging in again, behind the page's
    // "Reconnecting..." box: the player's input is not delivered, except key releases, so no key stays down.
    const auto delivered = [](const verity::host::Event& event) {
        return !verity::net::resume::Session::Instance().Reconnecting() || event.type == EventType::kKeyUp;
    };
    const auto changes_keys = [&](const verity::host::Event& event) {
        if ((event.type != EventType::kKeyDown && event.type != EventType::kKeyUp) || event.scan_code <= 0 ||
            event.scan_code >= 256 || !delivered(event))
            return false;
        return verity::legacy::Keyboard::Instance().Down(event.scan_code) != (event.type == EventType::kKeyDown);
    };
    const auto unseen_change = [&](const verity::host::Event& event) {
        return changes_keys(event) && scheduler.Has(verity::legacy::Scheduler::Kind::kMultimedia) &&
               pacing.MustWait(event, scheduler.multimedia_ticks());
    };
    const auto typing_keys_down = [] {
        int down = 0;
        for (int scan_code = 1; scan_code < 256; ++scan_code) {
            if (!verity::legacy::KeyPacing::IsModifier(scan_code) &&
                verity::legacy::Keyboard::Instance().Down(scan_code))
                ++down;
        }
        return down;
    };
    std::uint64_t passes = 0;
    while (!terminated_) {
        ++passes;
        std::vector<verity::host::Event> events = std::move(held);
        held.clear();
        for (verity::host::Event& event : host.PollEvents())
            events.push_back(std::move(event));
        for (std::size_t at = 0; at < events.size(); ++at) {
            const verity::host::Event& event = events[at];
            RunGuarded(*this, [&] { scheduler.RunDue(std::min(event.time_ms, host.NowMs())); });
            if (terminated_)
                break;
            if (unseen_change(event)) {
                const double known = static_cast<double>(known_up_to());
                const double next = scheduler.NextDueMs(verity::legacy::Scheduler::Kind::kMultimedia, known, known + 1);
                if (next <= known)
                    RunGuarded(*this, [&] { scheduler.RunDue(static_cast<std::uint64_t>(std::ceil(next))); });
                if (terminated_)
                    break;
                if (unseen_change(event)) {
                    held.assign(events.begin() + static_cast<std::ptrdiff_t>(at), events.end());
                    break;
                }
            }
            if (!delivered(event))
                continue;
            const bool change = changes_keys(event);
            verity::legacy::Keyboard::Instance().Apply(event);
            typing_hold.Applied(event);
            if (change)
                pacing.Applied(event, scheduler.multimedia_ticks(), typing_keys_down());
            if (main_form_) {
                TrackCursor(*main_form_, event);
                RunGuarded(*this, [&] { DeliverEvent(*this, *main_form_, event); });
            }
            if (terminated_)
                break;
        }
        if (terminated_)
            break;
        for (Scktcomp::TClientSocket* socket : std::vector(verity::legacy::LiveSockets()))
            RunGuarded(*this, [&] { socket->DispatchPending(); });
        RunGuarded(*this, [&] { verity::legacy::RunMessageHooks(); });
        RunGuarded(*this, [&] { verity::net::resume::Session::Instance().RunPass(); });
        std::uint64_t catch_up = known_up_to();
        const bool typing_held = catch_up < std::min(host.InputKnownMs(), host.NowMs());
        if (!held.empty()) {
            const double tick = scheduler.NextDueMs(verity::legacy::Scheduler::Kind::kMultimedia,
                                                    static_cast<double>(catch_up), static_cast<double>(catch_up));
            catch_up = std::min(catch_up, static_cast<std::uint64_t>(std::ceil(tick)));
        }
        RunGuarded(*this, [&] { scheduler.RunDue(catch_up); });
        bool done = true;
        if (OnIdle) {
            RunGuarded(*this, [&] { verity::legacy::RunBeforeIdleHook(); });
            RunGuarded(*this, [&] { OnIdle(this, done); });
            RunGuarded(*this, [&] { verity::legacy::RunAfterIdleHook(); });
        }
        PresentDisplay(main_form_, passes);
        if (done && host.WakesForMessages()) {
            const double now = static_cast<double>(host.NowMs());
            double wait = scheduler.NextDueMs(now, now + kLongestWaitMs) - now;
            // Ticks held back for a text key wait for its release or a repeat (input ends the wait), or until the hold
            // gives up.
            if (typing_held) {
                const std::uint64_t gives_up = typing_hold.GivesUpAtMs();
                wait = gives_up > host.NowMs() ? static_cast<double>(gives_up) - now : kLongestWaitMs;
            }
            host.WaitForMessage(static_cast<std::uint32_t>(std::clamp(std::ceil(wait), 1.0, kLongestWaitMs)));
        } else if (done) {
            host.Sleep(kWaitMs);
        }
    }
    // The main form is destroyed with the application: OnDestroy, then its components.
    if (main_form_) {
        TForm* form = main_form_;
        main_form_ = nullptr;
        RunGuarded(*this, [&] {
            if (form->OnDestroy)
                form->OnDestroy(form);
        });
        delete form;
    }
}

// TScreen

int TScreen::GetWidth() const
{
    return kDesktopWidth;
}

int TScreen::GetHeight() const
{
    return kDesktopHeight;
}

void TScreen::SetCursor(Controls::TCursor value)
{
    cursor_ = value;
}

} // namespace Forms

// Dialogs

namespace Dialogs {

int __fastcall MessageDlg(const AnsiString& message, TMsgDlgType, TMsgDlgButtons buttons, int)
{
    // Dialogs.pas (Delphi 5): the buttons in TMsgDlgBtn order, their captions without the accelerator, and each one's
    // ModalResult.
    struct Button {
        TMsgDlgBtn button;
        const char* caption;
        TModalResult result;
    };
    static constexpr Button kButtons[] = {
        {mbYes, "Yes", mrYes},
        {mbNo, "No", mrNo},
        {mbOK, "OK", mrOk},
        {mbCancel, "Cancel", mrCancel},
        {mbAbort, "Abort", mrAbort},
        {mbRetry, "Retry", mrRetry},
        {mbIgnore, "Ignore", mrIgnore},
        {mbAll, "All", mrAll},
        {mbNoToAll, "No to All", mrNoToAll},
        {mbYesToAll, "Yes to All", mrYesToAll},
    };
    const TMsgDlgBtn default_button = buttons.Contains(mbOK) ? mbOK : buttons.Contains(mbYes) ? mbYes : mbRetry;
    const TMsgDlgBtn cancel_button = buttons.Contains(mbCancel) ? mbCancel : buttons.Contains(mbNo) ? mbNo : mbOK;
    std::vector<std::string> captions;
    std::vector<TModalResult> results;
    int default_index = 0;
    int cancel_index = -1;
    for (const Button& shown : kButtons) {
        if (!buttons.Contains(shown.button))
            continue;
        if (shown.button == default_button)
            default_index = static_cast<int>(captions.size());
        if (shown.button == cancel_button)
            cancel_index = static_cast<int>(captions.size());
        captions.emplace_back(shown.caption);
        results.push_back(shown.result);
    }
    // A set with none of them: the box has no button but closing it, which the VCL answered with mrCancel.
    if (captions.empty()) {
        verity::host::Current().ShowMessage(Forms::Application->GetTitle().c_str(), message.c_str());
        return mrCancel;
    }
    const int pressed = verity::host::Current().AskMessage(Forms::Application->GetTitle().c_str(), message.c_str(),
                                                           captions, default_index, cancel_index);
    if (pressed < 0 || pressed >= static_cast<int>(results.size()))
        return results[static_cast<std::size_t>(default_index)];
    return results[static_cast<std::size_t>(pressed)];
}

} // namespace Dialogs

// ExtCtrls

namespace Extctrls {

TTimer::TTimer(Classes::TComponent* owner) : TComponent(owner) {}

TTimer::~TTimer()
{
    SetEnabled(false);
}

void TTimer::SetEnabled(bool value)
{
    // TTimer.SetEnabled: only a change restarts the timer.
    if (value == enabled_)
        return;
    enabled_ = value;
    Rearm();
}

void TTimer::SetInterval(unsigned value)
{
    if (value == interval_)
        return;
    interval_ = value;
    Rearm();
}

void TTimer::Rearm()
{
    auto& scheduler = verity::legacy::Scheduler::Instance();
    if (timer_id_)
        scheduler.Remove(timer_id_);
    timer_id_ = 0;
    if (enabled_ && interval_ > 0)
        timer_id_ = scheduler.Add(verity::legacy::Scheduler::Kind::kWindowMessage, interval_, [this] {
            if (OnTimer)
                OnTimer(this);
        });
}

} // namespace Extctrls

// AppEvnts

namespace Appevnts {

TApplicationEvents::TApplicationEvents(Classes::TComponent* owner) : TComponent(owner)
{
    EventComponents().push_back(this);
}

TApplicationEvents::~TApplicationEvents()
{
    auto& list = EventComponents();
    list.erase(std::remove(list.begin(), list.end(), this), list.end());
}

} // namespace Appevnts
