# SDL3 3.4.2 for both builds: the Emscripten port on the web, the same release built from source natively.
# The native archive and hash are the ones emsdk 7.0.1's port pins, so both builds use identical SDL sources.

set(VERITY_SDL3_VERSION "3.4.2")
set(VERITY_SDL3_SHA512
    "a17fe538993a3956e0b85fda21e7b431244e803a5facb35bb7a2bfd9ee23f1aac65838ed3225f526b81410cae7c23da7c40693c2e791385281f0764239116bce")

add_library(verity_sdl3 INTERFACE)

# OFF (verity-clientdev build --tests-only): no SDL3 is fetched or configured, and only the targets that need none can
# be built, the unit test programs among them. A tree configured so never builds the game's executables.
option(VERITY_SDL3 "Fetch and build SDL3 (OFF: the unit test programs only)" ON)

if(NOT VERITY_SDL3)
    message(STATUS "VERITY_SDL3=OFF: no SDL3; only the targets that need none can be built")
elseif(EMSCRIPTEN)
    target_compile_options(verity_sdl3 INTERFACE --use-port=sdl3)
    # SDL3's software framebuffer path calls Browser.createContext, which the port does not pull in by itself.
    target_link_options(verity_sdl3 INTERFACE --use-port=sdl3 "-sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE=$Browser")
else()
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3
        URL "https://github.com/libsdl-org/SDL/archive/release-${VERITY_SDL3_VERSION}.zip"
        URL_HASH SHA512=${VERITY_SDL3_SHA512}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SYSTEM)
    FetchContent_MakeAvailable(SDL3)
    target_link_libraries(verity_sdl3 INTERFACE SDL3::SDL3-static)
endif()
