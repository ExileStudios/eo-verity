# The world fixtures (world_fixture.h): the world tool's tests run on them, verity-worldfixture writes them as
# folders, and verity-flow's migration sandbox (tools/flows) links them for its worlds. Written on their own: nothing
# in them comes from the tool's code.
add_library(verity_world_fixture STATIC world_fixture.cpp)
target_include_directories(verity_world_fixture PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_world_fixture PUBLIC verity_toollib_core)
target_compile_definitions(verity_world_fixture PRIVATE VERITY_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
verity_strict_warnings(verity_world_fixture)
verity_semantics(verity_world_fixture)

add_executable(verity-worldfixture world_fixture_main.cpp)
target_link_libraries(verity-worldfixture PRIVATE verity_world_fixture)
verity_strict_warnings(verity-worldfixture)
verity_semantics(verity-worldfixture)

if(NOT VERITY_BUILD_TESTS)
    return()
endif()

# verity-worldtool's tests (server/src/tools/world): GoogleTest suites. worldtool_tests links the tool's code;
# worldtool_program_tests runs the built program on the fixture worlds.
find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(worldtool_tests
    world_formats_test.cpp
    world_import_test.cpp
    world_quests_test.cpp
    world_reoserv_test.cpp
    world_ron_test.cpp
    world_cli_test.cpp)
target_link_libraries(worldtool_tests PRIVATE verity_world GTest::gtest GTest::gtest_main)
target_compile_definitions(worldtool_tests PRIVATE VERITY_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
verity_strict_warnings(worldtool_tests)
verity_semantics(worldtool_tests)
gtest_discover_tests(worldtool_tests DISCOVERY_TIMEOUT 60)

# The program as an operator runs it, on the fixture worlds: VERITY_WORLDTOOL (a path, from the repository when
# relative) when it is set, else this build's verity-worldtool. The seeded corruption draws its numbers as the test
# fixtures do (tools/flows/SeededRandom.h).
add_executable(worldtool_program_tests
    world_program.cpp
    world_program_import_test.cpp
    world_program_servers_test.cpp
    world_program_quests_test.cpp
    world_program_mutation_test.cpp
    world_program_arenas_test.cpp
    "${PROJECT_SOURCE_DIR}/server/src/arenas/ArenaFile.cpp"
    "${PROJECT_SOURCE_DIR}/tools/flows/SeededRandom.cpp")
target_include_directories(worldtool_program_tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/flows"
    "${PROJECT_SOURCE_DIR}/server/src") # the server's arena file reader, which reads back the arenas the import writes
target_link_libraries(worldtool_program_tests PRIVATE verity_world_fixture GTest::gtest GTest::gtest_main)
target_compile_definitions(worldtool_program_tests PRIVATE VERITY_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    VERITY_WORLDTOOL_PROGRAM="$<TARGET_FILE:verity-worldtool>")
add_dependencies(worldtool_program_tests verity-worldtool)
verity_strict_warnings(worldtool_program_tests)
verity_semantics(worldtool_program_tests)
gtest_discover_tests(worldtool_program_tests DISCOVERY_TIMEOUT 60)
