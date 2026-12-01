# The host tools' shared code (namespace verity::tools), in two libraries:
# - verity_toollib_core: the standard library and the system only. Child processes, text and the client's code page,
#   JSON, SHA-256 and the fingerprint, the issue codes and the accepted losses (docs/server/accept-loss.schema.json),
#   the report's JSON envelope (docs/server/import-report.schema.json), owner-only files, the tools' main and its exit
#   line, the original's numbers (base 253) and packet scramble, and difflib's matcher. The bootstrap preset builds
#   verity-doctor, verity-test and verity-clientdev on it alone, before vcpkg is set up.
# - verity_toollib: the core, and what needs vcpkg's libraries: the source servers' settings (EOSERV's INI; REOSERV's
#   TOML, through toml++).
# Neither uses server or client code, so tools of both sides link them.
find_package(Threads REQUIRED)
add_library(verity_toollib_core STATIC
    src/Child.cpp
    src/Diff.cpp
    src/EoNumber.cpp
    src/EoPacket.cpp
    src/Fingerprint.cpp
    src/Issues.cpp
    src/Json.cpp
    src/OwnerOnlyFile.cpp
    src/Process.cpp
    src/ReportEnvelope.cpp
    src/Sha256.cpp
    src/Terminal.cpp
    src/Text.cpp
    src/TextLines.cpp
    src/ToolMain.cpp)
target_include_directories(verity_toollib_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
# the child process's readers are threads
target_link_libraries(verity_toollib_core PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(verity_toollib_core PRIVATE advapi32)
    # Windows 10, as the server (verity_vcl): MinGW-w64's i686 headers default below Vista and then do not declare the
    # process attribute list ChildProcess hands its pipes through (InitializeProcThreadAttributeList, STARTUPINFOEXW),
    # nor, for the tools built on this library, CompareStringOrdinal, inet_pton or WSAPoll. Hence PUBLIC.
    target_compile_definitions(verity_toollib_core PUBLIC _WIN32_WINNT=0x0A00 WINVER=0x0A00)
endif()
verity_strict_warnings(verity_toollib_core)
verity_semantics(verity_toollib_core)

if(VERITY_TOOLS_BOOTSTRAP)
    return()
endif()

find_package(tomlplusplus CONFIG REQUIRED)

add_library(verity_toollib STATIC
    src/Config.cpp)
target_link_libraries(verity_toollib PUBLIC verity_toollib_core)
target_link_libraries(verity_toollib PRIVATE tomlplusplus::tomlplusplus)
verity_strict_warnings(verity_toollib)
verity_semantics(verity_toollib)

# Reproducible Windows builds: the libraries found above, by a path relative to the build folder
# (cmake/VerityReproducible.cmake).
verity_reproducible_imports()

if(VERITY_BUILD_TESTS)
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    # the child process tests' child
    add_executable(child_echo tests/child_echo.cpp)
    verity_strict_warnings(child_echo)
    add_executable(toollib_tests
        tests/child_test.cpp
        tests/config_test.cpp
        tests/diff_test.cpp
        tests/eonumber_test.cpp
        tests/eopacket_test.cpp
        tests/fingerprint_test.cpp
        tests/issues_test.cpp
        tests/json_test.cpp
        tests/owneronly_test.cpp
        tests/process_test.cpp
        tests/report_test.cpp
        tests/text_test.cpp
        tests/textlines_test.cpp
        tests/toolmain_test.cpp)
    target_link_libraries(toollib_tests PRIVATE verity_toollib GTest::gtest GTest::gtest_main)
    # process_test runs CMake's command mode as its child, child_test runs child_echo
    target_compile_definitions(toollib_tests PRIVATE VERITY_CMAKE_COMMAND="${CMAKE_COMMAND}"
        VERITY_CHILD_ECHO="$<TARGET_FILE:child_echo>")
    add_dependencies(toollib_tests child_echo)
    verity_strict_warnings(toollib_tests)
    verity_semantics(toollib_tests)
    gtest_discover_tests(toollib_tests DISCOVERY_TIMEOUT 60)
endif()
