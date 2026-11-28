# verity-source-ledger: the ported game units against the archive, by docs/server/adaptations.ledger (Ledger.h).
add_library(verity_ledger STATIC Ledger.cpp)
target_include_directories(verity_ledger PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_ledger PUBLIC verity_toollib)
verity_strict_warnings(verity_ledger)
verity_semantics(verity_ledger)

add_executable(verity-source-ledger main.cpp)
verity_utf8_code_page(verity-source-ledger)
target_link_libraries(verity-source-ledger PRIVATE verity_ledger)
verity_strict_warnings(verity-source-ledger)
verity_semantics(verity-source-ledger)
verity_add_icon(verity-source-ledger "${PROJECT_SOURCE_DIR}/branding/icons/verity-server/verity-server.ico"
    DESCRIPTION "EO Verity source ledger")
