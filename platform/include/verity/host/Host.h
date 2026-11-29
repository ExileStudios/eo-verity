// The services the stand-ins run on: time, sleeping, the picture the player sees, and the player's input. One
// implementation drives SDL3 (the browser canvas, or SDL's offscreen driver natively); tests use a scripted one.
#pragma once

#include <verity/gfx/Blit.h>
#include <verity/gfx/PixelBuffer.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace verity::host {

enum class EventType {
    kKeyDown,     // virtual_key, scan_code, shift
    kKeyUp,       // virtual_key, scan_code, shift
    kMouseDown,   // button, x, y, shift
    kMouseUp,     // button, x, y, shift
    kMouseMove,   // x, y, shift
    kMouseWheel,  // wheel (+1 up, -1 down), x, y, shift
    kFocusGained, // the page or window became active
    kFocusLost,
    kMinimized,
    kRestored,
    kCloseRequested,
    kPaste, // text: the clipboard text a paste delivered
};

// Shift-state bits, the order of the VCL's TShiftState.
inline constexpr unsigned kShiftShift = 1U << 0;
inline constexpr unsigned kShiftAlt = 1U << 1;
inline constexpr unsigned kShiftCtrl = 1U << 2;
inline constexpr unsigned kShiftLeft = 1U << 3;
inline constexpr unsigned kShiftRight = 1U << 4;
inline constexpr unsigned kShiftMiddle = 1U << 5;

struct Event {
    EventType type = EventType::kMouseMove;
    int virtual_key = 0; // Windows VK_ code (0: none)
    int scan_code = 0;   // DirectInput DIK_ code (0: none)
    int button = 0;      // 0 left, 1 right, 2 middle (TMouseButton)
    int x = 0;           // client-area coordinates
    int y = 0;
    int wheel = 0;
    unsigned shift = 0;
    std::string text;
    std::uint64_t time_ms = 0; // when the input arrived, on NowMs's clock
    bool repeat = false;       // kKeyDown: the system's own key repeat for a key held down (no change of state)
};

// The application loop's pace, for measurement (tests/e2e/lib/profile.mjs, VERITY_TIMING natively): totals since
// start. A tick's lateness is how long after its due time it ran.
struct TimingReport {
    std::uint64_t passes = 0;           // application loop passes
    std::uint64_t multimedia_ticks = 0; // timeSetEvent callbacks run
    std::uint64_t window_ticks = 0;     // TTimer firings
    double late_sum_ms = 0;             // the multimedia ticks' lateness, summed
    double late_max_ms = 0;             // and the largest
};

// DirectInput scan codes (DIK_*) and whether each is down.
using KeyboardState = std::array<bool, 256>;

class Host {
public:
    virtual ~Host() = default;

    // Milliseconds from a monotonic clock.
    virtual std::uint64_t NowMs() = 0;
    // Gives the processor away for `ms` milliseconds; on the web the page's event loop runs meanwhile (JSPI).
    virtual void Sleep(std::uint32_t ms) = 0;
    // The application loop's wait for a message (VCL's WaitMessage): up to `ms`, ended as soon as input or a socket
    // message arrives where the host can tell (WakesForMessages); elsewhere a plain Sleep.
    virtual void WaitForMessage(std::uint32_t ms) { Sleep(ms); }
    // True when WaitForMessage ends for input and socket messages: the application loop may then wait until its next
    // timer is due instead of polling.
    virtual bool WakesForMessages() const { return false; }
    // Sleep(ms), then up to `idle_ms` more, ended by input or a socket message (where WakesForMessages): the program's
    // own short sleeps between frames, when nothing can change before its next timer is due.
    virtual void SleepThenIdle(std::uint32_t ms, std::uint32_t) { Sleep(ms); }
    // Collects the input that arrived since the last call, oldest first. The keys the program sees as down change
    // as the application loop delivers these events (legacy::Keyboard), not as they arrive here.
    virtual std::vector<Event> PollEvents() = 0;
    // The time up to which the last PollEvents is known to hold all input: whatever happened before it has been
    // handed out. Natively that is the poll itself. On the web, input reaches the program only while it sleeps, so it
    // is when the last sleep ended; a key released during a long pass after that arrives with the next poll.
    virtual std::uint64_t InputKnownMs() { return NowMs(); }
    // Shows `area` of `frame` (the client area of the window, or the whole full-screen display).
    virtual void Present(const gfx::PixelBuffer& frame, const gfx::Rect& area) = 0;
    // The loop's pace after each Present (measurement only; ignored unless the host reports it).
    virtual void ReportTiming(const TimingReport&) {}
    // The text a paste gave the page (Ctrl+V), empty when none.
    virtual std::string ClipboardText() = 0;
    // A modal message box: shows `text` and waits for the player's OK.
    virtual void ShowMessage(const std::string& title, const std::string& text) = 0;
    // A modal message box with these buttons (their captions, left to right): waits for one and returns its index.
    // Enter presses `default_button`, Esc `cancel_button` (-1: Esc does nothing). A host that cannot ask (natively:
    // no box is ever shown) shows the text as ShowMessage does and answers `default_button`.
    virtual int AskMessage(const std::string& title, const std::string& text, const std::vector<std::string>& buttons,
                           int default_button, int cancel_button)
    {
        (void)buttons;
        (void)cancel_button;
        ShowMessage(title, text);
        return default_button;
    }
};

// The host the stand-ins use; set once at start-up (Entry.cpp) or by a test.
Host& Current();
void SetCurrent(Host* host);

} // namespace verity::host
