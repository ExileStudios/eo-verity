# The fresh-agent migration test's harness (tools/flows/Migration.h; README.md here): migration_tests, which reads the
# guide's commands, checks the checks, and runs the guide's world half on a sandbox made with this build's world and
# asset tools.
find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(migration_tests migration_test.cpp)
target_link_libraries(migration_tests PRIVATE verity_migration GTest::gtest GTest::gtest_main)
target_compile_definitions(migration_tests PRIVATE VERITY_SOURCE_ROOT="${PROJECT_SOURCE_DIR}"
    VERITY_TOOLS_BUILD="${CMAKE_BINARY_DIR}" VERITY_WORLDTOOL_PROGRAM="$<TARGET_FILE:verity-worldtool>")
add_dependencies(migration_tests verity-worldtool verity-assets verity-soundfont verity-egfpatch)
verity_strict_warnings(migration_tests)
verity_semantics(migration_tests)
gtest_discover_tests(migration_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 900)
