# The 0.0.28 game server.
#
# verity_game:   the original units (src/game), compiled as they were written plus the recorded adaptations
#               (docs/server/ADAPTATIONS.md), against the compat VCL stand-ins (compat/core/vcl, server/vcl); and
#               src/v03, the 0.3.29K client's handlers, new code built with the units it calls.
# verity_vcl:    new code: what the VCL stand-ins run on (server/vcl/*.cpp), the listeners (src/net), the database
#               layer (src/db). Strict warnings; never sees the legacy prelude.
# verity-server: the process (src/app): port.ini, the event loop, the form, the console.

find_package(Boost CONFIG REQUIRED COMPONENTS asio beast)
find_package(unofficial-sqlite3 CONFIG REQUIRED)
find_package(unofficial-sodium CONFIG REQUIRED)

set(VERITY_VCL_INCLUDES
    "${CMAKE_CURRENT_SOURCE_DIR}/vcl"
    "${PROJECT_SOURCE_DIR}/compat/core/vcl")

file(GLOB VERITY_GAME_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/game/*.cpp")
add_library(verity_game OBJECT ${VERITY_GAME_SOURCES}
    # New code that calls the units, so it is built as they are (ADAPTATIONS.md A-V03-PAIRS)
    src/activity/Activity.cpp
    src/arenas/Arenas.cpp
    src/onechar/OneCharacter.cpp
    src/sln/SlnList.cpp
    src/viewedge/ViewEdge.cpp
    src/v03/V03Packets.cpp)
target_include_directories(verity_game PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/vcl"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/game")
target_link_libraries(verity_game PUBLIC compat::vcl)
# ADAPTATIONS.md A-STDIO: fprintf/fclose on a null stream as BCB5's RTL ran them (compat/Stdio.h)
target_compile_definitions(verity_game PUBLIC VERITY_LEGACY_STDIO)
verity_legacy_warnings(verity_game)
verity_semantics(verity_game)

# crypt_blowfish 1.3 (public domain), vendored unchanged: the check of the bcrypt values etheos stores
# (src/security/third_party/crypt_blowfish/README.md). Built as it was written, with the compiler's default warnings,
# through crypt_blowfish_c_rounds.c there: the C rounds on every target (upstream's x86.S for 32-bit x86 is not
# vendored).
add_library(verity_crypt_blowfish STATIC src/security/third_party/crypt_blowfish/crypt_blowfish_c_rounds.c)
target_include_directories(verity_crypt_blowfish SYSTEM PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/security/third_party/crypt_blowfish")

add_library(verity_vcl STATIC
    vcl/DBTables.cpp
    vcl/PortActionGap.cpp
    vcl/PortActivity.cpp
    vcl/PortDbError.cpp
    vcl/PortLogText.cpp
    vcl/PortMaps.cpp
    vcl/PortNpcTalk.cpp
    vcl/PortPassword.cpp
    vcl/PortSql.cpp
    vcl/PortResume.cpp
    vcl/PortVersions.cpp
    vcl/ScktComp.cpp
    vcl/VclRuntime.cpp
    vcl/winapi_compat.cpp
    src/app/Seh.cpp
    src/app/Settings.cpp
    src/app/Timers.cpp
    src/arenas/ArenaFile.cpp
    src/arenas/BuiltIn.cpp
    src/db/Database.cpp
    src/db/ImportTables.cpp
    src/db/MysqlCrypt.cpp
    src/db/MysqlDialect.cpp
    src/db/PasswordStore.cpp
    src/db/Sqlite.cpp
    src/maps/WarpLevels.cpp
    src/net/ClientAddress.cpp
    src/net/Endpoint.cpp
    src/npctalk/NpcTalk.cpp
    src/resume/Resume.cpp
    src/security/ImportedPassword.cpp
    src/security/Password.cpp
    src/sln/Sln.cpp
    src/versions/Versions.cpp)
target_include_directories(verity_vcl PUBLIC ${VERITY_VCL_INCLUDES} "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(verity_vcl PUBLIC VERITY_NO_WINAPI_GLOBALS)
target_link_libraries(verity_vcl PUBLIC compat::core Boost::asio Boost::beast unofficial::sqlite3::sqlite3
    unofficial-sodium::sodium verity_crypt_blowfish)
# ImportedPassword.cpp checks carried values with toollib's text helpers (Lower, the WHATWG Windows-1252 table)
target_link_libraries(verity_vcl PRIVATE verity_toollib)
if(WIN32)
    target_compile_definitions(verity_vcl PUBLIC _WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(verity_vcl PUBLIC ws2_32 mswsock winmm)
endif()
if(VERITY_WITH_MYSQL OR VERITY_WITH_TLS)
    find_package(OpenSSL REQUIRED)
    target_link_libraries(verity_vcl PUBLIC OpenSSL::SSL OpenSSL::Crypto)
endif()
if(VERITY_WITH_MYSQL)
    find_package(boost_mysql CONFIG REQUIRED)
    target_sources(verity_vcl PRIVATE src/db/Mysql.cpp)
    target_compile_definitions(verity_vcl PUBLIC VERITY_WITH_MYSQL)
    target_link_libraries(verity_vcl PUBLIC Boost::mysql)
endif()
if(VERITY_WITH_TLS)
    target_compile_definitions(verity_vcl PUBLIC VERITY_WITH_TLS)
    if(WIN32)
        # A-SLN: the check-in trusts the roots of Windows' certificate store (src/sln/Sln.cpp)
        target_link_libraries(verity_vcl PUBLIC crypt32)
    endif()
endif()
verity_strict_warnings(verity_vcl)
verity_semantics(verity_vcl)

add_executable(verity-server
    src/app/Console.cpp
    src/app/MainFormLoader.cpp
    src/app/TestHooks.cpp
    src/app/ZeroedHeap.cpp
    src/app/main.cpp
    $<TARGET_OBJECTS:verity_game>)
# The legacy headers (MainForm.h ...) are read, not owned, by the app: their warnings are not the app's.
target_include_directories(verity-server SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/game")
target_include_directories(verity-server PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(verity-server PRIVATE verity_vcl)
target_compile_definitions(verity-server PRIVATE VERITY_VERSION="${VERITY_VERSION}")
# --root and --config arrive as main's narrow argv: under UTF-8 as the code page a folder of any name reaches them.
verity_utf8_code_page(verity-server)
verity_strict_warnings(verity-server)
verity_semantics(verity-server)

# SEMANTICS.md S-AV: BCB5 turned a hardware fault into a VCL exception (EAccessViolation) that the units' catch (...)
# blocks and Application->HandleException handled. On Windows the same happens through asynchronous EH and the
# fault translator (src/app/Seh.cpp); elsewhere each fault site is an A-AV hunk.
if(MSVC)
    foreach(_verity_target IN ITEMS verity_game verity_vcl verity-server)
        target_compile_options(${_verity_target} PRIVATE /EHa)
    endforeach()
endif()

# The schemas (server/sql/schema.sqlite.sql and schema.mysql.sql, docs/server/SCHEMA.md),
# embedded as C strings in pieces small enough for every compiler's literal limit.
function(verity_embed_schema file symbol out)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
    file(READ "${file}" _text)
    string(LENGTH "${_text}" _length)
    set(_pieces "")
    set(_pos 0)
    while(_pos LESS _length)
        string(SUBSTRING "${_text}" ${_pos} 4000 _piece)
        string(APPEND _pieces "R\"verityschema(${_piece})verityschema\"\n")
        math(EXPR _pos "${_pos} + 4000")
    endwhile()
    file(CONFIGURE OUTPUT "${out}"
        CONTENT "// Generated from ${file}.\nextern const char* const ${symbol};\nconst char* const ${symbol} =\n@_pieces@;\n"
        @ONLY)
endfunction()
verity_embed_schema("${CMAKE_CURRENT_SOURCE_DIR}/sql/schema.sqlite.sql" kVeritySqliteSchema
    "${CMAKE_CURRENT_BINARY_DIR}/schema_sql.cpp")
verity_embed_schema("${CMAKE_CURRENT_SOURCE_DIR}/sql/schema.mysql.sql" kVerityMysqlSchema
    "${CMAKE_CURRENT_BINARY_DIR}/schema_mysql.cpp")
add_library(verity_schema STATIC "${CMAKE_CURRENT_BINARY_DIR}/schema_sql.cpp" "${CMAKE_CURRENT_BINARY_DIR}/schema_mysql.cpp")

# verity-dbtool import-eoserv, setup and set-password (docs/server/EOSERV_IMPORT.md): new code, in a library the
# tests link too.
add_library(verity_import STATIC
    src/tools/import/Boards.cpp
    src/tools/import/Command.cpp
    src/tools/import/Convert.cpp
    src/tools/import/Eoserv.cpp
    src/tools/import/Load.cpp
    src/tools/import/Report.cpp
    src/tools/import/Reoserv.cpp
    src/tools/import/Source.cpp
    src/tools/Setup.cpp)
target_link_libraries(verity_import PUBLIC verity_toollib verity_vcl)
verity_strict_warnings(verity_import)
verity_semantics(verity_import)

add_executable(verity-dbtool src/tools/dbtool.cpp)
verity_utf8_code_page(verity-dbtool)
target_link_libraries(verity-dbtool PRIVATE verity_import verity_vcl verity_schema)
target_compile_definitions(verity-dbtool PRIVATE VERITY_VERSION="${VERITY_VERSION}")
verity_strict_warnings(verity-dbtool)
verity_semantics(verity-dbtool)

# Reproducible Windows builds: the libraries found above, by a path relative to the build folder
# (cmake/VerityReproducible.cmake).
verity_reproducible_imports()
