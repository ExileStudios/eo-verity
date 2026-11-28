# verity-doctor: what building and testing EO Verity needs, and how to get it (Doctor.h). It uses only
# verity_toollib_core, so the bootstrap preset builds it on a machine with nothing but CMake and a compiler.
add_library(verity_doctor STATIC Doctor.cpp)
target_include_directories(verity_doctor PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_doctor PUBLIC verity_toollib_core)
verity_strict_warnings(verity_doctor)
verity_semantics(verity_doctor)

add_executable(verity-doctor main.cpp)
verity_utf8_code_page(verity-doctor)
target_link_libraries(verity-doctor PRIVATE verity_doctor)
verity_strict_warnings(verity-doctor)
verity_semantics(verity-doctor)
verity_bootstrap_output(verity-doctor)
verity_add_icon(verity-doctor "${PROJECT_SOURCE_DIR}/branding/icons/verity-server/verity-server.ico"
    DESCRIPTION "EO Verity doctor")
