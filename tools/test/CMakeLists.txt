# verity-test: the developer suite, both halves with one summary (Suite.h). Like verity-doctor, whose checks its
# preflight runs, it uses only verity_toollib_core, so the bootstrap preset builds it.
add_library(verity_suite STATIC Suite.cpp ServerHalf.cpp ClientHalf.cpp)
target_include_directories(verity_suite PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_suite PUBLIC verity_doctor)
# the client half builds the client's tests with verity-clientdev build
target_compile_definitions(verity_suite PRIVATE VERITY_CLIENTDEV_PROGRAM="$<TARGET_FILE:verity-clientdev>")
add_dependencies(verity_suite verity-clientdev)
verity_strict_warnings(verity_suite)
verity_semantics(verity_suite)

add_executable(verity-test main.cpp)
verity_utf8_code_page(verity-test)
target_link_libraries(verity-test PRIVATE verity_suite)
verity_strict_warnings(verity-test)
verity_semantics(verity-test)
verity_bootstrap_output(verity-test)
verity_add_icon(verity-test "${PROJECT_SOURCE_DIR}/branding/icons/verity-server/verity-server.ico"
    DESCRIPTION "EO Verity developer suite")
