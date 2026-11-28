# verity-inventory: the inventory of the original GameServer source, and the documents made from it (Inventory.h).
add_library(verity_inventory STATIC Inventory.cpp)
target_include_directories(verity_inventory PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_inventory PUBLIC verity_toollib)
verity_strict_warnings(verity_inventory)
verity_semantics(verity_inventory)

add_executable(verity-inventory main.cpp)
verity_utf8_code_page(verity-inventory)
target_link_libraries(verity-inventory PRIVATE verity_inventory)
verity_strict_warnings(verity-inventory)
verity_semantics(verity-inventory)
verity_add_icon(verity-inventory "${PROJECT_SOURCE_DIR}/branding/icons/verity-server/verity-server.ico"
    DESCRIPTION "EO Verity source inventory")
