# verity-clientdev: the client's developer program (main.cpp): its build, its gate, the evaluation-order audit and the
# form generator the client's CMake runs (dfm2cpp). Like verity-test, which runs its build, it uses only
# verity_toollib_core, so the bootstrap preset builds it.
add_library(verity_clientdev STATIC
    Arguments.cpp
    ClientBuild.cpp
    ClientGate.cpp
    Dfm.cpp
    EvalOrder.cpp
    Latin1.cpp)
target_include_directories(verity_clientdev PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_clientdev PUBLIC verity_toollib_core)
verity_strict_warnings(verity_clientdev)
verity_semantics(verity_clientdev)

add_executable(verity-clientdev main.cpp)
verity_utf8_code_page(verity-clientdev)
target_link_libraries(verity-clientdev PRIVATE verity_clientdev)
verity_strict_warnings(verity-clientdev)
verity_semantics(verity-clientdev)
verity_bootstrap_output(verity-clientdev)
verity_add_icon(verity-clientdev "${PROJECT_SOURCE_DIR}/branding/icons/verity-client/verity-client.ico"
    DESCRIPTION "EO Verity client developer tools")
