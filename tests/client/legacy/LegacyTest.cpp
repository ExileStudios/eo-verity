// The stand-ins' original semantics (SEMANTICS.md rows 13, 19, 20, 21 and the DirectDraw rules), through the same
// headers the game units include.
#include <vcl.h>

#include <Dialogs.hpp>
#include <ExtCtrls.hpp>
#include <Forms.hpp>
#include <ScktComp.hpp>
#include <TDx_Draw_Library_Install.H>

#include "../../../platform/src/legacy/Runtime.h"
#include "../../../platform/src/legacy/TypingHold.h"

#include <verity/host/Host.h>
#include <verity/legacy/Loop.h>
#include <verity/net/Resume.h>
#include <verity/net/Transport.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

class FakeHost final : public verity::host::Host {
public:
    std::uint64_t now = 0;
    std::uint64_t NowMs() override { return now; }
    void Sleep(std::uint32_t ms) override { now += ms; }
    std::vector<verity::host::Event> pending; // handed out by the next PollEvents
    std::vector<verity::host::Event> PollEvents() override
    {
        known = later.empty() ? now : known_with_later;
        std::vector<verity::host::Event> events = std::exchange(pending, std::exchange(later, {}));
        while (!arriving.empty() && arriving.front().first <= now) {
            events.push_back(arriving.front().second);
            arriving.erase(arriving.begin());
        }
        return events;
    }
    // Input held up on its way to the page while the page runs on (a machine under load): each event is handed out by
    // the first poll at or after its arrival time, oldest first, and nothing tells the program it is late.
    std::vector<std::pair<std::uint64_t, verity::host::Event>> arriving;
    // A browser's input arrives only while the program sleeps: `later` is handed out one poll after `pending`, and
    // until then the input is known only up to `known_with_later`.
    std::vector<verity::host::Event> later;
    std::uint64_t known_with_later = 0;
    std::uint64_t known = 0;
    std::uint64_t InputKnownMs() override { return known; }
    void Present(const verity::gfx::PixelBuffer&, const verity::gfx::Rect&) override {}
    std::string ClipboardText() override { return ""; }
    void ShowMessage(const std::string&, const std::string& text) override { shown.push_back(text); }
    std::vector<std::string> shown; // every ShowMessage's text
    // AskMessage: the buttons it was given, Enter's and Esc's, and the one the player presses (-1: Enter's).
    std::vector<std::string> asked_buttons;
    int asked_default = -2;
    int asked_cancel = -2;
    int press = -1;
    int AskMessage(const std::string&, const std::string& text, const std::vector<std::string>& buttons,
                   int default_button, int cancel_button) override
    {
        shown.push_back(text);
        asked_buttons = buttons;
        asked_default = default_button;
        asked_cancel = cancel_button;
        return press < 0 ? default_button : press;
    }
};

struct HostScope {
    FakeHost host;
    HostScope() { verity::host::SetCurrent(&host); }
    ~HostScope() { verity::host::SetCurrent(nullptr); }
    HostScope(const HostScope&) = delete;
    HostScope& operator=(const HostScope&) = delete;
};

struct Surfaces {
    TDx_Draw draw;
    TDDSurfaceDesc desc;
    TDDSCaps caps;
    TDx_DrawSurface surface;

    explicit Surfaces(int width = 8, int height = 8)
    {
        draw.Create(nullptr);
        desc.Flags = DDSD_WIDTH | DDSD_HEIGHT;
        desc.SCaps = &caps;
        caps.Caps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
        desc.Width = static_cast<dword>(width);
        desc.Height = static_cast<dword>(height);
        surface.Create(&desc, &draw);
    }
};

} // namespace

TEST_CASE("BltFast draws nothing and fails with DDERR_INVALIDRECT when the source rectangle leaves the target")
{
    Surfaces target(8, 8);
    TDx_DrawSurface source;
    target.desc.Width = 4;
    target.desc.Height = 4;
    REQUIRE(source.Create(&target.desc, &target.draw));
    source.pixels().Fill(0, 0, 4, 4, 0x00FF00);
    TRect whole(0, 0, 4, 4);
    CHECK_FALSE(target.surface.BltFast(6, 6, &source, &whole, DDBLTFAST_WAIT));
    CHECK(target.surface.ErrorValue == DDERR_INVALIDRECT);
    CHECK(target.surface.pixels().Get(6, 6) == 0);
    CHECK(target.surface.BltFast(4, 4, &source, &whole, DDBLTFAST_WAIT));
    CHECK(target.surface.pixels().Get(7, 7) == 0x00FF00);
    // A negative coordinate arrives as a huge DWORD, as it did through TDx.
    CHECK_FALSE(target.surface.BltFast(static_cast<dword>(-1), 0, &source, &whole, DDBLTFAST_WAIT));
}

TEST_CASE("A source colour key is a range of raw values")
{
    Surfaces target(2, 1);
    TDx_DrawSurface source;
    target.desc.Width = 2;
    target.desc.Height = 1;
    REQUIRE(source.Create(&target.desc, &target.draw));
    source.pixels().Set(0, 0, 0x000000);
    source.pixels().Set(1, 0, 0x123456);
    TDDColorKey key;
    key.ColorSpaceLowValue = 0;
    key.ColorSpaceHighValue = 0;
    source.SetColorKey(DDCKEY_SRCBLT, &key);
    target.surface.pixels().Fill(0, 0, 2, 1, 0xFFFFFF);
    CHECK(target.surface.BltFast(0, 0, &source, nullptr, DDBLTFAST_SRCCOLORKEY));
    CHECK(target.surface.pixels().Get(0, 0) == 0xFFFFFF);
    CHECK(target.surface.pixels().Get(1, 0) == 0x123456);
}

TEST_CASE("Lock exposes the surface memory at the rectangle's corner")
{
    Surfaces target(4, 4);
    TDDSurfaceDesc locked;
    TRect area(1, 2, 3, 4);
    REQUIRE(target.surface.Lock(&area, &locked, DDLOCK_WAIT));
    auto* pixel = static_cast<std::uint32_t*>(locked.Internal_DDSURFACEDESC2_Ptr->lpSurface);
    *pixel = 0xABCDEF;
    CHECK(locked.Internal_DDSURFACEDESC2_Ptr->ddpfPixelFormat.dwRGBBitCount == 32);
    CHECK(target.surface.Unlock(&area));
    CHECK(target.surface.pixels().Get(1, 2) == 0xABCDEF);
}

TEST_CASE("SaveToFile writes a 32-bit bottom-up BMP once and leaves an existing file alone")
{
    const char* path = "./tdx-save-test.bmp";
    (std::remove)(path);
    Surfaces source(2, 2);
    source.surface.pixels().Set(0, 0, 0x112233); // top left
    source.surface.pixels().Set(1, 0, 0x445566);
    source.surface.pixels().Set(0, 1, 0x778899); // bottom left: the first pixel in the file
    source.surface.pixels().Set(1, 1, 0xAABBCC);
    REQUIRE(source.surface.SaveToFile(&source.draw, path));
    std::ifstream file(path, std::ios::binary);
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    REQUIRE(bytes.size() == 54 + 16);
    const auto at = [&bytes](std::size_t offset, int count) {
        std::uint32_t value = 0;
        for (int i = count - 1; i >= 0; --i)
            value = (value << 8) | bytes[offset + static_cast<std::size_t>(i)];
        return value;
    };
    CHECK(at(0, 2) == 0x4D42);
    CHECK(at(2, 4) == 70);
    CHECK(at(10, 4) == 54);
    CHECK(at(14, 4) == 40);
    CHECK(at(18, 4) == 2);
    CHECK(at(22, 4) == 2);
    CHECK(at(28, 2) == 32);
    CHECK(at(30, 4) == 0);
    CHECK(at(34, 4) == 16);
    CHECK(at(54, 4) == 0x778899);
    CHECK(at(58, 4) == 0xAABBCC);
    CHECK(at(62, 4) == 0x112233);
    CHECK(at(66, 4) == 0x445566);
    CHECK_FALSE(source.surface.SaveToFile(&source.draw, path));
    CHECK_FALSE(source.surface.SaveToFile(nullptr, "./tdx-save-other.bmp"));
    (std::remove)(path);
}

TEST_CASE("SetDisplayMode 640x480x16 makes surfaces RGB565")
{
    TDx_Draw draw;
    draw.Create(nullptr);
    CHECK(draw.SetDisplayMode(640, 480, 16, 0, 0));
    CHECK(draw.DisplayFormat() == verity::gfx::kFormatRgb565);
    CHECK_FALSE(draw.SetDisplayMode(800, 600, 32, 0, 0));
}

TEST_CASE("BorderIcons >> biMaximize changes only a copy (SEMANTICS.md #19)")
{
    HostScope scope;
    Forms::TForm form(nullptr);
    TBorderIcons icons;
    icons << biSystemMenu << biMinimize << biMaximize;
    form.BorderIcons = icons;
    form.BorderIcons >> biMaximize;
    CHECK(static_cast<TBorderIcons>(form.BorderIcons).Contains(biMaximize));
}

TEST_CASE("A 640 x 500 single-border window has a 640 x 480 client area below a 20-pixel caption")
{
    HostScope scope;
    Forms::TForm form(nullptr);
    form.BorderStyle = bsSingle;
    form.Height = 500;
    form.Width = 640;
    CHECK(form.ClientHeight == 480);
    CHECK(form.ClientWidth == 640);
    form.BorderStyle = bsNone; // the bounds stay; the client area takes the caption's rows
    CHECK(form.Height == 500);
    CHECK(form.ClientHeight == 500);
    form.Height = 480;
    form.BorderStyle = bsSingle;
    CHECK(form.Height == 480);
    CHECK(form.ClientHeight == 460);
}

TEST_CASE("Multimedia ticks are owed per interval; window timers fire once per pass")
{
    auto& scheduler = verity::legacy::Scheduler::Instance();
    int multimedia = 0;
    int window = 0;
    const unsigned mm = scheduler.Add(verity::legacy::Scheduler::Kind::kMultimedia, 12, [&] { ++multimedia; });
    const unsigned wm = scheduler.Add(verity::legacy::Scheduler::Kind::kWindowMessage, 12, [&] { ++window; });
    scheduler.RunDue(1000); // arms both
    scheduler.RunDue(1000 + 120);
    CHECK(multimedia == 10);
    CHECK(window == 1);
    scheduler.RunDue(1000 + 120 + 5000); // a long stall: bounded catch-up
    CHECK(multimedia == 10 + verity::legacy::Scheduler::kMaxOwedTicks);
    scheduler.Remove(mm);
    scheduler.Remove(wm);
}

TEST_CASE("Timer rates are the ones XP ran: 12 ms multimedia, TTimer(12) at 13 interrupts of 1/1024 s (#13)")
{
    using verity::legacy::Scheduler;
    auto& scheduler = Scheduler::Instance();
    int multimedia = 0;
    int window = 0;
    const unsigned wm = scheduler.Add(Scheduler::Kind::kWindowMessage, 12, [&] { ++window; });
    // Without a multimedia timer the clock runs at 64 Hz: a 12 ms TTimer fires every 15.625 ms.
    CHECK(scheduler.ClockPeriodMs() == Scheduler::kSystemTickMs);
    scheduler.RunDue(0);
    for (std::uint64_t now = 1; now <= 15625; ++now)
        scheduler.RunDue(now);
    CHECK(window == 1000);
    // timeSetEvent takes the 1 ms resolution (1024 Hz): the multimedia timer keeps exactly 12 ms on average (winmm
    // schedules each event from the previous one), the TTimer rounds 12 ms up to 13 interrupts = 12.6953125 ms.
    const unsigned mm = scheduler.Add(Scheduler::Kind::kMultimedia, 12, [&] { ++multimedia; });
    CHECK(scheduler.ClockPeriodMs() == Scheduler::kHighResolutionTickMs);
    const std::uint64_t start = 20000;
    scheduler.RunDue(start); // arms the multimedia timer; the window timer re-arms at its next firing
    window = 0;
    for (std::uint64_t now = start + 1; now <= start + 120000; ++now)
        scheduler.RunDue(now);
    CHECK(multimedia == 10000); // 120 s of 12 ms ticks: the walk and animation clock
    CHECK(window >= 9452);      // 120 s / 12.6953125 ms = 9452.3
    CHECK(window <= 9453);
    // Sleep wakes at the first interrupt at or after the requested time.
    CHECK(scheduler.SleepDeadlineMs(0.5, 1) == 2 * Scheduler::kHighResolutionTickMs);
    CHECK(scheduler.SleepDeadlineMs(0.0, 10) == 11 * Scheduler::kHighResolutionTickMs);
    CHECK(scheduler.SleepDeadlineMs(3.0, 0) == 3.0);
    scheduler.Remove(mm);
    CHECK(scheduler.SleepDeadlineMs(0.0, 1) == Scheduler::kSystemTickMs);
    scheduler.Remove(wm);
}

TEST_CASE("A tick polls the keys down at its own time, even when a slow pass delivers it late (SEMANTICS.md #13)")
{
    HostScope scope;
    auto& scheduler = verity::legacy::Scheduler::Instance();
    constexpr int kDikA = 0x1E;
    std::vector<bool> seen; // the key as each tick polled it
    Forms::TApplication application;
    const unsigned mm = scheduler.Add(verity::legacy::Scheduler::Kind::kMultimedia, 12, [&] {
        seen.push_back(verity::legacy::Keyboard::Instance().Down(kDikA));
        if (seen.size() == 40)
            application.Terminate();
    });
    scheduler.RunDue(0); // armed: ticks at 12, 24, ...
    // One slow pass: the key went down at 300 ms and up at 420 ms, and the loop next looks at 480 ms.
    verity::host::Event down;
    down.type = verity::host::EventType::kKeyDown;
    down.scan_code = kDikA;
    down.time_ms = 300;
    verity::host::Event up = down;
    up.type = verity::host::EventType::kKeyUp;
    up.time_ms = 420;
    scope.host.pending = {down, up};
    scope.host.now = 480;
    application.Run();
    scheduler.Remove(mm);
    REQUIRE(seen.size() == 40);
    for (std::size_t i = 0; i < seen.size(); ++i) {
        const int tick_ms = 12 * static_cast<int>(i + 1);
        // A tick due at the very time of an event runs before it, as an earlier message would have.
        CHECK_MESSAGE(seen[i] == (tick_ms > 300 && tick_ms <= 420), "tick at " << tick_ms << " ms");
    }
}

TEST_CASE("No tick runs past the time the input is known up to: a key-up a long pass held back still comes first")
{
    // In a browser the page hands input over only while the program sleeps. The key went down at 300 ms, just
    // before a sleep ended; a long pass followed, and the key-up of 420 ms reaches the program one poll later, at
    // 480 ms. Ticks past 300 ms wait for it, so none of them sees the key still held (it would type it again).
    HostScope scope;
    auto& scheduler = verity::legacy::Scheduler::Instance();
    constexpr int kDikA = 0x1E;
    std::vector<bool> seen;
    Forms::TApplication application;
    const unsigned mm = scheduler.Add(verity::legacy::Scheduler::Kind::kMultimedia, 12, [&] {
        seen.push_back(verity::legacy::Keyboard::Instance().Down(kDikA));
        if (seen.size() == 40)
            application.Terminate();
    });
    scheduler.RunDue(0);
    verity::host::Event down;
    down.type = verity::host::EventType::kKeyDown;
    down.scan_code = kDikA;
    down.time_ms = 300;
    verity::host::Event up = down;
    up.type = verity::host::EventType::kKeyUp;
    up.time_ms = 420;
    scope.host.pending = {down};
    scope.host.later = {up};
    scope.host.known_with_later = 300;
    scope.host.now = 480;
    application.Run();
    scheduler.Remove(mm);
    REQUIRE(seen.size() == 40);
    for (std::size_t i = 0; i < seen.size(); ++i) {
        const int tick_ms = 12 * static_cast<int>(i + 1);
        CHECK_MESSAGE(seen[i] == (tick_ms > 300 && tick_ms <= 420), "tick at " << tick_ms << " ms");
    }
}

TEST_CASE("A press that arrives after its ticks have run is still seen by one tick (no dropped letter)")
{
    // Under load the page hands a press and its release over together, both stamped before ticks that have already
    // run: the key went down at 300 ms and up at 420 ms, but the loop had run its ticks up to 600 ms before it saw
    // either. The release waits for the next tick (612 ms), which sees the key down once; on XP a 120 ms press was
    // always polled by the real-time timer thread.
    HostScope scope;
    auto& scheduler = verity::legacy::Scheduler::Instance();
    constexpr int kDikA = 0x1E;
    std::vector<bool> seen;
    Forms::TApplication application;
    const unsigned mm = scheduler.Add(verity::legacy::Scheduler::Kind::kMultimedia, 12, [&] {
        seen.push_back(verity::legacy::Keyboard::Instance().Down(kDikA));
        if (seen.size() == 60)
            application.Terminate();
    });
    scheduler.RunDue(0);
    verity::host::Event down;
    down.type = verity::host::EventType::kKeyDown;
    down.scan_code = kDikA;
    down.time_ms = 300;
    verity::host::Event up = down;
    up.type = verity::host::EventType::kKeyUp;
    up.time_ms = 420;
    scope.host.later = {down, up}; // one poll late: the first pass runs the ticks up to 600 ms
    scope.host.known_with_later = 600;
    scope.host.now = 600;
    application.Run();
    scheduler.Remove(mm);
    REQUIRE(seen.size() == 60);
    for (std::size_t i = 0; i < seen.size(); ++i) {
        const int tick_ms = 12 * static_cast<int>(i + 1);
        CHECK_MESSAGE(seen[i] == (tick_ms == 612), "tick at " << tick_ms << " ms");
    }
}

namespace {

verity::host::Event KeyEvent(verity::host::EventType type, int scan_code, std::uint64_t time_ms)
{
    verity::host::Event event;
    event.type = type;
    event.scan_code = scan_code;
    event.time_ms = time_ms;
    return event;
}

// The keys each multimedia tick polled, as a string of the letters down (Shift as '^'), for ticks from 12 ms on.
// `in_time` arrives first, with the ticks up to `now` run in time order with it; `late` arrives one poll after them,
// stamped before ticks that have already run.
std::vector<std::string> PollLateKeys(const std::vector<verity::host::Event>& late, std::uint64_t now,
                                      std::size_t ticks, const std::vector<verity::host::Event>& in_time = {})
{
    HostScope scope;
    auto& scheduler = verity::legacy::Scheduler::Instance();
    const std::vector<std::pair<int, char>> named = {{0x2A, '^'}, {0x1E, 'A'}, {0x1F, 'S'}, {0x18, 'O'}, {0x25, 'K'}};
    std::vector<std::string> polled;
    Forms::TApplication application;
    const unsigned mm = scheduler.Add(verity::legacy::Scheduler::Kind::kMultimedia, 12, [&] {
        std::string down;
        for (const auto& [scan_code, letter] : named) {
            if (verity::legacy::Keyboard::Instance().Down(scan_code))
                down += letter;
        }
        polled.push_back(down);
        if (polled.size() == ticks)
            application.Terminate();
    });
    scheduler.RunDue(0);
    scope.host.pending = in_time;
    scope.host.later = late;
    scope.host.known_with_later = now;
    scope.host.now = now;
    application.Run();
    scheduler.Remove(mm);
    for (const auto& [scan_code, letter] : named)
        verity::legacy::Keyboard::Instance().Apply(KeyEvent(verity::host::EventType::kKeyUp, scan_code, now));
    return polled;
}

} // namespace

TEST_CASE("Late key changes are each polled by a tick: a capital keeps its Shift, a doubled letter is pressed twice")
{
    using verity::host::EventType;
    // "Aa" typed at 300 to 500 ms with Shift for the first; all of it reaches the loop after its ticks up to 600 ms
    // ran.
    const std::vector<std::string> polled =
        PollLateKeys({KeyEvent(EventType::kKeyDown, 0x2A, 300), KeyEvent(EventType::kKeyDown, 0x1E, 330),
                      KeyEvent(EventType::kKeyUp, 0x1E, 400), KeyEvent(EventType::kKeyUp, 0x2A, 410),
                      KeyEvent(EventType::kKeyDown, 0x1E, 450), KeyEvent(EventType::kKeyUp, 0x1E, 500)},
                     600, 60);
    REQUIRE(polled.size() == 60);
    // The ticks after 600 ms: A with Shift (a capital), nothing (A let go: the doubled letter is a new press), A alone,
    // then nothing: in order, every state the game acts on.
    const std::vector<std::string> after(polled.begin() + 50, polled.end());
    const std::vector<std::string> expected = {"^A", "", "A", "", "", "", "", "", "", ""};
    CHECK(after == expected);
}

TEST_CASE("Late overlapping keys: each key is polled once as the only one down, as a real-time poll saw it")
{
    using verity::host::EventType;
    // Fast typing with rollover: O down, K down before O is up, O up, K up; the loop sees it all after 600 ms.
    const std::vector<std::string> polled =
        PollLateKeys({KeyEvent(EventType::kKeyDown, 0x18, 300), KeyEvent(EventType::kKeyDown, 0x25, 360),
                      KeyEvent(EventType::kKeyUp, 0x18, 390), KeyEvent(EventType::kKeyUp, 0x25, 450)},
                     600, 60);
    REQUIRE(polled.size() == 60);
    const std::vector<std::string> after(polled.begin() + 50, polled.end());
    const std::vector<std::string> expected = {"O", "K", "", "", "", "", "", "", "", ""};
    CHECK(after == expected);
}

TEST_CASE("A late release and press together: the key left down alone between them is polled")
{
    using verity::host::EventType;
    // O and K are both down in time (the ticks see them together and type nothing); then O's release and A's press
    // arrive together, late. K alone between them, 50 ms on XP, was when the original typed it.
    const std::vector<std::string> polled =
        PollLateKeys({KeyEvent(EventType::kKeyUp, 0x18, 340), KeyEvent(EventType::kKeyDown, 0x1E, 390)}, 400, 40,
                     {KeyEvent(EventType::kKeyDown, 0x18, 300), KeyEvent(EventType::kKeyDown, 0x25, 330)});
    REQUIRE(polled.size() == 40);
    CHECK(polled[32] == "OK"); // the last tick before the late input, at 396 ms
    CHECK(polled[33] == "K");
    CHECK(polled[34] == "AK");
}

namespace {

// How many multimedia ticks see `scan_code` down when a tap (down at 300 ms, up 1 ms later) reaches a loop that is
// far behind: both arrive in the first pass, with the clock at 2,000 ms and every tick from 12 ms on still owed. A
// window timer (the TTimer) runs too, and falls due between the tap and the next multimedia tick.
int TicksSeeingLateTap(int scan_code)
{
    using verity::host::EventType;
    HostScope scope;
    auto& scheduler = verity::legacy::Scheduler::Instance();
    int seen = 0;
    int ticks = 0;
    Forms::TApplication application;
    const unsigned mm = scheduler.Add(verity::legacy::Scheduler::Kind::kMultimedia, 12, [&] {
        if (verity::legacy::Keyboard::Instance().Down(scan_code))
            ++seen;
        if (++ticks == 300)
            application.Terminate();
    });
    const unsigned window = scheduler.Add(verity::legacy::Scheduler::Kind::kWindowMessage, 12, [] {});
    scheduler.RunDue(0);
    scope.host.pending = {KeyEvent(EventType::kKeyDown, scan_code, 300), KeyEvent(EventType::kKeyUp, scan_code, 301)};
    scope.host.now = 2000;
    application.Run();
    scheduler.Remove(window);
    scheduler.Remove(mm);
    return seen;
}

} // namespace

TEST_CASE("A late tap is polled by one tick, not by the ticks a loop that is behind still owes (SEMANTICS.md #13)")
{
    // The release must wait for one multimedia tick after the press (KeyPacing). The ticks the loop owes past that
    // one run after the release: run before it, they would see the key held for up to 84 ticks (1 s), and the game's
    // own repeat (40 ticks, then every 5) would type the letter again (6x login: "secret12" sent as "secret122222").
    CHECK(TicksSeeingLateTap(0x1E) == 1); // A: typed once
}

TEST_CASE("A late arrow release stops the walk on the next tick, even when the loop is behind")
{
    // The same for a walk: an arrow tapped while the loop is behind is one step's press, not a held arrow.
    CHECK(TicksSeeingLateTap(0xCD) == 1); // DIK_RIGHT
}

namespace {

verity::host::Event RepeatEvent(int scan_code, std::uint64_t time_ms)
{
    verity::host::Event event = KeyEvent(verity::host::EventType::kKeyDown, scan_code, time_ms);
    event.repeat = true;
    return event;
}

// A loop with a 12 ms multimedia timer, fed `arriving` (keys that reach the page at their arrival time), with the
// game taking typing in a text box or not. For each tick from 12 ms on: whether `scan_code` was down, and the host
// clock when the tick ran.
struct TickLog {
    std::vector<bool> down;
    std::vector<std::uint64_t> ran_at;
    int DownCount() const { return static_cast<int>(std::count(down.begin(), down.end(), true)); }
};

TickLog RunHeldKey(int scan_code, bool text_entry, std::vector<std::pair<std::uint64_t, verity::host::Event>> arriving,
                   std::size_t ticks)
{
    HostScope scope;
    auto& scheduler = verity::legacy::Scheduler::Instance();
    TickLog log;
    Forms::TApplication application;
    const unsigned mm = scheduler.Add(verity::legacy::Scheduler::Kind::kMultimedia, 12, [&] {
        log.down.push_back(verity::legacy::Keyboard::Instance().Down(scan_code));
        log.ran_at.push_back(scope.host.now);
        if (log.down.size() == ticks)
            application.Terminate();
    });
    scheduler.RunDue(0);
    verity::legacy::SetTextEntry(text_entry);
    scope.host.arriving = std::move(arriving);
    application.Run();
    verity::legacy::SetTextEntry(false);
    scheduler.Remove(mm);
    verity::legacy::Keyboard::Instance().Apply(KeyEvent(verity::host::EventType::kKeyUp, scan_code, scope.host.now));
    return log;
}

// "A" pressed at 100 ms and let go at 190 ms; the press reaches the page in time, the release only at 600 ms.
std::vector<std::pair<std::uint64_t, verity::host::Event>> LateRelease(int scan_code)
{
    using verity::host::EventType;
    return {{100, KeyEvent(EventType::kKeyDown, scan_code, 100)}, {600, KeyEvent(EventType::kKeyUp, scan_code, 190)}};
}

} // namespace

TEST_CASE("TypingHold: a held text key holds the ticks kHoldMs past its press, in text entry only")
{
    using verity::host::EventType;
    using verity::legacy::TypingHold;
    TypingHold hold;
    hold.Applied(KeyEvent(EventType::kKeyDown, 0x1E, 100)); // A
    CHECK(hold.Limit(500, 500, true) == 100 + TypingHold::kHoldMs);
    CHECK(hold.Limit(500, 500, false) == 500);
    CHECK(hold.Limit(200, 200, true) == 200); // never past what is known
    CHECK(hold.GivesUpAtMs() == 100 + TypingHold::kGiveUpMs);
    // The system's key repeat shows it still held: the ticks may run kRepeatSlackMs past the latest repeat.
    hold.Applied(RepeatEvent(0x1E, 600));
    hold.Applied(RepeatEvent(0x1E, 633));
    CHECK(hold.Limit(700, 700, true) == 633 + TypingHold::kRepeatSlackMs);
    CHECK(hold.GivesUpAtMs() == 0); // a key that repeats never gives up: its repeats or its release come
    hold.Applied(KeyEvent(EventType::kKeyUp, 0x1E, 650));
    CHECK(hold.Limit(700, 700, true) == 700);
}

TEST_CASE("TypingHold: only text keys hold; a key that never repeats gives up after kGiveUpMs")
{
    using verity::host::EventType;
    using verity::legacy::TypingHold;
    CHECK(TypingHold::IsTextKey(0x1E));       // A
    CHECK(TypingHold::IsTextKey(0x02));       // 1
    CHECK(TypingHold::IsTextKey(0x0E));       // Backspace
    CHECK(TypingHold::IsTextKey(0x39));       // Space
    CHECK(TypingHold::IsTextKey(0x35));       // /
    CHECK_FALSE(TypingHold::IsTextKey(0x2A)); // Shift
    CHECK_FALSE(TypingHold::IsTextKey(0x1C)); // Enter
    CHECK_FALSE(TypingHold::IsTextKey(0xCD)); // Right
    CHECK_FALSE(TypingHold::IsTextKey(0x3B)); // F1
    TypingHold hold;
    hold.Applied(KeyEvent(EventType::kKeyDown, 0xCD, 100));
    hold.Applied(KeyEvent(EventType::kKeyDown, 0x3B, 100));
    CHECK(hold.Limit(500, 500, true) == 500);
    hold.Applied(KeyEvent(EventType::kKeyDown, 0x1E, 100));
    CHECK(hold.Limit(1099, 1099, true) == 100 + TypingHold::kHoldMs);
    CHECK(hold.Limit(1100, 1100, true) == 1100);
}

TEST_CASE("A text key let go late, in a text box: no tick sees it held longer than kHoldMs, so it types once")
{
    // 0.0.28 types a held key again after 40 ticks (480 ms). The release reaches the page 410 ms late: before the fix
    // the ticks ran on and saw "A" held 500 ms ("Secret12" typed as "SSeccret122" under lag).
    const TickLog log = RunHeldKey(0x1E, true, LateRelease(0x1E), 100);
    REQUIRE(log.down.size() == 100);
    CHECK(log.DownCount() <= static_cast<int>(verity::legacy::TypingHold::kHoldMs / 12) + 1);
    CHECK(log.DownCount() < 40);
    // The ticks held back ran once the release arrived, each after it.
    for (std::size_t i = 0; i < log.ran_at.size(); ++i) {
        const std::uint64_t due = 12 * (i + 1);
        if (due > 100 + verity::legacy::TypingHold::kHoldMs && due < 600)
            CHECK_MESSAGE(log.ran_at[i] >= 600, "tick due at " << due << " ms ran at " << log.ran_at[i] << " ms");
    }
}

TEST_CASE("Outside a text box a held key keeps its timing: the ticks are not held back")
{
    // The same late release with no text box focused (walking, the F-keys): the ticks run on as before.
    const TickLog log = RunHeldKey(0x1E, false, LateRelease(0x1E), 100);
    REQUIRE(log.down.size() == 100);
    CHECK(log.DownCount() >= 40);
    // And an arrow in a text box is no text key: a walk is never held back.
    const TickLog arrow = RunHeldKey(0xCD, true, LateRelease(0xCD), 100);
    CHECK(arrow.DownCount() >= 40);
    for (std::size_t i = 0; i < arrow.ran_at.size(); ++i)
        CHECK(arrow.ran_at[i] <= 12 * (i + 1) + 1);
}

TEST_CASE("A text key held in a text box repeats on: the system's repeats let the ticks run")
{
    using verity::host::EventType;
    // Held from 100 to 1,000 ms, with the system's repeats from 600 ms every 33 ms, all in time.
    std::vector<std::pair<std::uint64_t, verity::host::Event>> arriving = {
        {100, KeyEvent(EventType::kKeyDown, 0x1E, 100)}};
    for (std::uint64_t at = 600; at < 1000; at += 33)
        arriving.push_back({at, RepeatEvent(0x1E, at)});
    arriving.push_back({1000, KeyEvent(EventType::kKeyUp, 0x1E, 1000)});
    const TickLog log = RunHeldKey(0x1E, true, std::move(arriving), 100);
    REQUIRE(log.down.size() == 100);
    // Every tick from 108 to 996 ms saw it held (the game's own repeat types it on), ...
    CHECK(log.DownCount() == 75);
    // ... and once the repeats came, the ticks kept up with them.
    for (std::size_t i = 0; i < log.ran_at.size(); ++i) {
        const std::uint64_t due = 12 * (i + 1);
        if (due >= 700)
            CHECK_MESSAGE(log.ran_at[i] <= due + verity::legacy::TypingHold::kRepeatSlackMs,
                          "tick due at " << due << " ms ran at " << log.ran_at[i] << " ms");
    }
}

TEST_CASE("A text key held with no system repeat holds the ticks back only until kGiveUpMs")
{
    using verity::host::EventType;
    const TickLog log = RunHeldKey(
        0x1E, true, {{100, KeyEvent(EventType::kKeyDown, 0x1E, 100)}, {1500, KeyEvent(EventType::kKeyUp, 0x1E, 1500)}},
        150);
    REQUIRE(log.down.size() == 150);
    CHECK(log.DownCount() == 117); // 108 to 1,500 ms: the hold delays the ticks, it never changes what they see
    const std::size_t at_1200 = 1200 / 12 - 1;
    CHECK(log.ran_at[at_1200] <= 1201);
}

TEST_CASE("Key changes that arrive in time keep their own times")
{
    using verity::host::EventType;
    // The same capital, delivered before its ticks: the ticks between 300 and 410 ms see exactly what was down.
    HostScope scope;
    auto& scheduler = verity::legacy::Scheduler::Instance();
    std::vector<std::string> polled;
    Forms::TApplication application;
    const unsigned mm = scheduler.Add(verity::legacy::Scheduler::Kind::kMultimedia, 12, [&] {
        const auto& keyboard = verity::legacy::Keyboard::Instance();
        polled.push_back(std::string(keyboard.Down(0x2A) ? "^" : "") + (keyboard.Down(0x1E) ? "A" : ""));
        if (polled.size() == 40)
            application.Terminate();
    });
    scheduler.RunDue(0);
    scope.host.pending = {KeyEvent(EventType::kKeyDown, 0x2A, 300), KeyEvent(EventType::kKeyDown, 0x1E, 330),
                          KeyEvent(EventType::kKeyUp, 0x1E, 400), KeyEvent(EventType::kKeyUp, 0x2A, 410)};
    scope.host.now = 480;
    application.Run();
    scheduler.Remove(mm);
    REQUIRE(polled.size() == 40);
    for (std::size_t i = 0; i < polled.size(); ++i) {
        const int tick_ms = 12 * static_cast<int>(i + 1);
        const std::string expected = tick_ms <= 300   ? ""
                                     : tick_ms <= 330 ? "^"
                                     : tick_ms <= 400 ? "^A"
                                     : tick_ms <= 410 ? "^"
                                                      : "";
        CHECK_MESSAGE(polled[i] == expected, "tick at " << tick_ms << " ms");
    }
}

namespace {
// What the mouse button hook saw; the hooks stay for the whole run, so it writes here only while a test points it at
// its own list.
std::vector<std::string>* mouse_button_log = nullptr;
} // namespace

TEST_CASE("The mouse button hook runs right after each press and release reaches the form, never for a move")
{
    HostScope scope;
    static const bool installed = [] {
        verity::legacy::AddMouseButtonHook([] {
            if (mouse_button_log)
                mouse_button_log->push_back("hook");
        });
        return true;
    }();
    (void)installed;
    std::vector<std::string> log;
    mouse_button_log = &log;
    Forms::TApplication application;
    auto* form = new Forms::TForm(nullptr);
    form->OnMouseDown = [&](System::TObject*, Controls::TMouseButton, Classes::TShiftState, int x, int y) {
        log.push_back("down " + std::to_string(x) + "," + std::to_string(y));
    };
    form->OnMouseUp = [&](System::TObject*, Controls::TMouseButton, Classes::TShiftState, int, int) {
        log.push_back("up");
        application.Terminate();
    };
    form->OnMouseMove = [&](System::TObject*, Classes::TShiftState, int, int) { log.push_back("move"); };
    application.FormLoaded(form);
    verity::host::Event move;
    move.type = verity::host::EventType::kMouseMove;
    move.x = 150;
    move.y = 81;
    move.time_ms = 10;
    verity::host::Event down = move;
    down.type = verity::host::EventType::kMouseDown;
    down.time_ms = 140;
    verity::host::Event up = down;
    up.type = verity::host::EventType::kMouseUp;
    up.time_ms = 190;
    scope.host.pending = {move, down, up};
    scope.host.now = 200;
    application.Run();
    mouse_button_log = nullptr;
    CHECK(log == std::vector<std::string>{"move", "down 150,81", "hook", "up", "hook"});
}

TEST_CASE("OnDisconnect sees the socket already inactive, so Active = false there does not disconnect again")
{
    // Client::HandleDisconnect ends with client->Active = false; in Delphi 5 TCustomSocket.Event cleared FActive
    // before calling OnDisconnect, so that line did nothing. It must not re-enter the disconnect (endless recursion).
    Scktcomp::TClientSocket socket;
    socket.Address = "127.0.0.1";
    socket.Port = 9; // nothing listens: the connection is still being made when it is closed
    int disconnects = 0;
    bool active_inside = true;
    socket.OnDisconnect = [&](System::TObject*, Scktcomp::TCustomWinSocket*) {
        ++disconnects;
        active_inside = socket.Active;
        socket.Active = false;
    };
    socket.Active = true;
    REQUIRE(socket.Active);
    socket.Active = false;
    CHECK(disconnects == 1);
    CHECK_FALSE(active_inside);
    CHECK_FALSE(socket.Active);
    socket.Active = false; // closed already: no event
    CHECK(disconnects == 1);
}

namespace {

// An open WebSocket-like connection that writes what happens to it into one log, in order.
class LoggedConnection final : public verity::net::Transport {
public:
    explicit LoggedConnection(std::shared_ptr<std::vector<std::string>> log) : log_(std::move(log)) {}
    bool Connect(const std::string&, int) override { return true; }
    void Close() override
    {
        if (connected_)
            log_->push_back("close");
        connected_ = false;
    }
    int Send(const std::string& bytes) override { return static_cast<int>(bytes.size()); }
    int SendText(const std::string& line) override
    {
        log_->push_back("text " + line);
        return static_cast<int>(line.size());
    }
    std::vector<verity::net::TransportEvent> Poll() override
    {
        std::vector<verity::net::TransportEvent> events;
        events.swap(next);
        return events;
    }
    bool Connected() const override { return connected_; }
    void Drop()
    {
        connected_ = false;
        next.push_back(verity::net::TransportEvent{verity::net::TransportEvent::Type::kClosed});
    }

    std::vector<verity::net::TransportEvent> next;

private:
    std::shared_ptr<std::vector<std::string>> log_;
    bool connected_ = true;
};

// A socket on a LoggedConnection (taken as a resumed one is, Resume.h), whose session holds a token.
struct InGameSocket {
    std::shared_ptr<std::vector<std::string>> log = std::make_shared<std::vector<std::string>>();
    LoggedConnection* connection = nullptr;
    Scktcomp::TClientSocket socket;

    InGameSocket()
    {
        auto& session = verity::net::resume::Session::Instance();
        auto owned = std::make_unique<LoggedConnection>(log);
        connection = owned.get();
        session.Offer(std::move(owned));
        socket.OnDisconnect = [this](System::TObject*, Scktcomp::TCustomWinSocket*) { log->push_back("OnDisconnect"); };
        socket.Active = true;
        session.OnServerLine("hello ext=1 compat=verity-0.0.28-r1 resume=on window=30");
        session.OnServerLine("token value=AbC_-123 window=30");
    }
    ~InGameSocket() { verity::net::resume::Session::Instance().Forget(); }
};

} // namespace

TEST_CASE("the game closing its connection sends logout before the close, and the token is forgotten")
{
    // Leaving the game for the menu (Client::Close, Active = false) and quitting (Close through TAbstractSocket in
    // 0.3.29K) both come here (PROTOCOL-EXT.md, "The token").
    for (const bool through_active : {false, true}) {
        InGameSocket game;
        if (through_active)
            game.socket.Active = false;
        else
            game.socket.Socket->Close();
        CHECK(*game.log == std::vector<std::string>{"text logout", "OnDisconnect", "close"});
        CHECK_FALSE(verity::net::resume::Session::Instance().HasToken());
    }
}

TEST_CASE("a connection the server or the network closes sends nothing and keeps the token for a resume")
{
    InGameSocket game;
    game.connection->Drop();
    game.socket.DispatchPending();
    CHECK(*game.log == std::vector<std::string>{"OnDisconnect"});
    CHECK(verity::net::resume::Session::Instance().HasToken());
    // The game's own Close after the drop (its lost-connection handling) finds the socket closed: still nothing.
    game.socket.Active = false;
    CHECK(*game.log == std::vector<std::string>{"OnDisconnect"});
    CHECK(verity::net::resume::Session::Instance().HasToken());
}

TEST_CASE("Set<> adds and removes in place and ignores elements outside its range")
{
    TFontStyles styles;
    styles << fsBold << fsUnderline;
    CHECK(styles.Contains(fsBold));
    styles >> fsBold;
    CHECK_FALSE(styles.Contains(fsBold));
    CHECK(styles.Contains(fsUnderline));
    CHECK(TFontStyles() == TFontStyles());
}

TEST_CASE("MessageDlg shows the set's buttons in the VCL's order and returns the one pressed")
{
    HostScope scope;
    FakeHost& host = scope.host;
    // 0.0.28's file-check box: OK alone, Enter's and Esc's (Delphi 5 makes OK the cancel button when there is none).
    CHECK(MessageDlg("missing", mtError, TMsgDlgButtons() << mbOK, 0) == mrOk);
    CHECK(host.asked_buttons == std::vector<std::string>{"OK"});
    CHECK(host.asked_default == 0);
    CHECK(host.asked_cancel == 0);
    CHECK(host.shown.back() == "missing");
    // 0.3.29K's: Abort and Ignore, in that order whichever way the set was built; no default (Retry) or cancel button.
    host.press = 1;
    CHECK(MessageDlg("protection", mtError, TMsgDlgButtons() << mbIgnore << mbAbort, 0) == mrIgnore);
    CHECK(host.asked_buttons == std::vector<std::string>{"Abort", "Ignore"});
    CHECK(host.asked_default == 0);
    CHECK(host.asked_cancel == -1);
    host.press = 0;
    CHECK(MessageDlg("protection", mtError, TMsgDlgButtons() << mbAbort << mbIgnore, 0) == mrAbort);
    // Every button's own result.
    const TMsgDlgBtn each[] = {mbYes, mbNo, mbOK, mbCancel, mbAbort, mbRetry, mbIgnore, mbAll, mbNoToAll, mbYesToAll};
    const int results[] = {mrYes, mrNo, mrOk, mrCancel, mrAbort, mrRetry, mrIgnore, mrAll, mrNoToAll, mrYesToAll};
    TMsgDlgButtons all;
    for (TMsgDlgBtn button : each)
        all << button;
    all << mbHelp; // not shown: no help file
    for (int i = 0; i < 10; ++i) {
        CAPTURE(i);
        host.press = i;
        CHECK(MessageDlg("all", mtConfirmation, all, 0) == results[i]);
    }
    CHECK(host.asked_buttons == std::vector<std::string>{"Yes", "No", "OK", "Cancel", "Abort", "Retry", "Ignore", "All",
                                                         "No to All", "Yes to All"});
    CHECK(host.asked_default == 2); // OK
    CHECK(host.asked_cancel == 3);  // Cancel
    // Yes and No: Yes is Enter's, No Esc's.
    host.press = -1;
    CHECK(MessageDlg("sure?", mtConfirmation, TMsgDlgButtons() << mbYes << mbNo, 0) == mrYes);
    CHECK(host.asked_cancel == 1);
    // Retry and Cancel: shown Cancel first (the VCL's order); Retry is Enter's, Cancel Esc's.
    CHECK(MessageDlg("again?", mtWarning, TMsgDlgButtons() << mbRetry << mbCancel, 0) == mrRetry);
    CHECK(host.asked_buttons == std::vector<std::string>{"Cancel", "Retry"});
    CHECK(host.asked_default == 1);
    CHECK(host.asked_cancel == 0);
    // A host answer out of range (none pressed) is Enter's button.
    host.press = 7;
    CHECK(MessageDlg("sure?", mtConfirmation, TMsgDlgButtons() << mbYes << mbNo, 0) == mrYes);
}

TEST_CASE("MessageDlg on a host that cannot ask: the text is shown and the default button answers")
{
    // The base Host's AskMessage, as the native client has it: no box, the default button's result.
    class SilentHost final : public verity::host::Host {
    public:
        std::uint64_t NowMs() override { return 0; }
        void Sleep(std::uint32_t) override {}
        std::vector<verity::host::Event> PollEvents() override { return {}; }
        void Present(const verity::gfx::PixelBuffer&, const verity::gfx::Rect&) override {}
        std::string ClipboardText() override { return ""; }
        void ShowMessage(const std::string&, const std::string& text) override { shown.push_back(text); }
        std::vector<std::string> shown;
    } host;
    verity::host::SetCurrent(&host);
    CHECK(MessageDlg("missing", mtError, TMsgDlgButtons() << mbOK, 0) == mrOk);
    CHECK(MessageDlg("protection", mtError, TMsgDlgButtons() << mbAbort << mbIgnore, 0) == mrAbort);
    CHECK(MessageDlg("sure?", mtConfirmation, TMsgDlgButtons() << mbNo << mbYes, 0) == mrYes);
    CHECK(MessageDlg("nothing", mtInformation, TMsgDlgButtons(), 0) == mrCancel);
    CHECK(host.shown == std::vector<std::string>{"missing", "protection", "sure?", "nothing"});
    verity::host::SetCurrent(nullptr);
}
