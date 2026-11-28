# Client unit tests (native; the same sources also build for wasm and run under node in the check script).

# doctest's runner includes <windows.h>, which the legacy prelude (force-included through compat::vcl) replaces;
# it is built apart from the tests that use the legacy headers.
add_library(client_tests_main OBJECT main.cpp)
target_link_libraries(client_tests_main PRIVATE verity_doctest)
verity_client_target_options(client_tests_main)

# No test may open a window: the server's no_dialogs.cpp sends the CRT's reports, abort() and failed parameter checks
# to stderr and exit code 3 before main() runs (Windows only; elsewhere it is empty).
add_library(client_tests_no_dialogs OBJECT ${CMAKE_CURRENT_LIST_DIR}/../server/no_dialogs.cpp)
verity_client_target_options(client_tests_no_dialogs)

add_executable(client_tests $<TARGET_OBJECTS:client_tests_main> $<TARGET_OBJECTS:client_tests_no_dialogs>
    net/ConnectionGuardTest.cpp
    net/WebSocketUrlTest.cpp
    net/ResumeTest.cpp
    res/PeResourcesTest.cpp
    res/DibTest.cpp
    res/AssetEgfTest.cpp
    gfx/BlitTest.cpp
    audio/AudioTest.cpp
    legacy/LegacyTest.cpp
    legacy/StandInTest.cpp
    semantics/EncodeNumberTest.cpp)
target_link_libraries(client_tests PRIVATE verity_platform_legacy verity_platform_net verity_platform_res
    verity_platform_gfx verity_platform_audio verity_doctest)
verity_client_target_options(client_tests)
if(EMSCRIPTEN)
    target_link_options(client_tests PRIVATE -sENVIRONMENT=node -sNODERAWFS=1)
endif()
add_test(NAME client_tests COMMAND client_tests)

# The game units themselves, for the fixes made to them (ADAPTATIONS.md): built with the legacy prelude, as in the game.
if(TARGET verity_game)
    add_executable(client_game_tests $<TARGET_OBJECTS:client_tests_main> $<TARGET_OBJECTS:client_tests_no_dialogs>
        game/SweepTest.cpp game/DrawRateTest.cpp game/HunkTest.cpp)
    target_link_libraries(client_game_tests PRIVATE verity_game compat::vcl verity_platform_legacy verity_doctest)
    verity_client_legacy_options(client_game_tests)
    if(EMSCRIPTEN)
        target_link_options(client_game_tests PRIVATE -sENVIRONMENT=node -sNODERAWFS=1)
    endif()
    add_test(NAME client_game_tests COMMAND client_game_tests)
endif()

# The GDI oracle: compares the platform's GDI rules with this machine's GDI (Windows only, run by verity-clientdev
# check).
if(WIN32 AND NOT EMSCRIPTEN)
    add_executable(client_gdi_oracle gdi_oracle/GdiOracle.cpp)
    target_link_libraries(client_gdi_oracle PRIVATE verity_platform_gfx gdi32)
    verity_client_target_options(client_gdi_oracle)
endif()
