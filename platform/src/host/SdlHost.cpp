// The SDL3 host: one 640 x 480 window (the browser canvas, or SDL's offscreen driver natively), its input, the
// audio device fed by the software mixer, and the clock.
#include "SdlHost.h"

#include "KeyMap.h"

#include <verity/audio/Mixer.h>
#include <verity/gfx/Convert.h>

#include <SDL3/SDL.h>

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace verity::host {

namespace {

constexpr int kWindowWidth = 640;
constexpr int kWindowHeight = 480;
constexpr int kAudioChunkFrames = 1024;

unsigned ShiftFromModifiers(SDL_Keymod modifiers, SDL_MouseButtonFlags buttons)
{
    unsigned shift = 0;
    if (modifiers & SDL_KMOD_SHIFT)
        shift |= kShiftShift;
    if (modifiers & SDL_KMOD_ALT)
        shift |= kShiftAlt;
    if (modifiers & SDL_KMOD_CTRL)
        shift |= kShiftCtrl;
    if (buttons & SDL_BUTTON_LMASK)
        shift |= kShiftLeft;
    if (buttons & SDL_BUTTON_RMASK)
        shift |= kShiftRight;
    if (buttons & SDL_BUTTON_MMASK)
        shift |= kShiftMiddle;
    return shift;
}

#if !defined(__EMSCRIPTEN__)
// Windows-1252 text (the game's) as UTF-8 (SDL's): 0x80-0x9F through the code page's table, the rest as Latin-1; the
// five bytes the code page leaves undefined as U+FFFD.
std::string Utf8FromWindows1252(const std::string& text)
{
    static constexpr std::array<std::uint16_t, 32> kHigh = {
        0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
        0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD, 0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
        0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178};
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        const std::uint32_t code = byte >= 0x80 && byte < 0xA0 ? kHigh[byte - 0x80] : byte;
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }
    return out;
}

// A message box over the window, its buttons as given, `default_button` on Enter and `cancel_button` on Escape;
// returns the button pressed (the cancel button when the box could not be shown or was closed).
int ShowBox(SDL_Window* window, const std::string& title, const std::string& text,
            const std::vector<std::string>& buttons, int default_button, int cancel_button)
{
    const std::string title_utf8 = Utf8FromWindows1252(title);
    const std::string text_utf8 = Utf8FromWindows1252(text);
    std::vector<std::string> captions;
    captions.reserve(buttons.size());
    for (const std::string& caption : buttons)
        captions.push_back(Utf8FromWindows1252(caption));
    std::vector<SDL_MessageBoxButtonData> data(buttons.size());
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        const int id = static_cast<int>(i);
        data[i].buttonID = id;
        data[i].text = captions[i].c_str();
        data[i].flags = (id == default_button ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0U) |
                        (id == cancel_button ? SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT : 0U);
    }
    SDL_MessageBoxData box{};
    box.flags = SDL_MESSAGEBOX_INFORMATION;
    box.window = window;
    box.title = title_utf8.c_str();
    box.message = text_utf8.c_str();
    box.numbuttons = static_cast<int>(data.size());
    box.buttons = data.data();
    int pressed = -1;
    if (SDL_ShowMessageBox(&box, &pressed) && pressed >= 0)
        return pressed;
    return cancel_button;
}
#endif

int ButtonIndex(Uint8 sdl_button)
{
    switch (sdl_button) {
    case SDL_BUTTON_RIGHT:
        return 1;
    case SDL_BUTTON_MIDDLE:
        return 2;
    default:
        return 0;
    }
}

void SDLCALL FeedAudio(void*, SDL_AudioStream* stream, int additional_amount, int)
{
    // Called on one thread only (SDL's audio thread natively, the page's audio callback on the web): one buffer,
    // reused, so the callback allocates nothing.
    static std::vector<std::int16_t> samples;
    while (additional_amount > 0) {
        const int frames =
            std::min(kAudioChunkFrames, additional_amount / (2 * static_cast<int>(sizeof(std::int16_t))));
        if (frames <= 0)
            break;
        samples.assign(static_cast<std::size_t>(frames) * 2, 0);
        audio::Mixer::Instance().Render(samples);
        const int bytes = frames * 2 * static_cast<int>(sizeof(std::int16_t));
        SDL_PutAudioStreamData(stream, samples.data(), bytes);
        additional_amount -= bytes;
    }
}

#if defined(__EMSCRIPTEN__)
// The page's key events reach SDL only when the program yields (once per loop pass), and SDL stamps each one then,
// so a slow pass would make a quick tap look simultaneous with its release, or a short hold look long. DirectInput
// saw the key change when it happened: the time a key event carries here is the browser's own (event.timeStamp,
// taken when the input arrived), which a capture listener records just before SDL's handler for the same event runs.
// The bodies are JavaScript, which clang-format would mangle.
// clang-format off
EM_JS(void, InstallKeyTimeRecorder, (), {
    Module.verityKeyEvent = null;
    for (const type of ['keydown', 'keyup'])
        window.addEventListener(type, (e) => { Module.verityKeyEvent = { down: type === 'keydown', stamp: e.timeStamp }; },
                                true);
});

// Milliseconds since the recorded browser event of that direction arrived, consuming it; -1 when there is none.
EM_JS(double, TakeKeyEventAge, (int down), {
    const recorded = Module.verityKeyEvent;
    if (!recorded || recorded.down !== !!down)
        return -1;
    Module.verityKeyEvent = null;
    return Math.max(0, performance.now() - recorded.stamp);
});

// The pointer events the game received, in window (game) pixels, for the page's tests: the scale modes and the touch
// layer must land every event on the game pixel under it. The last 64 only; test builds only (VERITY_TEST_HOOKS).
#if defined(VERITY_TEST_HOOKS)
EM_JS(void, RecordPointer, (int type, int x, int y, int button), {
    const log = Module.verityPointerLog || (Module.verityPointerLog = []);
    log.push([type, x, y, button]);
    if (log.length > 64)
        log.shift();
});

// The loop's pace for the page's tests (tests/e2e/lib/profile.mjs): Module.verityTiming, totals since start.
EM_JS(void, ShowTiming, (double passes, double ticks, double window_ticks, double presents, double late_sum_ms,
                         double late_max_ms), {
    const timing = Module.verityTiming || (Module.verityTiming = {});
    timing.passes = passes;
    timing.ticks = ticks;
    timing.windowTicks = window_ticks;
    timing.presents = presents;
    timing.lateSumMs = late_sum_ms;
    timing.lateMaxMs = late_max_ms;
    timing.at = performance.now();
});
#endif

// The frame for the page (client/web/verity-present.js): where its RGBA bytes are, and a serial that changes with each
// Present. The page uploads the latest frame once per animation frame (one putImageData or one texture upload), in
// step with the display, and never copies it before then. verityFrameBytes reads the bytes in place (HEAPU8 is the
// current view of the memory, also after it grows). convert_ms: what this Present took (the cost breakdown).
// changed: how many Presents so far showed a picture different from the one before (the corner's frame counter: the
// game presents on every idle pass, once per display refresh, but its picture changes only when something moved).
EM_JS(void, ShowFrame, (const std::uint8_t* rgba, int width, int height, double convert_ms, double changed), {
    if (!Module.verityFrame) {
        Module.verityFrame = { serial: 0 };
        Module.verityFrameBytes = (start, length) => HEAPU8.subarray(start, start + length);
    }
    const frame = Module.verityFrame;
    frame.pointer = rgba;
    frame.width = width;
    frame.height = height;
    frame.convertMs = convert_ms;
    frame.changed = changed;
    frame.serial += 1;
});

// A wait (Host::Sleep, Host::WaitForMessage): `ms`, then, while the frame presented last is not on the screen yet,
// on until the page's next animation frame has put it there (at most kFrameWaitMs more: a hidden page has none).
// The original drew a frame on every idle pass, a few hundred a second; a browser shows one per display refresh, and
// the frames drawn between two refreshes are never seen. Waiting for the refresh draws one frame per refresh, and
// the timer ticks that fell due meanwhile run first, all of them (Scheduler::RunDue), so the game runs at the same
// speed. When the frame is on screen already, the wait goes on `idle_ms` more (Host::SleepThenIdle: until the next
// timer is due). Input or a WebSocket message ends the wait early: from the start when `for_message` (the
// application loop's wait for a message), otherwise only in the part past `ms` (a Sleep lasts at least what was asked).
// The page's listeners call Module.verityWake (InstallWakeListeners); the wake after an animation frame is posted, so
// the display paints before the program runs again. Each wait notes when it began (Module.verityLoopWaitAt): a pass
// of the application loop runs from one wait to the next (the asset store's time for a pass, the stall recorder;
// verity-loader.js).
EM_ASYNC_JS(void, WaitForWake, (double ms, int for_message, double idle_ms), {
    const kFrameWaitMs = 50;
    Module.verityLoopWaitAt = performance.now();
    await new Promise((resolve) => {
        let timer = 0;
        let refresh = 0;
        const wake = () => {
            clearTimeout(timer);
            if (refresh)
                cancelAnimationFrame(refresh);
            Module.verityWake = null;
            resolve();
        };
        const untilShown = () => {
            const frame = Module.verityFrame;
            if (!Module.verityPresenting || !frame || frame.serial === Module.verityShownSerial) {
                if (idle_ms > 0) {
                    Module.verityWake = wake;
                    timer = setTimeout(wake, idle_ms);
                } else {
                    wake();
                }
                return;
            }
            Module.verityWake = wake;
            refresh = requestAnimationFrame(() => {
                refresh = 0;
                Module.verityWakeSoon();
            });
            timer = setTimeout(wake, kFrameWaitMs);
        };
        if (for_message)
            Module.verityWake = wake;
        timer = setTimeout(untilShown, ms);
    });
});

// One more turn of the page's event loop: the timers already due run first (setTimeout keeps their order), and with
// them the input they deliver. Input or a WebSocket message ends it too (Module.verityWake), and a hidden page takes
// none: there the browser runs a page's timers at most once a second, and after five minutes hidden once a minute
// (Chrome's intensive wake-up throttling), and every wait of a hidden page ends late, by its timer. A turn only that
// timer could end held the messages the page received meanwhile away from the game for up to a minute at a time: the
// keep-alive went unanswered and the server closed the session, and the page shown again took the backlog all at once
// (the author on eshost, Dec 8 2026: everything around him stopped, then caught up).
EM_ASYNC_JS(void, YieldToPage, (), {
    if (typeof document !== "undefined" && document.hidden)
        return;
    await new Promise((resolve) => {
        let timer = 0;
        const wake = () => {
            clearTimeout(timer);
            if (Module.verityWake === wake)
                Module.verityWake = null;
            resolve();
        };
        wake.verityYield = true; // not a wait for a message (tests/e2e/lib/freeze.mjs)
        Module.verityWake = wake;
        timer = setTimeout(wake, 0);
    });
});

// Input wakes the loop after the browser has handed the event to SDL (a message posted from the listener runs as
// its own task, after every listener of the event).
EM_JS(void, InstallWakeListeners, (), {
    const channel = new MessageChannel();
    channel.port1.onmessage = () => { if (Module.verityWake) Module.verityWake(); };
    const post = () => channel.port2.postMessage(0);
    for (const type of ['keydown', 'keyup', 'pointerdown', 'pointerup', 'pointermove', 'mousedown', 'mouseup',
                        'mousemove', 'wheel', 'touchstart', 'touchmove', 'touchend', 'focus', 'blur'])
        window.addEventListener(type, post, { capture: true, passive: true });
    Module.verityWakeSoon = post;
});

// The clipboard text the page read for the Ctrl+V it is passing on (verity-loader.js, bridgePaste): SDL's web port
// has no clipboard of its own. The caller frees it.
EM_JS(char*, PageClipboardText, (), {
    const text = Module.verityClipboardText ? Module.verityClipboardText() : "";
    return stringToNewUTF8(text);
});

// A message box with the program's own buttons (Host::AskMessage, the VCL's MessageDlg): the program waits in it, as
// it did in the modal dialog, and gets the index of the button pressed. Enter presses the default button, Esc the
// cancel one when the box has one. `buttons` is the captions, one a line.
EM_ASYNC_JS(int, PageAskMessage, (const char* title, const char* text, const char* buttons, int default_button,
                                  int cancel_button), {
    const captions = UTF8ToString(buttons).split("\n");
    console.log("[message] " + UTF8ToString(title) + ": " + UTF8ToString(text).split("\n").join(" ") + " [" +
                captions.join("|") + "]");
    return await new Promise((resolve) => {
        const dialog = document.createElement("dialog");
        dialog.className = "verity-message";
        dialog.style.cssText = "font: 13px sans-serif; color: #000; background: #ece9d8; border: 1px solid #555;" +
                               "padding: 12px 16px; max-width: min(480px, calc(100vw - 32px));";
        const heading = document.createElement("div");
        heading.textContent = UTF8ToString(title);
        heading.style.cssText = "font-weight: bold; margin-bottom: 8px;";
        const body = document.createElement("div");
        body.textContent = UTF8ToString(text);
        body.style.cssText = "white-space: pre-wrap; margin-bottom: 12px;";
        const row = document.createElement("div");
        row.style.cssText = "display: flex; gap: 8px; justify-content: center; flex-wrap: wrap;";
        let answered = false;
        const answer = (index) => {
            answered = true;
            dialog.close();
            dialog.remove();
            resolve(index);
        };
        captions.forEach((caption, index) => {
            const button = document.createElement("button");
            button.type = "button";
            button.textContent = caption;
            button.dataset.index = String(index);
            button.style.cssText = "min-width: 75px; padding: 4px 8px;";
            button.addEventListener("click", () => answer(index));
            if (index === default_button)
                button.autofocus = true;
            row.appendChild(button);
        });
        dialog.addEventListener("cancel", (event) => {
            event.preventDefault();
            if (cancel_button >= 0)
                answer(cancel_button);
        });
        // A browser may close a modal dialog itself (a second Esc): it is Esc's button, or the box shows again.
        dialog.addEventListener("close", () => {
            if (answered)
                return;
            if (cancel_button >= 0)
                answer(cancel_button);
            else
                dialog.showModal();
        });
        dialog.append(heading, body, row);
        document.body.appendChild(dialog);
        dialog.showModal();
    });
});
// clang-format on

bool SDLCALL StampKeyEvents(void*, SDL_Event* event)
{
    if (event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP) {
        const double age_ms = TakeKeyEventAge(event->type == SDL_EVENT_KEY_DOWN ? 1 : 0);
        constexpr double kMaxAgeMs = 10'000;
        const Uint64 now = SDL_GetTicksNS();
        if (age_ms >= 0 && age_ms < kMaxAgeMs) {
            const auto age_ns = static_cast<Uint64>(age_ms * static_cast<double>(SDL_NS_PER_MS));
            event->key.timestamp = age_ns < now ? now - age_ns : 0;
        }
    }
    return true;
}
#endif

} // namespace

SdlHost::SdlHost(const Options& options) : options_(options)
{
#if !defined(__EMSCRIPTEN__) && !defined(VERITY_DESKTOP_CLIENT)
    // Natively the window is never shown: SDL's offscreen driver (or dummy) only. The desktop client opens the
    // player's own window and sound device instead (CreateDesktopWindow).
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, options.native_video_driver.c_str());
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
#endif
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        error_ = SDL_GetError();
        return;
    }
#if defined(__EMSCRIPTEN__)
    // Before the window: SDL's key listeners, added with it, must run after the recorder.
    InstallKeyTimeRecorder();
    InstallWakeListeners();
    SDL_SetEventFilter(StampKeyEvents, nullptr);
#endif
#if defined(VERITY_DESKTOP_CLIENT)
    CreateDesktopWindow();
#else
    window_ = SDL_CreateWindow("Endless Online", kWindowWidth, kWindowHeight, 0);
#endif
    if (!window_) {
        error_ = SDL_GetError();
        return;
    }
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        const SDL_AudioSpec spec{SDL_AUDIO_S16, audio::Mixer::kOutputChannels, audio::Mixer::kOutputRate};
        audio_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, FeedAudio, nullptr);
        if (audio_)
            SDL_ResumeAudioStreamDevice(audio_);
    }
    start_ns_ = SDL_GetTicksNS();
    ok_ = true;
}

void SdlHost::ReportTiming(const TimingReport& report)
{
    timing_ = report;
#if defined(__EMSCRIPTEN__) && defined(VERITY_TEST_HOOKS)
    ShowTiming(static_cast<double>(report.passes), static_cast<double>(report.multimedia_ticks),
               static_cast<double>(report.window_ticks), static_cast<double>(frames_presented_), report.late_sum_ms,
               report.late_max_ms);
#endif
}

SdlHost::~SdlHost()
{
    // VERITY_TIMING=1: the loop's pace over the whole run, for comparing with the web build
    // (tests/e2e/lib/profile.mjs).
    const char* timing = SDL_getenv("VERITY_TIMING");
    if (timing && *timing == '1') {
        const double seconds = static_cast<double>(NowMs()) / 1000.0;
        const double ticks = static_cast<double>(timing_.multimedia_ticks);
        std::fprintf(stderr,
                     "verity: timing %.1f s: %.2f passes/s, %.2f ticks/s, %.2f window ticks/s, %.2f frames/s, "
                     "tick lateness mean %.2f ms max %.2f ms\n",
                     seconds, static_cast<double>(timing_.passes) / seconds, ticks / seconds,
                     static_cast<double>(timing_.window_ticks) / seconds,
                     static_cast<double>(frames_presented_) / seconds, ticks > 0 ? timing_.late_sum_ms / ticks : 0.0,
                     timing_.late_max_ms);
    }
    if (!options_.screenshot_path.empty() && last_frame_)
        SaveFrame(options_.screenshot_path);
    if (audio_)
        SDL_DestroyAudioStream(audio_);
#if !defined(__EMSCRIPTEN__)
    if (texture_)
        SDL_DestroyTexture(texture_);
    if (renderer_)
        SDL_DestroyRenderer(renderer_);
#endif
    if (window_)
        SDL_DestroyWindow(window_);
    SDL_Quit();
}

#if defined(VERITY_DESKTOP_CLIENT)
std::string SdlHost::DefaultDataFolder(const std::string& program)
{
    const char* base = SDL_GetBasePath(); // ends with the separator; owned by SDL
    const std::string name = std::filesystem::path(program).filename().string();
    const bool k = name.find("0.3.29k") != std::string::npos;
    return std::string(base ? base : "") + (k ? "data-0.3.29k" : "data-0.0.28");
}

void SdlHost::ShowStartupError(const std::string& title, const std::string& text)
{
    const char* driver = SDL_getenv("SDL_VIDEODRIVER");
    const std::string video = driver ? driver : "";
    if (video == "offscreen" || video == "dummy")
        return;
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), text.c_str(), nullptr);
}

// The desktop client's window: the 640 x 480 picture at the largest whole-number scale that fits the display (the
// original's pixels, each shown as a square of screen pixels, nothing blurred), resizable, letterboxed at whole
// numbers. The game sees 640 x 480 whatever the window's size (input is mapped back, PollEvents).
void SdlHost::CreateDesktopWindow()
{
    int scale = 1;
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable)) {
        constexpr int kMargin = 64; // the window's frame and caption
        while (kWindowWidth * (scale + 1) <= usable.w - kMargin && kWindowHeight * (scale + 1) <= usable.h - kMargin)
            ++scale;
    }
#if defined(__APPLE__)
    // macOS sizes a window in points, and a Retina display has two pixels to a point. Without a back buffer of the
    // display's own pixels macOS would stretch the point-sized picture with a smoothing filter; with it the integer
    // scale below counts in pixels, so each game pixel stays a square of the display's pixels (pointer events are
    // mapped back through the renderer, which knows the density: PollEvents).
    constexpr SDL_WindowFlags kWindowFlags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#else
    constexpr SDL_WindowFlags kWindowFlags = SDL_WINDOW_RESIZABLE;
#endif
    window_ = SDL_CreateWindow("Endless Online", kWindowWidth * scale, kWindowHeight * scale, kWindowFlags);
    if (!window_)
        return;
    SDL_SetWindowMinimumSize(window_, kWindowWidth, kWindowHeight);
    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (renderer_) {
        texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, kWindowWidth,
                                     kWindowHeight);
        if (texture_) {
            SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_NEAREST);
            SDL_SetRenderLogicalPresentation(renderer_, kWindowWidth, kWindowHeight,
                                             SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
        } else {
            SDL_DestroyRenderer(renderer_);
            renderer_ = nullptr;
        }
    }
    // Boxes need someone to answer them: never under SDL's offscreen or dummy drivers (an unattended run).
    const char* driver = SDL_GetCurrentVideoDriver();
    const std::string video = driver ? driver : "";
    shows_boxes_ = video != "offscreen" && video != "dummy";
}
#endif

std::uint64_t SdlHost::NowMs()
{
    return (SDL_GetTicksNS() - start_ns_) / SDL_NS_PER_MS;
}

void SdlHost::Sleep(std::uint32_t ms)
{
#if defined(__EMSCRIPTEN__)
    // JSPI suspends the wasm stack and returns to the browser's event loop for the duration (WaitForWake).
    Wait(static_cast<double>(ms), 0, 0);
#else
    SDL_Delay(ms);
#endif
}

#if defined(__EMSCRIPTEN__)
void SdlHost::SleepThenIdle(std::uint32_t ms, std::uint32_t idle_ms)
{
    Wait(static_cast<double>(ms), 0, static_cast<double>(idle_ms));
}
#endif

#if defined(__EMSCRIPTEN__)
void SdlHost::WaitForMessage(std::uint32_t ms)
{
    Wait(static_cast<double>(ms), 1, 0);
}

// The input the page hands to SDL while the program waits is complete up to the moment the wait ends, provided the
// page's thread ran throughout. When it did not (the browser got no CPU for a while: another program's load, a
// throttled tab), the wait ends late, and the input that arrived meanwhile may still be on its way to the page: the
// timer that ends the wait can run first. Then the input is only known complete up to when the wait should have
// ended; the ticks after that run on the next pass, after one more turn of the browser's event loop has delivered
// what was pending (each key event carries its own time, StampKeyEvents). Without this, the ticks of the stall all
// ran with a key still down whose release had already happened, and the game's key repeat typed it again and again.
// A wait that ended late at all gives the page one more turn first (YieldToPage): what was due before the wait's end
// (a script's key timers, say) reaches the program in this poll, not the next.
void SdlHost::Wait(double ms, int for_message, double idle_ms)
{
    constexpr double kFrameWaitMs = 50; // WaitForWake's longest wait for an animation frame
    constexpr double kStallMs = 100;    // later than this past the longest wait: the thread was starved
    const std::uint64_t started = NowMs();
    WaitForWake(ms, for_message, idle_ms);
    const std::uint64_t now = NowMs();
    const auto longest = static_cast<std::uint64_t>(std::ceil(ms + std::max(kFrameWaitMs, idle_ms)));
    if (now - started > longest)
        YieldToPage();
    awake_ms_ = static_cast<double>(now - started) > static_cast<double>(longest) + kStallMs ? started + longest : now;
}
#endif

std::vector<Event> SdlHost::PollEvents()
{
    std::vector<Event> events;
#if defined(__EMSCRIPTEN__)
    // The page hands its input to SDL's queue while the program sleeps, so the queue is complete up to the time
    // the last sleep ended, not up to now.
    input_known_ms_ = awake_ms_;
#else
    // SDL_PollEvent reads the system's queue as it stands now.
    input_known_ms_ = NowMs();
#endif
    SDL_Event sdl;
    while (SDL_PollEvent(&sdl)) {
#if !defined(__EMSCRIPTEN__)
        // The desktop client's window shows the picture scaled: its pointer events in game pixels, as the original's
        // client area had them, and a move outside the picture (the letterbox) is not the game's.
        if (renderer_) {
            SDL_ConvertEventToRenderCoordinates(renderer_, &sdl);
            if (sdl.type == SDL_EVENT_MOUSE_MOTION &&
                (sdl.motion.x < 0 || sdl.motion.y < 0 || sdl.motion.x >= kWindowWidth || sdl.motion.y >= kWindowHeight))
                continue;
            if (sdl.type == SDL_EVENT_MOUSE_BUTTON_DOWN || sdl.type == SDL_EVENT_MOUSE_BUTTON_UP) {
                sdl.button.x = std::clamp(sdl.button.x, 0.0F, static_cast<float>(kWindowWidth - 1));
                sdl.button.y = std::clamp(sdl.button.y, 0.0F, static_cast<float>(kWindowHeight - 1));
            }
        }
#endif
        Event event;
        event.time_ms = sdl.common.timestamp > start_ns_ ? (sdl.common.timestamp - start_ns_) / SDL_NS_PER_MS : 0;
        const SDL_MouseButtonFlags buttons = SDL_GetMouseState(nullptr, nullptr);
        switch (sdl.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            event.type = sdl.type == SDL_EVENT_KEY_DOWN ? EventType::kKeyDown : EventType::kKeyUp;
            event.virtual_key = VirtualKeyFromScancode(sdl.key.scancode);
            event.scan_code = DikFromScancode(sdl.key.scancode);
            event.shift = ShiftFromModifiers(sdl.key.mod, buttons);
            event.repeat = sdl.key.repeat;
            if (event.virtual_key || event.scan_code)
                events.push_back(event);
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            event.type = sdl.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? EventType::kMouseDown : EventType::kMouseUp;
            event.button = ButtonIndex(sdl.button.button);
            event.x = static_cast<int>(sdl.button.x);
            event.y = static_cast<int>(sdl.button.y);
            event.shift = ShiftFromModifiers(SDL_GetModState(), buttons);
            events.push_back(event);
            break;
        case SDL_EVENT_MOUSE_MOTION:
            event.type = EventType::kMouseMove;
            event.x = static_cast<int>(sdl.motion.x);
            event.y = static_cast<int>(sdl.motion.y);
            event.shift = ShiftFromModifiers(SDL_GetModState(), sdl.motion.state);
            events.push_back(event);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (sdl.wheel.y == 0)
                break;
            event.type = EventType::kMouseWheel;
            event.wheel = sdl.wheel.y > 0 ? 1 : -1;
            event.x = static_cast<int>(sdl.wheel.mouse_x);
            event.y = static_cast<int>(sdl.wheel.mouse_y);
            event.shift = ShiftFromModifiers(SDL_GetModState(), buttons);
            events.push_back(event);
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            event.type = EventType::kFocusGained;
            events.push_back(event);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            event.type = EventType::kFocusLost;
            events.push_back(event);
            break;
        case SDL_EVENT_WINDOW_MINIMIZED:
            event.type = EventType::kMinimized;
            events.push_back(event);
            break;
        case SDL_EVENT_WINDOW_RESTORED:
            event.type = EventType::kRestored;
            events.push_back(event);
            break;
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            event.type = EventType::kCloseRequested;
            events.push_back(event);
            break;
        default:
            break;
        }
    }
#if defined(__EMSCRIPTEN__) && defined(VERITY_TEST_HOOKS)
    for (const Event& event : events)
        if (event.type == EventType::kMouseDown || event.type == EventType::kMouseUp ||
            event.type == EventType::kMouseMove)
            RecordPointer(static_cast<int>(event.type), event.x, event.y, event.button);
#endif
#if !defined(__EMSCRIPTEN__)
    PlaySteps(events);
#endif
    if (options_.exit_after_ms > 0 && NowMs() >= options_.exit_after_ms && !exit_requested_) {
        exit_requested_ = true;
        Event close;
        close.type = EventType::kCloseRequested;
        close.time_ms = NowMs();
        events.push_back(close);
    }
    return events;
}

#if defined(__EMSCRIPTEN__)
void SdlHost::Present(const gfx::PixelBuffer& frame, const gfx::Rect& area)
{
    // The client area as RGBA bytes (little-endian 0xAABBGGRR, which is COLORREF's layout with alpha on top), into
    // the same buffer every time; the page shows it on its next animation frame.
    const double started = emscripten_get_now();
    constexpr std::uint32_t kOpaque = 0xFF000000U;
    const std::size_t count = static_cast<std::size_t>(kWindowWidth) * kWindowHeight;
    const int width = std::clamp(area.Width(), 0, kWindowWidth);
    const int height = std::clamp(area.Height(), 0, kWindowHeight);
    // Any bit that differs from the picture before (the new frame is written over it).
    std::uint32_t difference = 0;
    if (rgba_.size() != count || width < kWindowWidth || height < kWindowHeight) {
        rgba_.assign(count, kOpaque);
        difference = 1;
    }
    const gfx::PixelFormat& format = frame.format();
    if (format == gfx::kFormatXrgb32) {
        for (int y = 0; y < height; ++y) {
            const auto* in = reinterpret_cast<const std::uint32_t*>(frame.Row(area.top + y)) + area.left;
            std::uint32_t* out = rgba_.data() + static_cast<std::size_t>(y) * kWindowWidth;
            for (int x = 0; x < width; ++x) {
                const std::uint32_t v = in[x];
                const std::uint32_t pixel = kOpaque | ((v & 0xFFU) << 16) | (v & 0xFF00U) | ((v >> 16) & 0xFFU);
                difference |= out[x] ^ pixel;
                out[x] = pixel;
            }
        }
    } else if (format.bits_per_pixel == 16) {
        if (rgba_of_raw_.empty() || !(rgba_table_format_ == format)) {
            rgba_of_raw_.resize(0x10000);
            for (std::uint32_t raw = 0; raw < 0x10000; ++raw)
                rgba_of_raw_[raw] = kOpaque | gfx::ToColorRef(raw, format);
            rgba_table_format_ = format;
        }
        for (int y = 0; y < height; ++y) {
            const auto* in = reinterpret_cast<const std::uint16_t*>(frame.Row(area.top + y)) + area.left;
            std::uint32_t* out = rgba_.data() + static_cast<std::size_t>(y) * kWindowWidth;
            for (int x = 0; x < width; ++x) {
                const std::uint32_t pixel = rgba_of_raw_[in[x]];
                difference |= out[x] ^ pixel;
                out[x] = pixel;
            }
        }
    } else {
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                std::uint32_t& out = rgba_[static_cast<std::size_t>(y) * kWindowWidth + x];
                const std::uint32_t pixel = kOpaque | gfx::ToColorRef(frame.Get(area.left + x, area.top + y), format);
                difference |= out ^ pixel;
                out = pixel;
            }
    }
    if (difference != 0)
        ++frames_changed_;
    ShowFrame(reinterpret_cast<const std::uint8_t*>(rgba_.data()), kWindowWidth, kWindowHeight,
              emscripten_get_now() - started, static_cast<double>(frames_changed_));
    ++frames_presented_;
}
#else
void SdlHost::Present(const gfx::PixelBuffer& frame, const gfx::Rect& area)
{
    // The window's own surface, unless the desktop client's renderer shows the frame (a window has one or the other).
    SDL_Surface* surface = renderer_ ? nullptr : SDL_GetWindowSurface(window_);
    if (!surface && !renderer_)
        return;
    if (!last_frame_ || last_frame_->width() != kWindowWidth || last_frame_->height() != kWindowHeight)
        last_frame_ = std::make_unique<gfx::PixelBuffer>(kWindowWidth, kWindowHeight, gfx::kFormatXrgb32);
    // The client area, converted to XRGB8888 (the window surface's format on both builds).
    last_frame_->Fill(0, 0, kWindowWidth, kWindowHeight, 0);
    const bool same = frame.format() == gfx::kFormatXrgb32;
    for (int y = 0; y < std::min(area.Height(), kWindowHeight); ++y)
        for (int x = 0; x < std::min(area.Width(), kWindowWidth); ++x) {
            const std::uint32_t raw = frame.Get(area.left + x, area.top + y);
            last_frame_->Set(x, y,
                             same ? raw : gfx::FromColorRef(gfx::ToColorRef(raw, frame.format()), gfx::kFormatXrgb32));
        }
    if (renderer_) {
        SDL_UpdateTexture(texture_, nullptr, last_frame_->data(), last_frame_->pitch());
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, SDL_ALPHA_OPAQUE);
        SDL_RenderClear(renderer_);
        SDL_RenderTexture(renderer_, texture_, nullptr, nullptr);
        SDL_RenderPresent(renderer_);
        ++frames_presented_;
        return;
    }
    SDL_Surface* source = SDL_CreateSurfaceFrom(kWindowWidth, kWindowHeight, SDL_PIXELFORMAT_XRGB8888,
                                                last_frame_->data(), last_frame_->pitch());
    if (source) {
        SDL_BlitSurface(source, nullptr, surface, nullptr);
        SDL_DestroySurface(source);
        SDL_UpdateWindowSurface(window_);
    }
    ++frames_presented_;
}
#endif

std::string SdlHost::ClipboardText()
{
#if defined(__EMSCRIPTEN__)
    char* text = PageClipboardText();
    std::string result = text ? text : "";
    std::free(text);
#else
    char* text = SDL_GetClipboardText();
    std::string result = text ? text : "";
    SDL_free(text);
#endif
    return result;
}

void SdlHost::ShowMessage(const std::string& title, const std::string& text)
{
    std::fprintf(stderr, "[%s] %s\n", title.c_str(), text.c_str());
#if defined(__EMSCRIPTEN__)
    EM_ASM({ alert(UTF8ToString($0)); }, text.c_str());
#else
    if (shows_boxes_)
        ShowBox(window_, title, text, {"OK"}, 0, 0);
#endif
}

int SdlHost::AskMessage(const std::string& title, const std::string& text, const std::vector<std::string>& buttons,
                        int default_button, int cancel_button)
{
#if defined(__EMSCRIPTEN__)
    // One button is the page's alert, as ShowMessage shows it.
    if (buttons.size() > 1) {
        std::string captions;
        for (const std::string& caption : buttons)
            captions += (captions.empty() ? "" : "\n") + caption;
        std::fprintf(stderr, "[%s] %s\n", title.c_str(), text.c_str());
        return PageAskMessage(title.c_str(), text.c_str(), captions.c_str(), default_button, cancel_button);
    }
#endif
#if !defined(__EMSCRIPTEN__)
    // The desktop client on a real display: the box, with the original's buttons, its default on Enter and its
    // cancel on Escape. The game's text is Windows-1252; SDL takes UTF-8.
    if (shows_boxes_ && !buttons.empty()) {
        std::fprintf(stderr, "[%s] %s\n", title.c_str(), text.c_str());
        return ShowBox(window_, title, text, buttons, default_button, cancel_button);
    }
#endif
    (void)buttons;
    (void)cancel_button;
    // Natively no box is shown (the program runs without a window of its own): the default button answers.
    ShowMessage(title, text);
    return default_button;
}

#if !defined(__EMSCRIPTEN__)
// The steps due by now (VERITY_STEPS): their input joins this poll's, their shots are saved.
void SdlHost::PlaySteps(std::vector<Event>& events)
{
    const std::uint64_t now = NowMs();
    while (next_step_ < options_.steps.size() && options_.steps[next_step_].at_ms <= now) {
        const ScriptedInput& step = options_.steps[next_step_++];
        if (step.kind == ScriptedInput::Kind::kShot) {
            if (!options_.shots_folder.empty() && !SaveFrame(options_.shots_folder + "/" + step.shot))
                std::fprintf(stderr, "verity: steps: could not save %s\n", step.shot.c_str());
            continue;
        }
        Event event = step.event;
        event.time_ms = now;
        if (event.type == EventType::kCloseRequested)
            exit_requested_ = true;
        events.push_back(event);
    }
}
#endif

bool SdlHost::SaveFrame(const std::string& path) const
{
    if (!last_frame_)
        return false;
    SDL_Surface* surface = SDL_CreateSurfaceFrom(last_frame_->width(), last_frame_->height(), SDL_PIXELFORMAT_XRGB8888,
                                                 last_frame_->data(), last_frame_->pitch());
    if (!surface)
        return false;
    const bool saved = SDL_SaveBMP(surface, path.c_str());
    SDL_DestroySurface(surface);
    return saved;
}

} // namespace verity::host
