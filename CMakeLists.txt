cmake_minimum_required(VERSION 3.25)

# EO Verity's version: the VERSION file is its one source (the server's banner and --version, the page's
# verity-version.json, the release packages: tools/release).
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" VERITY_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(verity_cpp
    VERSION ${VERITY_VERSION}
    DESCRIPTION "Endless Online 0.0.28 server and client for modern toolchains"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(VerityWarnings)
include(VeritySanitizers)
include(VerityReproducible)
include(VerityIcon)
include(VerityUtf8)

# 32-bit x86 gcc (the windows-mingw-gcc presets) does double arithmetic on the x87 by default, in 80 bits, rounding
# to double only when a value leaves a register: results then differ from every other build (MSVC's and clang's x86
# and x64 code use SSE2), as regenerating the committed branding SVGs showed. SSE2 rounds each operation to double.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_SIZEOF_VOID_P EQUAL 4 AND
   CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86|X86|i.86|AMD64|x86_64)$")
    add_compile_options(-msse2 -mfpmath=sse)
endif()

# The server does not build for the browser.
if(EMSCRIPTEN)
    set(_verity_server_default OFF)
else()
    set(_verity_server_default ON)
endif()
option(VERITY_BUILD_SERVER "Build the 0.0.28 game server" ${_verity_server_default})
# The host tools (tools/): the shared tools library and the programs built on it. They run on the build machine, so
# a browser build has none; build them from a host preset.
option(VERITY_BUILD_TOOLS "Build the host tools and their shared library (tools/)" ${_verity_server_default})
option(VERITY_BUILD_CLIENT "Build the 0.0.28 game client" OFF)
option(VERITY_BUILD_TESTS "Build the unit and integration tests" ON)
option(VERITY_WITH_MYSQL "Build the MariaDB/MySQL database backend (vcpkg feature mysql)" OFF)
option(VERITY_WITH_TLS "Build wss:// support for the WebSocket listener (vcpkg feature tls)" OFF)
if(EMSCRIPTEN AND VERITY_BUILD_SERVER)
    message(FATAL_ERROR "VERITY_BUILD_SERVER is not supported under Emscripten")
endif()
# Lockstep replay hooks (compat/core/include/compat/TestHooks.h, server/src/app/TestHooks.h): a manual game timer,
# seeds and socket ids taken from an oracle trace, held database results, test.* console commands. For the
# *-hooks presets only; a normal build has none of them.
option(VERITY_TEST_HOOKS "Build the lockstep replay test hooks (never for a server that players use)" OFF)
if(VERITY_TEST_HOOKS)
    add_compile_definitions(VERITY_TEST_HOOKS=1)
endif()

# The MSVC STL ends a failed check (a checked iterator, a bounds check) in a trap: __fastfail under cl, ud2 under
# clang-cl, which the fault translator (server/src/app/Seh.h) would turn into an exception the game catches and runs
# on from. abort() instead: the process logs and exits with code 3, under both compilers (no dialog: Seh.h).
if(MSVC)
    add_compile_definitions(_MSVC_STL_USE_ABORT_AS_DOOM_FUNCTION)
endif()

if(VERITY_BUILD_TESTS)
    enable_testing()
    # The page's icons and web app manifest, and the programs' Windows icons (branding/README.md).
    add_test(NAME branding_assets COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/branding/check_branding.cmake")
endif()

# The bootstrap preset: verity-doctor and verity-test alone, on the standard library (tools/lib's core), so a fresh
# clone builds them with nothing but CMake and a compiler and they then say what else it needs.
option(VERITY_TOOLS_BOOTSTRAP "Build only verity-doctor and verity-test (the bootstrap preset)" OFF)
if(VERITY_TOOLS_BOOTSTRAP)
    add_subdirectory(tools)
    return()
endif()

add_subdirectory(compat/core)

# before server/ and client/, whose tools link verity_toollib
if(VERITY_BUILD_TOOLS)
    add_subdirectory(tools)
    # verity-worldtool, the world tool the server packages ship (docs/server/EOSERV_IMPORT.md), and its tests.
    add_subdirectory(server/src/tools/world)
    # verity-assets, verity-soundfont and verity-egfpatch: the asset step the tools packages ship, and its tests.
    add_subdirectory(client/tools/assets)
    # the world fixtures (verity-worldfixture; verity-flow's migration sandbox writes its worlds with them), and the
    # world tool's tests
    add_subdirectory(tests/tools/cpp)
    if(VERITY_BUILD_TESTS)
        # the fresh-agent migration test's harness, on the world and asset tools above
        add_subdirectory(tests/migration)
    endif()
elseif(VERITY_BUILD_SERVER)
    message(FATAL_ERROR "VERITY_BUILD_SERVER needs VERITY_BUILD_TOOLS: verity-dbtool links verity_toollib")
endif()

if(VERITY_BUILD_SERVER)
    add_subdirectory(server)
    # The programs' Windows icons (branding/icons, cmake/VerityIcon.cmake).
    verity_add_icon(verity-server "${CMAKE_CURRENT_SOURCE_DIR}/branding/icons/verity-server/verity-server.ico"
        DESCRIPTION "EO Verity game server")
    verity_add_icon(verity-dbtool "${CMAKE_CURRENT_SOURCE_DIR}/branding/icons/verity-dbtool/verity-dbtool.ico"
        DESCRIPTION "EO Verity database tool")
    if(VERITY_BUILD_TESTS)
        add_subdirectory(tests/server)
    endif()
endif()

# client/ adds platform/ and tests/client itself.
if(VERITY_BUILD_CLIENT)
    add_subdirectory(client)
endif()

# The clang-cl ASan build: its runtime beside every program (cmake/VeritySanitizers.cmake).
verity_copy_asan_runtime()
