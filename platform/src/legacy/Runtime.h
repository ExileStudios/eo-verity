// The state the stand-ins share inside the platform: the virtual display (desktop and primary surface), the
// objects behind GDI handles, and the window geometry rules. Not seen by the game units.
#pragma once

#include "HandleTable.h"

#include <verity/gfx/PixelBuffer.h>
#include <verity/host/Host.h>
#include <verity/res/PeResources.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace Scktcomp {
class TClientSocket;
}

namespace verity::legacy {

// The virtual desktop the windowed client runs on. Windows placed the 640 x 480 client area of a bsSingle window
// below its caption; the game hard-codes that the client area starts 20 pixels below BoundsRect.top
// (TMainForm::OnIdle, `window_rect.top += 20`). The virtual window frame has exactly that shape: a 20-pixel caption,
// no side or bottom frame, so a 640 x 500 window has a 640 x 480 client area and the desktop is the window
// (docs/client/ARCHITECTURE.md, "Window").
inline constexpr int kDesktopWidth = 640;
inline constexpr int kDesktopHeight = 500;
inline constexpr int kCaptionHeight = 20;
inline constexpr int kClientWidth = 640;
inline constexpr int kClientHeight = 480;

// A GDI device context: where GDI calls on this HDC draw. A surface's DC draws on the surface's pixels; a memory
// DC (CreateCompatibleDC) draws on the bitmap selected into it.
struct DeviceContext {
    std::shared_ptr<gfx::PixelBuffer> target;
    void* selected = nullptr; // the HBITMAP selected into a memory DC
};

// The open device contexts, each HDC a number naming one here (HandleTable.h): K keeps the offscreen surface's DC in
// an int (TMainForm.cpp, `int dc` filled by `OffscreenSurface->GetDC((void **)&dc)` and passed to
// `DrawGroupHealthBars(int dc)`, which sets `canvas->Handle = (void *)dc`).
void* AddDeviceContext(std::unique_ptr<DeviceContext> context);
// Frees the DC `dc` names; false when it names none.
bool RemoveDeviceContext(const void* dc);
// The DC `dc` names, or null.
DeviceContext* FindDeviceContext(const void* dc);

// A GDI bitmap (a TBitmap's DIB section): its pixels, in the format of the resource it was loaded from.
struct GdiBitmap {
    std::shared_ptr<gfx::PixelBuffer> pixels;
};

// A library opened with LoadLibraryA: an .egf's resources. Either the whole file, parsed (shared by every
// LoadLibraryA of the path, as Windows mapped a library once), or, in the browser, the path of a library whose
// bitmaps are fetched one at a time (verity/asset/Assets.h).
struct ModuleObject {
    std::shared_ptr<const res::PeResources> resources;
    std::string bitmap_library;

    // The packed DIB of bitmap `id`, as FindResource + LoadResource return it; empty when there is none. `holder`
    // keeps fetched bytes alive while the span is used.
    std::span<const std::uint8_t> FindBitmap(std::uint16_t id, std::vector<std::uint8_t>& holder) const;
};

// The open libraries. An HMODULE is a small number naming a ModuleObject here, never its address: the game keeps
// the HMODULE in an int (`(int)library`, SEMANTICS.md #21), which holds an address only on a 32-bit target and a
// number on every target. Numbers start at 1 (0 is the failed load the game tests for) and a freed number is reused,
// as Windows reused a freed module's address.
std::uintptr_t AddModule(std::unique_ptr<ModuleObject> module);
// Frees the library `handle` names; false when it names none.
bool RemoveModule(std::uintptr_t handle);
// The library `handle` names, or null.
const ModuleObject* FindModule(std::uintptr_t handle);

// What the player sees: the primary surface's pixels, and which rectangle of them is the client area.
class Display {
public:
    static Display& Instance();

    void SetPrimary(std::shared_ptr<gfx::PixelBuffer> primary, bool fullscreen);
    void ClearPrimary();
    const std::shared_ptr<gfx::PixelBuffer>& Primary() const { return primary_; }
    bool Fullscreen() const { return fullscreen_; }

    // Marks the primary as changed; the application loop presents it at its next pass.
    void Invalidate() { dirty_ = true; }
    bool TakeDirty()
    {
        const bool dirty = dirty_;
        dirty_ = false;
        return dirty;
    }

private:
    std::shared_ptr<gfx::PixelBuffer> primary_;
    bool fullscreen_ = false;
    bool dirty_ = false;
};

// The timers the original's threads and window messages ran, delivered on the main thread by the application
// loop (docs/client/ARCHITECTURE.md, "Execution model"; SEMANTICS.md #13, #14).
class Scheduler {
public:
    enum class Kind {
        // timeSetEvent(TIME_PERIODIC): owed ticks are all delivered, one per interval elapsed, up to
        // kMaxOwedTicks in one pass (a longer stall, such as a hidden browser tab, drops the rest).
        kMultimedia,
        // TTimer (WM_TIMER): at most one delivery per pass, as Windows coalesced WM_TIMER; the interval is rounded
        // up to whole clock interrupts (ClockPeriodMs) at each re-arm.
        kWindowMessage,
    };

    static constexpr int kMaxOwedTicks = 84; // 1 s of 12 ms ticks
    // The Windows XP clock interrupt period: 64 Hz by default, 1024 Hz while a process holds the 1 ms resolution
    // (timeBeginPeriod(1), which timeSetEvent takes for as long as its event exists). SEMANTICS.md #13.
    static constexpr double kSystemTickMs = 15.625;
    static constexpr double kHighResolutionTickMs = 1000.0 / 1024.0;
    static constexpr std::uint32_t kMinimumTimerMs = 10; // USER_TIMER_MINIMUM

    static Scheduler& Instance();

    unsigned Add(Kind kind, std::uint32_t interval_ms, std::function<void()> callback);
    bool Remove(unsigned id);
    // Runs every timer that is due at `now_ms`. Returns the number of callbacks run.
    int RunDue(std::uint64_t now_ms);
    // The clock interrupt period now: the 1 ms resolution while any multimedia timer exists.
    double ClockPeriodMs() const;
    // Sleep(ms): the thread wakes at the first clock interrupt at or after now + ms (a grid from time 0).
    double SleepDeadlineMs(double now_ms, std::uint32_t ms) const;
    // When the next timer falls due (now for a timer not yet armed); `none_ms` when there is no timer.
    double NextDueMs(double now_ms, double none_ms) const;
    // The same for the timers of one kind only.
    double NextDueMs(Kind kind, double now_ms, double none_ms) const;
    // Whether a timer of this kind exists.
    bool Has(Kind kind) const;
    // Ticks dropped by the catch-up bound since start (reported by diagnostics).
    std::uint64_t dropped_ticks() const { return dropped_ticks_; }
    // Callbacks run since start, and the multimedia ticks' lateness (host::TimingReport).
    std::uint64_t multimedia_ticks() const { return multimedia_ticks_; }
    std::uint64_t window_ticks() const { return window_ticks_; }
    double late_sum_ms() const { return late_sum_ms_; }
    double late_max_ms() const { return late_max_ms_; }
    // The program clock time the latest multimedia tick was due at (verity/legacy/Loop.h).
    double last_multimedia_tick_ms() const { return last_multimedia_tick_ms_; }

private:
    struct Timer {
        unsigned id;
        Kind kind;
        double requested_ms; // the interval asked for (window timers: at least kMinimumTimerMs)
        double interval_ms;  // the period it runs at (window timers: set at each arm)
        double due_ms;
        std::function<void()> callback;
    };
    std::vector<Timer> timers_;
    unsigned next_id_ = 1;
    std::uint64_t dropped_ticks_ = 0;
    std::uint64_t multimedia_ticks_ = 0;
    std::uint64_t window_ticks_ = 0;
    double late_sum_ms_ = 0;
    double late_max_ms_ = 0;
    double last_multimedia_tick_ms_ = 0;
};

// The keys down as the program sees them (DirectInput's GetDeviceState, GetAsyncKeyState). The application loop
// applies each key event in arrival order, after running the timer ticks that fell due before it arrived, so a
// tick polls the keys that were down at its own time, as the original's timer thread did (SEMANTICS.md #13).
class Keyboard {
public:
    static Keyboard& Instance();

    void Apply(const host::Event& event);
    bool Down(int scan_code) const;

private:
    host::KeyboardState keys_{};
};

// The client sockets alive now: the application loop delivers their events each pass.
std::vector<Scktcomp::TClientSocket*>& LiveSockets();

// The timer thread's random-number context: the RTL kept one seed per thread (-tWM), and the multimedia timer
// callback ran on its own thread, which started with the RTL's initial seed (SEMANTICS.md #10).
void RunOnTimerThreadSeed(const std::function<void()>& callback);

} // namespace verity::legacy
