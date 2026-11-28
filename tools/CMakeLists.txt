# The host tools: verity_toollib, the library the developer tools share, and the tools built on it. Windows, Linux and
# macOS (macOS: the presets are there; not verified on the project's machines).

add_subdirectory(lib)
add_subdirectory(client)

# The developer tools (each folder's CMakeLists.txt says what it is).
add_subdirectory(schema)
add_subdirectory(inventory)
add_subdirectory(ledger)
add_subdirectory(check)
add_subdirectory(coverage)
add_subdirectory(release)
add_subdirectory(flows)
add_subdirectory(branding)

if(VERITY_BUILD_TESTS)
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    find_package(LibLZMA REQUIRED)
    add_executable(devtools_tests
        schema/tests/schema_test.cpp
        inventory/tests/inventory_test.cpp
        ledger/tests/ledger_test.cpp
        check/tests/check_test.cpp
        coverage/tests/coverage_test.cpp
        test/tests/dockerignore_test.cpp
        release/tests/archive_test.cpp
        release/tests/fonts_test.cpp
        release/tests/release_test.cpp
        flows/tests/arguments_test.cpp
        flows/tests/eoclient_test.cpp
        flows/tests/seededrandom_test.cpp
        flows/tests/server_test.cpp
        branding/tests/branding_test.cpp
        client/tests/dfm_test.cpp
        client/tests/gate_test.cpp
        client/tests/ledger_test.cpp)
    target_include_directories(devtools_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/lib/tests")
    # liblzma: the archive tests make an xz to read
    target_link_libraries(devtools_tests PRIVATE verity_gen_schema verity_inventory verity_ledger verity_check
        verity_replay_coverage verity_release verity_flowlib verity_branding verity_clientdev
        LibLZMA::LibLZMA GTest::gtest GTest::gtest_main)
    # the release's tests read the repository (its presets, VERSION, CHANGELOG.md and the cached free fonts), the
    # Docker context's the root CMakeLists.txt and the .dockerignore, the branding's the committed SVGs, and the flows'
    # server tests run toollib's child_echo as their server
    target_compile_definitions(devtools_tests PRIVATE
        VERITY_SOURCE_ROOT="${PROJECT_SOURCE_DIR}" VERITY_CHILD_ECHO="$<TARGET_FILE:child_echo>")
    add_dependencies(devtools_tests child_echo)
    verity_strict_warnings(devtools_tests)
    verity_semantics(devtools_tests)
    gtest_discover_tests(devtools_tests DISCOVERY_TIMEOUT 60)
endif()
