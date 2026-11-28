// Toolchain probe: proves, in one program, the four things the port relies on.
//   1. A blocking loop with Sleep() that yields to the browser (JSPI) and keeps its stack.
//   2. C++ exceptions thrown and caught across frames (wasm exceptions, exnref).
//   3. SDL3: a 640x480 surface, a colour-keyed blit, read back pixel values.
//   4. A WebSocket carrying binary bytes 0x00..0xFF unchanged, echoed by a local server.
// Each result is printed as "PROBE <name> ok|FAIL <detail>"; the harness reads them from the console.

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/websocket.h>
#endif

namespace {

constexpr int kWidth = 640;
constexpr int kHeight = 480;
constexpr int kSleepRounds = 20;
constexpr int kSleepMs = 5;

void Report(const char* name, bool ok, const std::string& detail = {})
{
    std::printf("PROBE %s %s %s\n", name, ok ? "ok" : "FAIL", detail.c_str());
    std::fflush(stdout);
}

void Sleep(int ms)
{
#ifdef __EMSCRIPTEN__
    emscripten_sleep(static_cast<unsigned>(ms));
#else
    SDL_Delay(static_cast<Uint32>(ms));
#endif
}

// A recursive frame chain that sleeps at the bottom: the stack must survive the yield.
int SleepDeep(int depth)
{
    if (depth == 0) {
        Sleep(kSleepMs);
        return 0;
    }
    volatile int local = depth;
    int below = SleepDeep(depth - 1);
    return below + local;
}

void ProbeJspi()
{
    const Uint64 start = SDL_GetTicks();
    int sum = 0;
    for (int i = 0; i < kSleepRounds; ++i)
        sum += SleepDeep(10);
    const Uint64 elapsed = SDL_GetTicks() - start;
    const int expected = kSleepRounds * 55;
    Report("jspi_sleep", sum == expected && elapsed >= static_cast<Uint64>(kSleepRounds * kSleepMs),
           "sum=" + std::to_string(sum) + " elapsed_ms=" + std::to_string(elapsed));
}

struct ProbeError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

void Thrower(int depth)
{
    if (depth == 0)
        throw ProbeError("deep");
    Thrower(depth - 1);
}

void ProbeExceptions()
{
    bool caught = false;
    bool unwound_after_sleep = false;
    try {
        Sleep(1);
        Thrower(8);
    } catch (const ProbeError& error) {
        caught = std::string(error.what()) == "deep";
    }
    try {
        try {
            throw 42;
        } catch (int value) {
            Sleep(1);
            if (value == 42)
                throw;
        }
    } catch (int) {
        unwound_after_sleep = true;
    }
    Report("exceptions", caught && unwound_after_sleep);
}

void ProbeSdl()
{
    SDL_Surface* dest = SDL_CreateSurface(kWidth, kHeight, SDL_PIXELFORMAT_RGB565);
    SDL_Surface* source = SDL_CreateSurface(4, 1, SDL_PIXELFORMAT_RGB565);
    if (dest == nullptr || source == nullptr) {
        Report("sdl_surface", false, SDL_GetError());
        return;
    }
    const Uint32 black = SDL_MapSurfaceRGB(source, 0, 0, 0);
    const Uint32 red = SDL_MapSurfaceRGB(source, 255, 0, 0);
    const Uint32 white = SDL_MapSurfaceRGB(dest, 255, 255, 255);
    SDL_FillSurfaceRect(dest, nullptr, white);
    auto* src_pixels = static_cast<Uint16*>(source->pixels);
    src_pixels[0] = static_cast<Uint16>(black);
    src_pixels[1] = static_cast<Uint16>(red);
    src_pixels[2] = static_cast<Uint16>(black);
    src_pixels[3] = static_cast<Uint16>(red);
    SDL_SetSurfaceColorKey(source, true, black);
    SDL_Rect at{10, 10, 4, 1};
    SDL_BlitSurface(source, nullptr, dest, &at);
    const auto* row = reinterpret_cast<const Uint16*>(static_cast<const Uint8*>(dest->pixels) + 10 * dest->pitch);
    const bool keyed = row[10] == white && row[11] == red && row[12] == white && row[13] == red;
    Report("sdl_colorkey_blit", keyed);

    SDL_Window* window = SDL_CreateWindow("probe", kWidth, kHeight, 0);
    if (window == nullptr) {
        Report("sdl_window", false, SDL_GetError());
    } else {
        SDL_Surface* window_surface = SDL_GetWindowSurface(window);
        const bool shown = window_surface != nullptr && SDL_BlitSurface(dest, nullptr, window_surface, nullptr) &&
                           SDL_UpdateWindowSurface(window);
        Report("sdl_window", shown, SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?");
        SDL_DestroyWindow(window);
    }
    SDL_DestroySurface(source);
    SDL_DestroySurface(dest);
}

#ifdef __EMSCRIPTEN__
constexpr int kByteValues = 256;
constexpr int kEchoWaitRounds = 400;

struct EchoState {
    bool open = false;
    bool done = false;
    bool match = false;
    int received = 0;
};

EchoState g_echo;

bool OnOpen(int, const EmscriptenWebSocketOpenEvent* event, void*)
{
    std::array<unsigned char, kByteValues> bytes{};
    for (int i = 0; i < kByteValues; ++i)
        bytes[static_cast<size_t>(i)] = static_cast<unsigned char>(i);
    g_echo.open = true;
    emscripten_websocket_send_binary(event->socket, bytes.data(), bytes.size());
    return true;
}

bool OnMessage(int, const EmscriptenWebSocketMessageEvent* event, void*)
{
    g_echo.received = static_cast<int>(event->numBytes);
    bool same = !event->isText && event->numBytes == kByteValues;
    for (int i = 0; same && i < kByteValues; ++i)
        same = event->data[i] == static_cast<unsigned char>(i);
    g_echo.match = same;
    g_echo.done = true;
    return true;
}

bool OnError(int, const EmscriptenWebSocketErrorEvent*, void*)
{
    g_echo.done = true;
    return true;
}

void ProbeWebSocket()
{
    char* url = reinterpret_cast<char*>(EM_ASM_PTR({
        var param = new URLSearchParams(location.search).get('ws') || String();
        return stringToNewUTF8(param);
    }));
    std::string ws_url = url;
    free(url);
    if (ws_url.empty()) {
        Report("websocket", false, "no ?ws= url");
        return;
    }
    EmscriptenWebSocketCreateAttributes attributes;
    emscripten_websocket_init_create_attributes(&attributes);
    attributes.url = ws_url.c_str();
    const EMSCRIPTEN_WEBSOCKET_T socket = emscripten_websocket_new(&attributes);
    emscripten_websocket_set_onopen_callback(socket, nullptr, OnOpen);
    emscripten_websocket_set_onmessage_callback(socket, nullptr, OnMessage);
    emscripten_websocket_set_onerror_callback(socket, nullptr, OnError);
    // The callbacks arrive only while this loop yields: that is the original message-loop model.
    for (int i = 0; i < kEchoWaitRounds && !g_echo.done; ++i)
        Sleep(kSleepMs);
    Report("websocket", g_echo.open && g_echo.match, "received=" + std::to_string(g_echo.received));
    emscripten_websocket_close(socket, 1000, "done");
    emscripten_websocket_delete(socket);
}
#endif

} // namespace

int main(int, char**)
{
#ifndef __EMSCRIPTEN__
    // Native runs never show a window: SDL's offscreen driver renders into memory only.
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
#endif
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        Report("sdl_init", false, SDL_GetError());
        return 1;
    }
    Report("sdl_init", true, SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?");
    ProbeJspi();
    ProbeExceptions();
    ProbeSdl();
#ifdef __EMSCRIPTEN__
    ProbeWebSocket();
#endif
    SDL_Quit();
    std::printf("PROBE done\n");
    std::fflush(stdout);
    return 0;
}
