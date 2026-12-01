# verity-branding: the branding folder's generated files: every SVG of the identity, the release-notes headers, the
# screenshot frame's pages and the programs' .ico files (Artwork.h, Face.h, Frame.h, Png.h). The standard library only.
add_library(verity_branding STATIC Number.cpp Geometry.cpp Sfnt.cpp Face.cpp InterOutlines.cpp Artwork.cpp Png.cpp
    Frame.cpp)
target_include_directories(verity_branding PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(verity_branding PUBLIC verity_toollib_core)
verity_strict_warnings(verity_branding)
verity_semantics(verity_branding)

add_executable(verity-branding main.cpp)
target_link_libraries(verity-branding PRIVATE verity_branding)
if(WIN32)
    target_link_libraries(verity-branding PRIVATE shell32) # CommandLineToArgvW: the arguments as UTF-8
endif()
verity_strict_warnings(verity-branding)
verity_semantics(verity-branding)
verity_add_icon(verity-branding "${PROJECT_SOURCE_DIR}/branding/icons/verity-server/verity-server.ico"
    DESCRIPTION "EO Verity branding files")
