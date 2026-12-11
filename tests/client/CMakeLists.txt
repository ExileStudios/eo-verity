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

# The game units themselves, for the fixes made to them (ADAPTATIONS.md): built with the legacy prelude, as in the game,
# and with the program's zero-filling operator new (platform/src/legacy/Heap.cpp, SEMANTICS.md #25), the heap the units
# meet in the game: their file reads (Config::LoadSettings and the others) take a buffer one byte longer than the file
# and leave that byte to the heap, which is zero there. No leak check at exit: the game never frees its objects
# (game/GameHeap.cpp).
set(VERITY_GAME_TEST_HEAP "${CMAKE_CURRENT_LIST_DIR}/../../platform/src/legacy/Heap.cpp" game/GameHeap.cpp)
if(TARGET verity_game)
    add_executable(client_game_tests $<TARGET_OBJECTS:client_tests_main> $<TARGET_OBJECTS:client_tests_no_dialogs>
        game/SweepTest.cpp game/DrawRateTest.cpp game/HunkTest.cpp game/PacketTest.cpp game/PubTest.cpp
        game/ChatWrapTest.cpp game/ConfigTest.cpp game/QuestWarpTest.cpp game/ActionDateTest.cpp game/MapNameTest.cpp
        ${VERITY_GAME_TEST_HEAP})
    target_compile_definitions(client_game_tests PRIVATE VERITY_PRESETS_DIR="${CMAKE_CURRENT_LIST_DIR}/../../presets")
    target_link_libraries(client_game_tests PRIVATE verity_game compat::vcl verity_platform_legacy verity_doctest)
    verity_client_legacy_options(client_game_tests)
    if(EMSCRIPTEN)
        target_link_options(client_game_tests PRIVATE -sENVIRONMENT=node -sNODERAWFS=1)
    endif()
    add_test(NAME client_game_tests COMMAND client_game_tests)
    # ConfigTest.cpp and ConfigTest03.cpp both write and remove config/setup.ini in the shared working folder.
    set_tests_properties(client_game_tests PROPERTIES RESOURCE_LOCK client_config_setup_ini)
endif()

# The same draw rate, packet and pub file tests on the 0.3.29K units (client/adapt/DrawRate.cpp built for that tree,
# its 6 ms ticks), and K's own setup.ini parser on the presets.
if(TARGET verity_game_0329k)
    add_executable(client_game_tests_0329k $<TARGET_OBJECTS:client_tests_main>
        $<TARGET_OBJECTS:client_tests_no_dialogs> game/DrawRateTest.cpp game/ConfigTest03.cpp game/ClockTest03.cpp
        game/MenuTest03.cpp game/PacketTest.cpp game/PubTest.cpp game/HunkTest03.cpp game/FixesTest03.cpp
        game/PointerWidthTest03.cpp game/ChatWrapTest.cpp game/QuestWarpTest.cpp game/ActionDateTest.cpp
        game/BoxTextTest.cpp game/MapNameTest.cpp
        ${VERITY_GAME_TEST_HEAP})
    target_compile_definitions(client_game_tests_0329k PRIVATE
        VERITY_PRESETS_DIR="${CMAKE_CURRENT_LIST_DIR}/../../presets")
    target_link_libraries(client_game_tests_0329k PRIVATE verity_game_0329k compat::vcl verity_platform_legacy
        verity_doctest)
    verity_client_legacy_options(client_game_tests_0329k)
    if(EMSCRIPTEN)
        target_link_options(client_game_tests_0329k PRIVATE -sENVIRONMENT=node -sNODERAWFS=1)
    endif()
    add_test(NAME client_game_tests_0329k COMMAND client_game_tests_0329k)
    set_tests_properties(client_game_tests_0329k PROPERTIES RESOURCE_LOCK client_config_setup_ini)
endif()

# The GDI oracle: compares the platform's GDI rules with this machine's GDI (Windows only, run by verity-clientdev
# check).
if(WIN32 AND NOT EMSCRIPTEN)
    add_executable(client_gdi_oracle gdi_oracle/GdiOracle.cpp)
    target_link_libraries(client_gdi_oracle PRIVATE verity_platform_gfx gdi32)
    verity_client_target_options(client_gdi_oracle)
endif()
