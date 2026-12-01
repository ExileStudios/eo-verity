# Platform layer: the stand-ins for the original's platform (VCL, TDx/DirectX, Win32, Winsock, DirectMusic) and the
# services they run on. Built as part of client/CMakeLists.txt.

# Services, written against the standard library only.
add_library(verity_platform_res STATIC
    src/res/PeResources.cpp
    src/res/Dib.cpp)
target_include_directories(verity_platform_res PUBLIC include)
verity_client_target_options(verity_platform_res)

add_library(verity_platform_gfx STATIC
    src/gfx/PixelBuffer.cpp
    src/gfx/Blit.cpp
    src/gfx/Convert.cpp
    src/gfx/Shapes.cpp)
target_include_directories(verity_platform_gfx PUBLIC include)
verity_client_target_options(verity_platform_gfx)

# The asset files the platform reads (graphics libraries, sounds, music, fonts): files natively, the page's asset
# store in the browser.
add_library(verity_platform_asset STATIC
    src/asset/Assets.cpp)
target_include_directories(verity_platform_asset PUBLIC include)
verity_client_target_options(verity_platform_asset)

add_library(verity_platform_text STATIC
    src/text/FontLibrary.cpp)
target_include_directories(verity_platform_text PUBLIC include)
target_link_libraries(verity_platform_text PRIVATE verity_platform_asset)
verity_client_target_options(verity_platform_text)

add_library(verity_platform_audio STATIC
    src/audio/Mixer.cpp
    src/audio/Music.cpp
    src/audio/SoundFontSynth.cpp
    src/audio/DlsSoundFont.cpp
    src/audio/GeneralUserVoicing.cpp)
target_include_directories(verity_platform_audio PUBLIC include)
# TinySoundFont (MIT) and TinyMidiLoader (zlib), vendored: third_party/tinysoundfont/README.md.
target_include_directories(verity_platform_audio SYSTEM PRIVATE third_party/tinysoundfont)
verity_client_target_options(verity_platform_audio)

# Renders a MIDI file through the music synthesizer to a WAV file (voicing it against a reference): native only.
if(NOT EMSCRIPTEN)
    add_executable(verity_music_render tools/music_render.cpp)
    target_link_libraries(verity_music_render PRIVATE verity_platform_audio)
    verity_client_target_options(verity_music_render)
endif()

add_library(verity_platform_net STATIC
    src/net/ConnectionGuard.cpp
    src/net/Resume.cpp
    src/net/TcpTransport.cpp
    src/net/WebSocketTransport.cpp
    src/net/WebSocketUrl.cpp)
target_include_directories(verity_platform_net PUBLIC include)
verity_client_target_options(verity_platform_net)
if(WIN32)
    target_link_libraries(verity_platform_net PUBLIC ws2_32)
endif()
# The play build only: the connection guard also dials private and link-local IPv4 literals (ConnectionGuard.h).
option(VERITY_GUARD_ALLOW_LAN "Connection guard also allows private/link-local IPv4 literals (play build)" OFF)
if(VERITY_GUARD_ALLOW_LAN)
    target_compile_definitions(verity_platform_net PUBLIC VERITY_GUARD_ALLOW_LAN)
endif()
# The operator release only: the connection guard dials any well-formed host the site's setup.ini names, never port
# 8078 (ConnectionGuard.h), for a private server on the public internet.
option(VERITY_OPERATOR_BUILD "Connection guard allows any host the operator configures (operator release)" OFF)
if(VERITY_OPERATOR_BUILD AND VERITY_GUARD_ALLOW_LAN)
    message(FATAL_ERROR "VERITY_OPERATOR_BUILD and VERITY_GUARD_ALLOW_LAN are two different builds")
endif()
if(VERITY_OPERATOR_BUILD)
    target_compile_definitions(verity_platform_net PUBLIC VERITY_OPERATOR_BUILD)
endif()

add_library(verity_platform_host STATIC
    src/host/Host.cpp)
target_include_directories(verity_platform_host PUBLIC include)
target_link_libraries(verity_platform_host PUBLIC verity_platform_gfx)
verity_client_target_options(verity_platform_host)

# The SDL3 host: window, input, audio device, clock.
add_library(verity_platform_sdl STATIC
    src/host/SdlHost.cpp
    src/host/KeyMap.cpp
    src/host/Steps.cpp)
target_link_libraries(verity_platform_sdl PUBLIC verity_platform_host verity_platform_audio verity_sdl3)
verity_client_target_options(verity_platform_sdl)
# What the tests read from the page (the pointer log here; the asset logs and the presentation's stats in
# client/web). Off in the play build, which keeps nothing only a test reads.
option(VERITY_TEST_HOOKS "Keep the page's test hooks (logs and stats the e2e tests read)" ON)
if(VERITY_TEST_HOOKS)
    target_compile_definitions(verity_platform_sdl PRIVATE VERITY_TEST_HOOKS)
endif()
# The desktop client (verity-clientdev build native --desktop; docs/client/ADAPTATIONS.md, "The desktop client"): the
# player's own window, sound device and message boxes, the data folder beside the program. A player's build, so it is
# also the operator build's guard and keeps no test hooks. Every other native build is the headless one.
option(VERITY_DESKTOP_CLIENT "The desktop client: a visible window, sound and message boxes (a player's build)" OFF)
if(VERITY_DESKTOP_CLIENT)
    if(EMSCRIPTEN OR NOT VERITY_OPERATOR_BUILD OR VERITY_TEST_HOOKS)
        message(FATAL_ERROR "VERITY_DESKTOP_CLIENT is a native build with VERITY_OPERATOR_BUILD=ON and "
            "VERITY_TEST_HOOKS=OFF")
    endif()
    target_compile_definitions(verity_platform_sdl PRIVATE VERITY_DESKTOP_CLIENT)
endif()

# The original's platform under its own names: the headers the game units include, on top of compat/core's <vcl.h>.
# Only the VCL header folders come from compat::vcl here; its force-included legacy prelude (Borland rand, path
# macros for fopen/remove/access) is for the game units alone, which link compat::vcl themselves.
add_library(verity_platform_legacy_headers INTERFACE)
get_target_property(_verity_vcl_includes compat_vcl INTERFACE_INCLUDE_DIRECTORIES)
target_include_directories(verity_platform_legacy_headers INTERFACE legacy ${_verity_vcl_includes})
target_link_libraries(verity_platform_legacy_headers INTERFACE compat::core verity_platform_gfx)

# Their implementations.
add_library(verity_platform_legacy STATIC
    src/legacy/DirectMusic.cpp
    src/legacy/Forms.cpp
    src/legacy/Gdi.cpp
    src/legacy/Graphics.cpp
    src/legacy/Io.cpp
    src/legacy/KeyPacing.cpp
    src/legacy/RegistryClipboard.cpp
    src/legacy/Runtime.cpp
    src/legacy/ScktComp.cpp
    src/legacy/TDxDraw.cpp
    src/legacy/TDxSoundInput.cpp
    src/legacy/TypingHold.cpp
    src/legacy/Win32.cpp)
target_link_libraries(verity_platform_legacy PUBLIC verity_platform_legacy_headers verity_platform_res
    verity_platform_gfx
    verity_platform_text verity_platform_audio verity_platform_net verity_platform_host verity_platform_asset)
verity_client_target_options(verity_platform_legacy)
if(VERITY_TEST_HOOKS)
    # The music's state for the page's tests (DirectMusic.cpp, ShowMusic).
    target_compile_definitions(verity_platform_legacy PRIVATE VERITY_TEST_HOOKS)
endif()

# The program's entry (main -> WinMain) with the SDL host, and its zero-filling heap (Heap.cpp).
add_library(verity_platform_entry OBJECT
    src/legacy/Entry.cpp
    src/legacy/Heap.cpp)
target_link_libraries(verity_platform_entry PUBLIC verity_platform_legacy verity_platform_sdl)
verity_client_target_options(verity_platform_entry)
if(VERITY_TEST_HOOKS)
    # A fixed random seed for test runs (Entry.cpp, UseFixedRandomSeed).
    target_compile_definitions(verity_platform_entry PRIVATE VERITY_TEST_HOOKS)
endif()
# The version `--version` prints and the release checks each program for (tools/release, CheckClientVersion).
target_compile_definitions(verity_platform_entry PRIVATE "VERITY_CLIENT_VERSION=\"${PROJECT_VERSION}\"")
if(VERITY_DESKTOP_CLIENT)
    # The data folder beside the program, and a box when it is missing (Entry.cpp).
    target_compile_definitions(verity_platform_entry PRIVATE VERITY_DESKTOP_CLIENT)
endif()
