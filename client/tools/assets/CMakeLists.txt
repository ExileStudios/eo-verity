# The asset tools the tools packages ship (tools/release): verity-assets, the asset step; verity-soundfont, its music
# bank; verity-egfpatch, its 0.3 graphics updates. Their code is one library the tests link too.
find_package(ZLIB REQUIRED)
find_package(unofficial-brotli CONFIG REQUIRED)

# The music bank's pins: client/tools/soundfont-pins.json is their one source, built into the programs.
set(_pins_file "${PROJECT_SOURCE_DIR}/client/tools/soundfont-pins.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_pins_file}")
file(READ "${_pins_file}" _pins)
string(JSON _commit GET "${_pins}" commit)
set(_pin_definitions "VERITY_MUSIC_COMMIT=\"${_commit}\"")
foreach(_part bank licence)
    string(TOUPPER "${_part}" _upper)
    foreach(_key name url sha256)
        string(JSON _value GET "${_pins}" ${_part} ${_key})
        string(TOUPPER "${_key}" _key_upper)
        list(APPEND _pin_definitions "VERITY_MUSIC_${_upper}_${_key_upper}=\"${_value}\"")
    endforeach()
endforeach()

add_library(verity_assets STATIC Files.cpp Compress.cpp Egf.cpp Skin.cpp SkinArt.cpp SkinGlyphs.cpp SkinIcons.cpp
            SkinKit.cpp SkinKitTypes.cpp SkinTokens.cpp SkinSpec.cpp SoundFont.cpp Assets.cpp Cli.cpp)
target_include_directories(verity_assets PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
# verity/net/OfficialHost.h, header only: the client's rule for the official servers, shared with --site-server
target_include_directories(verity_assets PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../../platform/include")
target_link_libraries(verity_assets PUBLIC verity_toollib PRIVATE ZLIB::ZLIB unofficial::brotli::brotlienc
    unofficial::brotli::brotlidec)
target_compile_definitions(verity_assets PRIVATE ${_pin_definitions})
if(WIN32)
    target_link_libraries(verity_assets PRIVATE shell32) # CommandLineToArgvW: the arguments as UTF-8
endif()
verity_strict_warnings(verity_assets)
verity_semantics(verity_assets)

foreach(_tool assets soundfont egfpatch)
    add_executable(verity-${_tool} ${_tool}_main.cpp)
    target_link_libraries(verity-${_tool} PRIVATE verity_assets)
    target_compile_definitions(verity-${_tool} PRIVATE VERITY_VERSION="${VERITY_VERSION}")
    verity_strict_warnings(verity-${_tool})
    verity_semantics(verity-${_tool})
endforeach()
verity_add_icon(verity-assets "${PROJECT_SOURCE_DIR}/branding/icons/verity-assets/verity-assets.ico"
    DESCRIPTION "EO Verity asset step")
verity_add_icon(verity-soundfont "${PROJECT_SOURCE_DIR}/branding/icons/verity-assets/verity-assets.ico"
    DESCRIPTION "EO Verity music bank")
verity_add_icon(verity-egfpatch "${PROJECT_SOURCE_DIR}/branding/icons/verity-assets/verity-assets.ico"
    DESCRIPTION "EO Verity graphics updates")

if(VERITY_BUILD_TESTS)
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    add_executable(assets_tests tests/assets_test.cpp tests/egf_test.cpp tests/skin_test.cpp tests/soundfont_test.cpp
        tests/package_test.cpp)
    target_link_libraries(assets_tests PRIVATE verity_assets ZLIB::ZLIB GTest::gtest GTest::gtest_main)
    target_compile_definitions(assets_tests PRIVATE ${_pin_definitions}
        VERITY_SOURCE_DIR="${PROJECT_SOURCE_DIR}" VERITY_ASSETS_PROGRAM="$<TARGET_FILE:verity-assets>"
        VERITY_VERSION_TEXT="${VERITY_VERSION}")
    add_dependencies(assets_tests verity-assets)
    verity_strict_warnings(assets_tests)
    verity_semantics(assets_tests)
    gtest_discover_tests(assets_tests DISCOVERY_TIMEOUT 60)
endif()
