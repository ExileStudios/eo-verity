# verity-release: the release packages, the free fonts they carry and the fonts' comparison (Release.h, Fonts.h,
# FontCompare.h). The archives are zlib's; the font sources' xz is liblzma's.
find_package(ZLIB REQUIRED)
find_package(LibLZMA REQUIRED)

add_library(verity_release STATIC Archive.cpp Release.cpp Fonts.cpp FontCompare.cpp)
target_include_directories(verity_release PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_release PUBLIC verity_toollib PRIVATE ZLIB::ZLIB LibLZMA::LibLZMA)
# the client's page and fonts are built by verity-clientdev build
target_compile_definitions(verity_release PRIVATE VERITY_CLIENTDEV_PROGRAM="$<TARGET_FILE:verity-clientdev>")
add_dependencies(verity_release verity-clientdev)
verity_strict_warnings(verity_release)
verity_semantics(verity_release)

add_executable(verity-release main.cpp)
verity_utf8_code_page(verity-release)
target_link_libraries(verity-release PRIVATE verity_release)
verity_strict_warnings(verity-release)
verity_semantics(verity-release)
verity_add_icon(verity-release "${PROJECT_SOURCE_DIR}/branding/icons/verity-server/verity-server.ico"
    DESCRIPTION "EO Verity release packager")
