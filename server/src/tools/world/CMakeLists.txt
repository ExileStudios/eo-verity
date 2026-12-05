# verity-worldtool's code (docs/server/EOSERV_IMPORT.md): the world's files as the original reads them, in a
# library the tests link too.
add_library(verity_world STATIC
    Files.cpp
    Pubs.cpp
    ServerPubs.cpp
    Report.cpp
    EoservSettings.cpp
    Eoserv.cpp
    Eqf.cpp
    Quests.cpp
    ReoservJson.cpp
    Reoserv.cpp
    Ron.cpp
    Arenas.cpp
    ImportRun.cpp
    Cli.cpp
    # The server's arena file (A-ARENAS), which the import writes: its format and the built-in set, built in here
    # too, since the tools build without the server.
    "${PROJECT_SOURCE_DIR}/server/src/arenas/ArenaFile.cpp"
    "${PROJECT_SOURCE_DIR}/server/src/arenas/BuiltIn.cpp")
target_include_directories(verity_world PUBLIC "${PROJECT_SOURCE_DIR}/server/src")
target_link_libraries(verity_world PUBLIC verity_toollib)
verity_strict_warnings(verity_world)
verity_semantics(verity_world)

# The program: the tools packages and both server packages ship it (tools/release).
add_executable(verity-worldtool main.cpp)
target_link_libraries(verity-worldtool PRIVATE verity_world)
if(WIN32)
    target_link_libraries(verity-worldtool PRIVATE shell32) # CommandLineToArgvW: the arguments as UTF-8
endif()
target_compile_definitions(verity-worldtool PRIVATE VERITY_VERSION="${VERITY_VERSION}")
verity_strict_warnings(verity-worldtool)
verity_semantics(verity-worldtool)
verity_add_icon(verity-worldtool "${PROJECT_SOURCE_DIR}/branding/icons/verity-worldtool/verity-worldtool.ico"
    DESCRIPTION "EO Verity world tool")
