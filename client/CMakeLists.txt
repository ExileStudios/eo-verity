# eo-verity client. Builds on its own (`cmake -S client -B build/client-...`) until the coordinator's top-level
# CMakeLists.txt adds it with add_subdirectory.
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

# The game's TMainForm.dfm (client/game) becomes the code that creates the form: verity-clientdev dfm2cpp, the program
# verity-clientdev build passes itself as (tools/client). A configure without it looks for it on PATH.
set(VERITY_CLIENT_TOOL "" CACHE FILEPATH "verity-clientdev, which turns TMainForm.dfm into code")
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
    if(EMSCRIPTEN)
        # What the page reads from the game in every browser build (client/web_hooks): the text boxes, for the phone
        # keyboard (verity-touch.js), and whether the own character sits, for the Sit control (verity-controls.js); and
        # a frame drawn after each click, which a finger with no hover needs (ClickRedraw.cpp).
        # Objects of the program itself, so their hooks register although nothing calls into them.
        add_library(verity_web_hooks OBJECT "${CMAKE_CURRENT_LIST_DIR}/web_hooks/EditFocus.cpp"
            "${CMAKE_CURRENT_LIST_DIR}/web_hooks/SitState.cpp" "${CMAKE_CURRENT_LIST_DIR}/web_hooks/ClickRedraw.cpp")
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
                verity-site.js verity-settings.js verity-sw.js verity-site.json verity.webmanifest)
            list(APPEND _verity_page_copies COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_LIST_DIR}/web/${_verity_page}" "$<TARGET_FILE_DIR:verity_client>/${_verity_page}")
        endforeach()
        # The page's icons (branding/README.md).
        list(APPEND _verity_page_copies COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CMAKE_CURRENT_LIST_DIR}/web/icons" "$<TARGET_FILE_DIR:verity_client>/icons")
        add_custom_target(verity_client_page ALL
            ${_verity_page_copies}
            COMMAND ${CMAKE_COMMAND} "-DDIR=$<TARGET_FILE_DIR:verity_client>" "-DVERSION=${VERITY_VERSION}"
                "-DFILES=verity_client.wasm,verity_client.js,index.html,verity-loader.js,verity-present.js,verity-touch.js,verity-controls.js,verity-site.js,verity-settings.js"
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
