find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

# No test may open a window (no_dialogs.cpp): every test executable links this object, which sends the CRT's reports,
# abort() and failed parameter checks to stderr and exit code 3 before main() runs.
add_library(verity_test_no_dialogs OBJECT no_dialogs.cpp)
verity_strict_warnings(verity_test_no_dialogs)

# compat/core against values measured on the real C++Builder 5 RTM runtime (golden/bcb5_rtl.txt).
add_executable(compat_core_tests
    compat/golden.cpp
    compat/ansistring_test.cpp
    compat/sysutils_test.cpp
    compat/datetime_test.cpp
    compat/classes_test.cpp
    compat/random_test.cpp
    compat/thread_test.cpp
    compat/paths_test.cpp
    compat/encode_number_test.cpp
    compat/eval_order_test.cpp
    compat/test_hooks_test.cpp
    $<TARGET_OBJECTS:verity_test_no_dialogs>)
target_link_libraries(compat_core_tests PRIVATE compat::core GTest::gtest GTest::gtest_main)
target_compile_definitions(compat_core_tests PRIVATE
    VERITY_GOLDEN_FILE="${CMAKE_CURRENT_SOURCE_DIR}/golden/bcb5_rtl.txt")
verity_strict_warnings(compat_core_tests)
verity_semantics(compat_core_tests)
gtest_discover_tests(compat_core_tests DISCOVERY_TIMEOUT 60)

# The server's new code: settings, listeners, the id allocator, the MySQL dialect and crypt, the database on each
# backend, the socket stand-ins, the fault translator.
if(TARGET verity_vcl)
    add_executable(server_tests
        app/seh_test.cpp
        net/id_allocator_test.cpp
        net/scktcomp_test.cpp
        db/dialect_test.cpp
        db/database_test.cpp
        app/settings_test.cpp
        net/endpoint_test.cpp
        net/client_address_test.cpp
        security/password_test.cpp
        resume/resume_test.cpp
        versions/versions_test.cpp
        maps/warp_levels_test.cpp
        npctalk/npc_talk_test.cpp
        arenas/arena_file_test.cpp
        arenas/built_in_test.cpp
        sln/sln_test.cpp
        app/no_dialogs_test.cpp
        app/presets_test.cpp
        app/log_text_test.cpp
        app/action_gap_test.cpp
        $<TARGET_OBJECTS:verity_test_no_dialogs>)
    target_link_libraries(server_tests PRIVATE verity_vcl verity_schema verity_toollib GTest::gtest GTest::gtest_main)
    target_compile_definitions(server_tests PRIVATE
        VERITY_EXAMPLE_INI="${PROJECT_SOURCE_DIR}/server/config/verity.example.ini"
        VERITY_PRESETS_DIR="${PROJECT_SOURCE_DIR}/presets"
        VERITY_ARENA_FIXTURES="${PROJECT_SOURCE_DIR}/tests/fixtures/arenas")
    verity_strict_warnings(server_tests)
    verity_semantics(server_tests)
    if(MSVC)
        target_compile_options(server_tests PRIVATE /EHa) # S-AV: the translator test faults on purpose
    endif()
    gtest_discover_tests(server_tests DISCOVERY_TIMEOUT 60)

    # The import from EOSERV, etheos and REOSERV (docs/server/EOSERV_IMPORT.md): each mapping, the carried password,
    # the report.
    add_executable(import_tests db/import_eoserv_test.cpp db/import_reoserv_test.cpp db/import_command_test.cpp
        db/import_load_test.cpp db/setup_test.cpp security/import_password_test.cpp
        $<TARGET_OBJECTS:verity_test_no_dialogs>)
    target_link_libraries(import_tests PRIVATE verity_import verity_vcl verity_schema GTest::gtest GTest::gtest_main)
    target_compile_definitions(import_tests PRIVATE
        VERITY_IMPORT_REPORT_SCHEMA="${PROJECT_SOURCE_DIR}/docs/server/import-report.schema.json"
        VERITY_ACCEPT_LOSS_SCHEMA="${PROJECT_SOURCE_DIR}/docs/server/accept-loss.schema.json"
        VERITY_IMPORT_FIXTURES="${PROJECT_SOURCE_DIR}/tests/fixtures/import/db")
    verity_strict_warnings(import_tests)
    verity_semantics(import_tests)
    gtest_discover_tests(import_tests DISCOVERY_TIMEOUT 60)
    # The Compose stack publishes the container ports its server listens on, whatever server.ini says
    # (docs/server/DOCKER.md, "MariaDB with Compose")
    add_test(NAME compose_ports COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/docker/check_compose_ports.cmake")

    # The game timer's tick schedule, two of whose tests measure real time (TimerService.*): each runs alone, as a
    # busy host's other tests (ctest -j, world_tests above all) would move the ticks they measure.
    add_executable(timer_tests app/timer_test.cpp $<TARGET_OBJECTS:verity_test_no_dialogs>)
    target_link_libraries(timer_tests PRIVATE verity_vcl GTest::gtest GTest::gtest_main)
    verity_strict_warnings(timer_tests)
    verity_semantics(timer_tests)
    gtest_discover_tests(timer_tests DISCOVERY_TIMEOUT 60 PROPERTIES RUN_SERIAL TRUE)

    # The original units themselves: the behaviour SEMANTICS.md fixes where standard C++ leaves it open.
    # Linking the object library adds its objects, its include folders and the legacy prelude, so these tests are
    # built as the units are (legacy warnings: they include the units' headers).
    add_executable(game_tests game/uninit_test.cpp game/idtable_test.cpp game/console_test.cpp game/zeroed_heap_test.cpp
        game/chest_test.cpp game/stdio_test.cpp game/missing_pub_test.cpp game/tile_spec_test.cpp
        game/banned_test.cpp game/import_boards_test.cpp game/quest_counters_test.cpp
        ${PROJECT_SOURCE_DIR}/server/src/app/Console.cpp ${PROJECT_SOURCE_DIR}/server/src/app/TestHooks.cpp
        ${PROJECT_SOURCE_DIR}/server/src/app/ZeroedHeap.cpp
        $<TARGET_OBJECTS:verity_test_no_dialogs>)
    target_include_directories(game_tests PRIVATE "${PROJECT_SOURCE_DIR}/server/src")
    # import_boards_test writes the boards file with the import's own writer
    target_link_libraries(game_tests PRIVATE verity_game verity_vcl verity_schema verity_import GTest::gtest
        GTest::gtest_main)
    verity_legacy_warnings(game_tests)
    verity_semantics(game_tests)
    if(MSVC)
        target_compile_options(game_tests PRIVATE /EHa)
    endif()
    # The original units keep their objects for the life of the process: the original server frees no controller, and
    # Settings, MapContainer and mySQLdb allocate in their constructors with nothing to free it. So a test that builds
    # one leaks by design, and LeakSanitizer would fail it on Linux; memory errors still stop the run.
    gtest_discover_tests(game_tests DISCOVERY_TIMEOUT 60 PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

    # The whole server in the test process (world/World.h): the game's rules driven through its packets, with no
    # listener, port, game data or other process. The developer suite's core (docs/server/BUILD.md).
    add_executable(world_tests world/World.cpp world/WorldData.cpp world/Protocol.cpp world/Flows.cpp world/Game.cpp
        world/account_test.cpp world/db_error_test.cpp world/game_test.cpp world/v03_game_test.cpp world/v03_create_test.cpp world/v03_player_test.cpp world/v03_items_test.cpp world/v03_screen_test.cpp world/v03_shop_test.cpp world/v03_lookup_test.cpp world/quirks_test.cpp world/v03_tp_test.cpp world/activity_test.cpp world/viewedge_test.cpp world/sln_test.cpp
        world/logtext_test.cpp world/warp_levels_test.cpp world/arenas_test.cpp world/home_scroll_test.cpp
        world/client_maps_test.cpp world/levelup_kill_test.cpp world/respawn_hp_test.cpp world/action_date_test.cpp
        world/stale_trade_test.cpp world/guild_create_test.cpp world/npc_talk_test.cpp
        world/import_login_test.cpp world/import_quest_test.cpp world/login_work_test.cpp world/double_login_test.cpp
        ${PROJECT_SOURCE_DIR}/server/src/app/MainFormLoader.cpp ${PROJECT_SOURCE_DIR}/server/src/app/TestHooks.cpp
        ${PROJECT_SOURCE_DIR}/server/src/app/ZeroedHeap.cpp
        $<TARGET_OBJECTS:verity_test_no_dialogs>)
    target_include_directories(world_tests PRIVATE "${PROJECT_SOURCE_DIR}/server/src" "${CMAKE_CURRENT_SOURCE_DIR}")
    # import_quest_test reads the golden translated quests' expected.json with the import's JSON reader
    target_link_libraries(world_tests PRIVATE verity_game verity_vcl verity_schema verity_import GTest::gtest
        GTest::gtest_main)
    target_compile_definitions(world_tests PRIVATE
        VERITY_QUEST_FIXTURES="${PROJECT_SOURCE_DIR}/tests/fixtures/import/quests"
        VERITY_ARENA_FIXTURES="${PROJECT_SOURCE_DIR}/tests/fixtures/arenas")
    verity_legacy_warnings(world_tests)
    verity_semantics(world_tests)
    if(MSVC)
        target_compile_options(world_tests PRIVATE /EHa)
    endif()
    # One World at a time per process (the units' globals); ctest runs each test in its own process anyway.
    gtest_discover_tests(world_tests DISCOVERY_TIMEOUT 60 PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endif()

# The two programs' own start-up work, run as processes on temporary folders (app/programs_test.cpp): verity-dbtool's
# commands and their exit lines, and verity-server's logs/ and cache/ folders, with no port or game data.
if(TARGET verity-server AND TARGET verity-dbtool AND TARGET verity-flow)
    add_executable(programs_tests app/programs_test.cpp $<TARGET_OBJECTS:verity_test_no_dialogs>)
    target_link_libraries(programs_tests PRIVATE verity_flowlib GTest::gtest GTest::gtest_main)
    target_compile_definitions(programs_tests PRIVATE
        VERITY_DBTOOL_PROGRAM="$<TARGET_FILE:verity-dbtool>"
        VERITY_SERVER_PROGRAM="$<TARGET_FILE:verity-server>"
        VERITY_FLOW_PROGRAM="$<TARGET_FILE:verity-flow>"
        VERITY_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_dependencies(programs_tests verity-server verity-dbtool verity-flow)
    verity_strict_warnings(programs_tests)
    verity_semantics(programs_tests)
    gtest_discover_tests(programs_tests DISCOVERY_TIMEOUT 60)
endif()
