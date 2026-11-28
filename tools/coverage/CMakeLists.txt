# verity-replay-coverage: the FEATURES.md rows matched lockstep replays drive, into features_status.tsv
# (ReplayCoverage.h).
add_library(verity_replay_coverage STATIC ReplayCoverage.cpp)
target_include_directories(verity_replay_coverage PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_replay_coverage PUBLIC verity_toollib)
verity_strict_warnings(verity_replay_coverage)
verity_semantics(verity_replay_coverage)

add_executable(verity-replay-coverage main.cpp)
verity_utf8_code_page(verity-replay-coverage)
target_link_libraries(verity-replay-coverage PRIVATE verity_replay_coverage)
verity_strict_warnings(verity-replay-coverage)
verity_semantics(verity-replay-coverage)
verity_add_icon(verity-replay-coverage "${PROJECT_SOURCE_DIR}/branding/icons/verity-server/verity-server.ico"
    DESCRIPTION "EO Verity replay coverage")
