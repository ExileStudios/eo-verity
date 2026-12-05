# eo-verity client. Builds on its own (`cmake -S client -B build/client-...`, through verity-clientdev build).
cmake_minimum_required(VERSION 3.28)
# EO Verity's version: the repository's VERSION file, its one source (the root CMakeLists.txt reads the same file).
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../VERSION" VERITY_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../VERSION")
project(verity_client VERSION ${VERITY_VERSION} LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

include(${CMAKE_CURRENT_LIST_DIR}/cmake/Toolchain.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/SDL3.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/../cmake/VerityIcon.cmake)

option(VERITY_CLIENT_PROBE "Build the toolchain probe" ON)
option(VERITY_CLIENT_TESTS "Build the client unit tests" ON)

# compat/core (the C++Builder runtime stand-ins shared with the server). The top-level build adds it before the
# client; on its own the client adds the in-tree copy, with the shared warning functions.
if(NOT TARGET compat::vcl)
    if(NOT COMMAND verity_legacy_warnings)
        include("${CMAKE_CURRENT_LIST_DIR}/../cmake/VerityWarnings.cmake")
    endif()
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../compat/core" "${CMAKE_CURRENT_BINARY_DIR}/compat_core")
endif()
verity_client_base_options(compat_core)
if(VERITY_TEST_HOOKS)
    # compat's test hooks (compat/TestHooks.h): inert until a test sets one; the client's fixed seed uses them.
    target_compile_definitions(compat_core PRIVATE VERITY_TEST_HOOKS)
endif()

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../platform ${CMAKE_CURRENT_BINARY_DIR}/platform)

# Each game tree's TMainForm.dfm becomes the code that creates the form: verity-clientdev dfm2cpp, the program
# verity-clientdev build passes itself as (tools/client). A configure without it looks for it on PATH.
set(VERITY_CLIENT_TOOL "" CACHE FILEPATH "verity-clientdev, which turns each game tree's TMainForm.dfm into code")
function(verity_form_source tree output)
    if(NOT VERITY_CLIENT_TOOL)
        find_program(VERITY_CLIENT_TOOL_FOUND verity-clientdev)
        if(NOT VERITY_CLIENT_TOOL_FOUND)
            message(FATAL_ERROR "verity-clientdev is needed for ${tree}/TMainForm.dfm: build the client through "
                "verity-clientdev build, or set VERITY_CLIENT_TOOL")
        endif()
        set(VERITY_CLIENT_TOOL "${VERITY_CLIENT_TOOL_FOUND}" CACHE FILEPATH "" FORCE)
    endif()
    get_filename_component(_folder "${output}" DIRECTORY)
    add_custom_command(
        OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${_folder}"
        COMMAND "${VERITY_CLIENT_TOOL}" dfm2cpp "${tree}/TMainForm.dfm" Tmainform.h "${output}"
        DEPENDS "${tree}/TMainForm.dfm" "${VERITY_CLIENT_TOOL}"
        COMMENT "Generating the TMainForm components from ${tree}/TMainForm.dfm"
        VERBATIM)
endfunction()

# The desktop client's programs on Windows are windowed programs, as the original was: no console opens beside them.
# The entry stays main (Entry.cpp), so the linker is told where it starts.
function(verity_desktop_program target)
    if(VERITY_DESKTOP_CLIENT AND WIN32)
        set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE TRUE)
        target_link_options(${target} PRIVATE /ENTRY:mainCRTStartup)
    endif()
endfunction()

# The 0.0.28 game units, as they are in client/game (each change from the archive is in docs/client/ADAPTATIONS.md).
option(VERITY_CLIENT_GAME "Build the game units" ON)
if(VERITY_CLIENT_GAME)
    file(GLOB VERITY_GAME_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/game/*.cpp")
    set(VERITY_FORM_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/generated/TMainForm_dfm.cpp")
    verity_form_source("${CMAKE_CURRENT_LIST_DIR}/game" "${VERITY_FORM_SOURCE}")
    # client/adapt: what the port adds on top of the game units (each use from a game unit is a recorded hunk).
    file(GLOB VERITY_ADAPT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/adapt/*.cpp")
    add_library(verity_game STATIC ${VERITY_GAME_SOURCES} ${VERITY_ADAPT_SOURCES} "${VERITY_FORM_SOURCE}")
    target_include_directories(verity_game PUBLIC "${CMAKE_CURRENT_LIST_DIR}/game" "${CMAKE_CURRENT_LIST_DIR}/adapt")
    target_link_libraries(verity_game PUBLIC verity_platform_legacy_headers PRIVATE compat::vcl verity_platform_net verity_platform_host)
    verity_client_legacy_options(verity_game)
    # fprintf/fclose on the null stream a failed fopen leaves (FFileLog, the chat log) as BCB5's RTL took it: the
    # prelude maps them to compat/Stdio.h, which raises EAccessViolation into the caller's catch (A-STDIO).
    target_compile_definitions(verity_game PRIVATE VERITY_LEGACY_STDIO)
    # PacketProcessor's handler is one function of several thousand lines. With ASan's stack checks (each of its
    # many AnsiString temporaries poisoned and unpoisoned) it compiles to over 20 MB of wasm, past the 7.6 MB a
    # browser accepts per function; this unit keeps ASan's heap and global checks and UBSan, without stack checks.
    if(EMSCRIPTEN AND "address" IN_LIST VERITY_SANITIZE)
        set_source_files_properties(game/Packetproces.cpp PROPERTIES COMPILE_FLAGS
            "-fno-sanitize-address-use-after-scope -mllvm -asan-stack=0")
    endif()

    # The client program: the game units on the platform layer.
    add_executable(verity_client $<TARGET_OBJECTS:verity_platform_entry>)
    target_link_libraries(verity_client PRIVATE verity_game verity_platform_legacy verity_platform_sdl)
    verity_client_target_options(verity_client)
    verity_add_icon(verity_client "${CMAKE_CURRENT_LIST_DIR}/../branding/icons/verity-client/verity-client.ico"
        DESCRIPTION "Endless Online 0.0.28 (EO Verity client)")
    verity_desktop_program(verity_client)
    if(EMSCRIPTEN)
        # What the page reads from the game in every browser build (client/web_hooks): the text boxes, for the phone
        # keyboard (verity-touch.js), and whether the own character sits, for the Sit control (verity-controls.js); and
        # a frame drawn after each click, which a finger with no hover needs (ClickRedraw.cpp); and the settings the
        # player changes in game, which the browser keeps (GameSettings.cpp, verity-game-settings.js).
        # Objects of the program itself, so their hooks register although nothing calls into them.
        add_library(verity_web_hooks OBJECT "${CMAKE_CURRENT_LIST_DIR}/web_hooks/EditFocus.cpp"
            "${CMAKE_CURRENT_LIST_DIR}/web_hooks/SitState.cpp" "${CMAKE_CURRENT_LIST_DIR}/web_hooks/ClickRedraw.cpp"
            "${CMAKE_CURRENT_LIST_DIR}/web_hooks/GameSettings.cpp")
        target_link_libraries(verity_web_hooks PRIVATE verity_game compat::vcl)
        verity_client_legacy_options(verity_web_hooks)
        target_sources(verity_client PRIVATE $<TARGET_OBJECTS:verity_web_hooks>)
    endif()
    if(EMSCRIPTEN AND VERITY_TEST_HOOKS)
        # The game state the e2e tests read (client/test_hooks): an object of the program itself, so its hook
        # registers although nothing calls into it.
        add_library(verity_test_world OBJECT "${CMAKE_CURRENT_LIST_DIR}/test_hooks/TestWorld.cpp")
        target_link_libraries(verity_test_world PRIVATE verity_game compat::vcl)
        verity_client_legacy_options(verity_test_world)
        target_compile_definitions(verity_test_world PRIVATE VERITY_TEST_HOOKS)
        target_sources(verity_client PRIVATE $<TARGET_OBJECTS:verity_test_world>)
    endif()
    if(EMSCRIPTEN)
        # The page (client/web) starts main itself after the click to start and the data download.
        set_target_properties(verity_client PROPERTIES SUFFIX ".js")
        target_link_options(verity_client PRIVATE -sENVIRONMENT=web -sFORCE_FILESYSTEM=1 -lidbfs.js
            -sINVOKE_RUN=0 -sEXPORTED_RUNTIME_METHODS=FS,IDBFS,callMain -sMAXIMUM_MEMORY=4GB)
        # The page files, and the build id a reconnect checks (cmake/BuildId.cmake), on every build: a change to a
        # page file alone relinks nothing, and must still reach the build folder and its id.
        set(_verity_page_copies "")
        foreach(_verity_page index.html verity-loader.js verity-present.js verity-touch.js verity-controls.js
                verity-site.js verity-settings.js verity-game-settings.js verity-update.js verity-sw.js verity-site.json
                verity.webmanifest)
            list(APPEND _verity_page_copies COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_LIST_DIR}/web/${_verity_page}" "$<TARGET_FILE_DIR:verity_client>/${_verity_page}")
        endforeach()
        # The page's icons (branding/README.md).
        list(APPEND _verity_page_copies COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CMAKE_CURRENT_LIST_DIR}/web/icons" "$<TARGET_FILE_DIR:verity_client>/icons")
        add_custom_target(verity_client_page ALL
            ${_verity_page_copies}
            COMMAND ${CMAKE_COMMAND} "-DDIR=$<TARGET_FILE_DIR:verity_client>" "-DVERSION=${VERITY_VERSION}"
                "-DFILES=verity_client.wasm,verity_client.js,index.html,verity-loader.js,verity-present.js,verity-touch.js,verity-controls.js,verity-site.js,verity-settings.js,verity-game-settings.js,verity-update.js"
                -P "${CMAKE_CURRENT_LIST_DIR}/cmake/BuildId.cmake"
            VERBATIM)
        add_dependencies(verity_client_page verity_client)
        # The page's build flags (VERITY_TEST_HOOKS, platform/CMakeLists.txt), read before the page's scripts.
        if(VERITY_TEST_HOOKS)
            set(_verity_test_hooks true)
        else()
            set(_verity_test_hooks false)
        endif()
        file(GENERATE OUTPUT "$<TARGET_FILE_DIR:verity_client>/verity-build.js"
            CONTENT "self.verityTestHooks = ${_verity_test_hooks};\n")
    endif()
endif()

# The 0.3.29K game units (client/game-0.3.29k), on the same platform layer and client/adapt:
# verity_client-0.3.29k beside verity_client. The 0.0.28 targets above are unchanged.
option(VERITY_CLIENT_GAME_0329K "Build the 0.3.29K game units" OFF)
if(VERITY_CLIENT_GAME_0329K)
    set(_verity_tree "${CMAKE_CURRENT_LIST_DIR}/game-0.3.29k")
    file(GLOB VERITY_GAME_0329K_SOURCES CONFIGURE_DEPENDS "${_verity_tree}/*.cpp")
    set(VERITY_FORM_0329K_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/generated-0.3.29k/TMainForm_dfm.cpp")
    verity_form_source("${_verity_tree}" "${VERITY_FORM_0329K_SOURCE}")
    file(GLOB VERITY_ADAPT_0329K_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/adapt/*.cpp")
    # platform/src/legacy-0.3: what the 0.3 units use of Win32 beyond the 0.0.28 client's (verity_legacy_03.h).
    add_library(verity_game_0329k STATIC ${VERITY_GAME_0329K_SOURCES} ${VERITY_ADAPT_0329K_SOURCES}
        "${VERITY_FORM_0329K_SOURCE}" "${CMAKE_CURRENT_LIST_DIR}/../platform/src/legacy-0.3/Legacy03.cpp")
    # platform/legacy-0.3: the TDx 1.70 and Win32 header names the 0.3 units include, forwarding to the stand-ins.
    target_include_directories(verity_game_0329k PUBLIC "${_verity_tree}" "${CMAKE_CURRENT_LIST_DIR}/adapt"
        "${CMAKE_CURRENT_LIST_DIR}/../platform/legacy-0.3")
    target_link_libraries(verity_game_0329k PUBLIC verity_platform_legacy_headers
        PRIVATE compat::vcl verity_platform_net verity_platform_host)
    verity_client_legacy_options(verity_game_0329k)
    # The tree's define and prelude are public: a test that includes the 0.3 units' headers compiles them as they do.
    target_compile_definitions(verity_game_0329k PRIVATE VERITY_LEGACY_STDIO PUBLIC VERITY_GAME_0329K)
    # A non-void function that falls off its end is a trap in clang's code (ADAPTATIONS.md A024): none may be left.
    if(MSVC)
        target_compile_options(verity_game_0329k PRIVATE "/clang:-Werror=return-type")
    else()
        target_compile_options(verity_game_0329k PRIVATE -Werror=return-type)
    endif()
    set(_verity_prelude_03 "${CMAKE_CURRENT_LIST_DIR}/../platform/legacy-0.3/verity_legacy_03.h")
    if(MSVC)
        target_compile_options(verity_game_0329k PUBLIC "/FI${_verity_prelude_03}")
    else()
        target_compile_options(verity_game_0329k PUBLIC "SHELL:-include ${_verity_prelude_03}")
    endif()
    if(EMSCRIPTEN AND "address" IN_LIST VERITY_SANITIZE)
        set_source_files_properties("${_verity_tree}/Packetproces.cpp" PROPERTIES COMPILE_FLAGS
            "-fno-sanitize-address-use-after-scope -mllvm -asan-stack=0")
    endif()
    add_executable(verity_client_0329k $<TARGET_OBJECTS:verity_platform_entry>)
    set_target_properties(verity_client_0329k PROPERTIES OUTPUT_NAME "verity_client-0.3.29k")
    target_link_libraries(verity_client_0329k PRIVATE verity_game_0329k verity_platform_legacy verity_platform_sdl)
    verity_client_target_options(verity_client_0329k)
    verity_add_icon(verity_client_0329k "${CMAKE_CURRENT_LIST_DIR}/../branding/icons/verity-client/verity-client.ico"
        DESCRIPTION "Endless Online 0.3.29K (EO Verity client)")
    verity_desktop_program(verity_client_0329k)
    if(EMSCRIPTEN)
        # The same hooks as 0.0.28's (client/web_hooks: the phone keyboard follows the game's boxes, the Sit control
        # follows the sitting, a click draws its result, the browser keeps the player's settings), compiled against K's
        # units, whose Edit, box ids and sit state are 0.0.28's (GameSettings.cpp lists K's own settings).
        add_library(verity_web_hooks_0329k OBJECT "${CMAKE_CURRENT_LIST_DIR}/web_hooks/EditFocus.cpp"
            "${CMAKE_CURRENT_LIST_DIR}/web_hooks/SitState.cpp" "${CMAKE_CURRENT_LIST_DIR}/web_hooks/ClickRedraw.cpp"
            "${CMAKE_CURRENT_LIST_DIR}/web_hooks/GameSettings.cpp")
        target_link_libraries(verity_web_hooks_0329k PRIVATE verity_game_0329k compat::vcl)
        verity_client_legacy_options(verity_web_hooks_0329k)
        target_sources(verity_client_0329k PRIVATE $<TARGET_OBJECTS:verity_web_hooks_0329k>)
    endif()
    if(EMSCRIPTEN AND VERITY_TEST_HOOKS)
        # The same game-state hook as 0.0.28's (client/test_hooks), compiled against K's units, and the draw trace
        # (DrawTrace.cpp: what each Modern frame drew, for tests/e2e/lib/jitter.mjs).
        add_library(verity_test_world_0329k OBJECT "${CMAKE_CURRENT_LIST_DIR}/test_hooks/TestWorld.cpp"
            "${CMAKE_CURRENT_LIST_DIR}/test_hooks/DrawTrace.cpp")
        target_link_libraries(verity_test_world_0329k PRIVATE verity_game_0329k compat::vcl)
        verity_client_legacy_options(verity_test_world_0329k)
        target_compile_definitions(verity_test_world_0329k PRIVATE VERITY_TEST_HOOKS)
        target_sources(verity_client_0329k PRIVATE $<TARGET_OBJECTS:verity_test_world_0329k>)
    endif()
    if(EMSCRIPTEN)
        set_target_properties(verity_client_0329k PROPERTIES SUFFIX ".js")
        # A build of both trees (verity-test's --client both) gives 0.3.29K's page its own folder: in 0.0.28's, the
        # two pages would write one verity-build.js (CMake refuses it), verity-site.json and verity-version.json.
        if(VERITY_CLIENT_GAME)
            set_target_properties(verity_client_0329k PROPERTIES RUNTIME_OUTPUT_DIRECTORY
                "${CMAKE_CURRENT_BINARY_DIR}/0.3.29k")
        endif()
        target_link_options(verity_client_0329k PRIVATE -sENVIRONMENT=web -sFORCE_FILESYSTEM=1 -lidbfs.js
            -sINVOKE_RUN=0 -sEXPORTED_RUNTIME_METHODS=FS,IDBFS,callMain -sMAXIMUM_MEMORY=4GB)
        # The same page as 0.0.28's, with the 0.3.29K preset's site file (client.version 0.3.29k: the page loads
        # verity_client-0.3.29k.js), and its build id.
        set(_verity_page_copies_03 "")
        foreach(_verity_page index.html verity-loader.js verity-present.js verity-touch.js verity-controls.js
                verity-site.js verity-settings.js verity-game-settings.js verity-update.js verity-sw.js
                verity.webmanifest)
            list(APPEND _verity_page_copies_03 COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_LIST_DIR}/web/${_verity_page}" "$<TARGET_FILE_DIR:verity_client_0329k>/${_verity_page}")
        endforeach()
        list(APPEND _verity_page_copies_03 COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CMAKE_CURRENT_LIST_DIR}/web/icons" "$<TARGET_FILE_DIR:verity_client_0329k>/icons")
        add_custom_target(verity_client_0329k_page ALL
            ${_verity_page_copies_03}
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_LIST_DIR}/../presets/0.3.29k/verity-site.json"
                "$<TARGET_FILE_DIR:verity_client_0329k>/verity-site.json"
            COMMAND ${CMAKE_COMMAND} "-DDIR=$<TARGET_FILE_DIR:verity_client_0329k>" "-DVERSION=${VERITY_VERSION}"
                "-DFILES=verity_client-0.3.29k.wasm,verity_client-0.3.29k.js,index.html,verity-loader.js,verity-present.js,verity-touch.js,verity-controls.js,verity-site.js,verity-settings.js,verity-game-settings.js,verity-update.js"
                -P "${CMAKE_CURRENT_LIST_DIR}/cmake/BuildId.cmake"
            VERBATIM)
        add_dependencies(verity_client_0329k_page verity_client_0329k)
        if(VERITY_TEST_HOOKS)
            set(_verity_test_hooks_03 true)
        else()
            set(_verity_test_hooks_03 false)
        endif()
        file(GENERATE OUTPUT "$<TARGET_FILE_DIR:verity_client_0329k>/verity-build.js"
            CONTENT "self.verityTestHooks = ${_verity_test_hooks_03};\n")
    endif()
endif()

# Asset step: the client's fonts taken from GDI on this machine (SEMANTICS.md #18). Windows only; never shipped.
if(WIN32 AND NOT EMSCRIPTEN)
    add_executable(verity_fontgen tools/fontgen/FontGen.cpp)
    target_link_libraries(verity_fontgen PRIVATE gdi32)
    verity_client_target_options(verity_fontgen)
endif()

if(VERITY_CLIENT_TESTS)
    include(${CMAKE_CURRENT_LIST_DIR}/cmake/Testing.cmake)
    add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../tests/client ${CMAKE_CURRENT_BINARY_DIR}/tests)
endif()

if(VERITY_CLIENT_PROBE)
    add_executable(probe probe/hello.cpp)
    target_link_libraries(probe PRIVATE verity_sdl3)
    verity_client_target_options(probe)
    if(EMSCRIPTEN)
        set_target_properties(probe PROPERTIES SUFFIX ".js")
        target_link_options(probe PRIVATE -sENVIRONMENT=web)
        configure_file(probe/probe.html ${CMAKE_CURRENT_BINARY_DIR}/probe.html COPYONLY)
    endif()
endif()
