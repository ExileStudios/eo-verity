#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/em_asm.h>
#endif

int main(int argc, char** argv)
{
    const int result = doctest::Context(argc, argv).run();
#ifdef __EMSCRIPTEN__
    // Emscripten's WebSocket library keeps one event block for the life of the page, allocated on the first socket
    // event and never freed (library_websocket.js, getSocketEvent); the socket tests' refused connections reach it.
    // Freed here, so the sanitizer build's leak check sees only the tests' own allocations.
    EM_ASM({
        if (typeof WS != 'undefined' && WS.socketEvent) {
            _free(WS.socketEvent);
            WS.socketEvent = 0;
        }
    });
#endif
    return result;
}
