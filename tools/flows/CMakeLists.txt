# The live flows verity-check runs against a built server with --root: verity_flowlib, a minimal 0.0.28 client
# (EoClient.h) over TCP and WebSocket and the sockets under it (Net.h), the server under test (Server.h), what the
# flows share (Flow.h, Sqlite.h) and the import tests' source databases (ImportSource.h, drawn from SeededRandom.h);
# and verity-flow, one subcommand per flow.
find_package(unofficial-sqlite3 CONFIG REQUIRED)

add_library(verity_flowlib STATIC EoClient.cpp Net.cpp Server.cpp Flow.cpp Sqlite.cpp SeededRandom.cpp
    ImportSource.cpp AccountFlow.cpp Play.cpp DbtoolFlow.cpp FolderFlow.cpp ProxyFlow.cpp
    ResumeFlow.cpp Walk.cpp WalkFlow.cpp SqlFlow.cpp V03Flow.cpp FuzzFlow.cpp PacketTests.cpp ListenersFlow.cpp
    ReplayFlow.cpp)
target_include_directories(verity_flowlib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_flowlib PUBLIC verity_toollib PRIVATE unofficial::sqlite3::sqlite3)
if(WIN32)
    target_link_libraries(verity_flowlib PRIVATE ws2_32)
endif()
verity_strict_warnings(verity_flowlib)
verity_semantics(verity_flowlib)

# The fresh-agent migration test (Migration.h): its sandbox unpacks release packages with verity_release's zip reader.
add_library(verity_migration STATIC MigrationSandbox.cpp MigrationAccept.cpp MigrationScripted.cpp)
target_include_directories(verity_migration PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
# its worlds are the world tool's fixtures (tests/tools/cpp/world_fixture.h)
target_link_libraries(verity_migration PUBLIC verity_flowlib PRIVATE verity_release verity_world_fixture)
verity_strict_warnings(verity_migration)
verity_semantics(verity_migration)

add_executable(verity-flow main.cpp)
verity_utf8_code_page(verity-flow)
target_link_libraries(verity-flow PRIVATE verity_flowlib verity_migration)
verity_strict_warnings(verity-flow)
verity_semantics(verity-flow)
verity_add_icon(verity-flow "${PROJECT_SOURCE_DIR}/branding/icons/verity-server/verity-server.ico"
    DESCRIPTION "EO Verity live flows")
