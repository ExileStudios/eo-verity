# The host tools: verity_toollib, the library verity-dbtool, verity-worldtool and the developer tools share, and the
# tools built on it. Windows, Linux and macOS (macOS: checked by CI, .github/workflows/macos.yml).

# verity-doctor, verity-test and verity-clientdev (whose build verity-test's client half runs): in the bootstrap
# build (VERITY_TOOLS_BOOTSTRAP) the programs go to bin/ at the build folder's top, with no folder per configuration, so
# a fresh clone finds them at build/bootstrap/bin.
function(verity_bootstrap_output target)
    if(VERITY_TOOLS_BOOTSTRAP)
        set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<0:>")
    endif()
endfunction()

add_subdirectory(lib)
add_subdirectory(doctor)
add_subdirectory(client)
add_subdirectory(test)
if(VERITY_TOOLS_BOOTSTRAP)
    return()
endif()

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
        doctor/tests/doctor_test.cpp
        test/tests/suite_test.cpp
        test/tests/halves_test.cpp
        test/tests/agents_md_test.cpp
        test/tests/dockerignore_test.cpp
        test/tests/gitignore_test.cpp
        release/tests/archive_test.cpp
        release/tests/fonts_test.cpp
        release/tests/release_test.cpp
        flows/tests/arguments_test.cpp
        flows/tests/eoclient_test.cpp
        flows/tests/importsource_test.cpp
        flows/tests/seededrandom_test.cpp
        flows/tests/server_test.cpp
        branding/tests/branding_test.cpp
        client/tests/dfm_test.cpp
        client/tests/gate_test.cpp
        client/tests/ledger_test.cpp
        client/tests/font_faces_test.cpp)
    target_include_directories(devtools_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/lib/tests")
    # liblzma: the archive tests make an xz to read
    target_link_libraries(devtools_tests PRIVATE verity_gen_schema verity_inventory verity_ledger verity_check
        verity_replay_coverage verity_suite verity_release verity_flowlib verity_branding verity_clientdev
        LibLZMA::LibLZMA GTest::gtest GTest::gtest_main)
    # the suite's tests run CMake's command mode as their halves; the release's read the repository (its presets,
    # VERSION, CHANGELOG.md and the cached free fonts), the branding's the committed SVGs, and the flows' server tests
    # run toollib's child_echo as their server
    target_compile_definitions(devtools_tests PRIVATE VERITY_CMAKE_COMMAND="${CMAKE_COMMAND}"
        VERITY_SOURCE_ROOT="${PROJECT_SOURCE_DIR}" VERITY_CHILD_ECHO="$<TARGET_FILE:child_echo>")
    add_dependencies(devtools_tests child_echo)
    verity_strict_warnings(devtools_tests)
    verity_semantics(devtools_tests)
    gtest_discover_tests(devtools_tests DISCOVERY_TIMEOUT 60)
endif()
