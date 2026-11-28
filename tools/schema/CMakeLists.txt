# verity-gen-schema: server/sql/schema.sqlite.sql and schema.mysql.sql from the author's install script (Schema.h).
add_library(verity_gen_schema STATIC Schema.cpp)
target_include_directories(verity_gen_schema PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_gen_schema PUBLIC verity_toollib)
verity_strict_warnings(verity_gen_schema)
verity_semantics(verity_gen_schema)

add_executable(verity-gen-schema main.cpp)
verity_utf8_code_page(verity-gen-schema)
target_link_libraries(verity-gen-schema PRIVATE verity_gen_schema)
verity_strict_warnings(verity-gen-schema)
verity_semantics(verity-gen-schema)
verity_add_icon(verity-gen-schema "${PROJECT_SOURCE_DIR}/branding/icons/verity-server/verity-server.ico"
    DESCRIPTION "EO Verity schema generator")
