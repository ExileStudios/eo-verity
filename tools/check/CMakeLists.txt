# verity-check: the gate every commit passes (Check.h, docs/server/BUILD.md "The check gate").
add_library(verity_check STATIC Check.cpp)
target_include_directories(verity_check PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_check PUBLIC verity_toollib verity_ledger)
verity_strict_warnings(verity_check)
verity_semantics(verity_check)

add_executable(verity-check main.cpp)
verity_utf8_code_page(verity-check)
target_link_libraries(verity-check PRIVATE verity_check)
verity_strict_warnings(verity-check)
verity_semantics(verity-check)
verity_add_icon(verity-check "${PROJECT_SOURCE_DIR}/branding/icons/verity-server/verity-server.ico"
    DESCRIPTION "EO Verity gate")
