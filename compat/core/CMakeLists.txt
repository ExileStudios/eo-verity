# compat_core: stand-ins for the parts of the C++Builder 5 runtime that the original server and client use
# (AnsiString, SysUtils, TStringList, TList, TThread, the RTL random generator). Header-light, no dependencies.
add_library(compat_core STATIC
    src/AnsiString.cpp
    src/BorlandRandom.cpp
    src/Classes.cpp
    src/DateTime.cpp
    src/FileIO.cpp
    src/Paths.cpp
    src/Stdio.cpp
    src/SysUtils.cpp
    src/TestHooks.cpp
    src/Thread.cpp)
add_library(compat::core ALIAS compat_core)
target_include_directories(compat_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(compat_core PUBLIC cxx_std_20)
if(NOT EMSCRIPTEN)
    # Emscripten builds without threads: TThread compiles there but cannot start a thread.
    find_package(Threads REQUIRED)
    target_link_libraries(compat_core PUBLIC Threads::Threads)
endif()
verity_strict_warnings(compat_core)
verity_semantics(compat_core)

# compat_vcl: the VCL header names (<vcl.h>, <Classes.hpp>, <vector.h> ...) and the legacy prelude, for the ported
# legacy units only. New code links compat::core and includes <compat/...>.
add_library(compat_vcl INTERFACE)
add_library(compat::vcl ALIAS compat_vcl)
target_include_directories(compat_vcl INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vcl")
target_link_libraries(compat_vcl INTERFACE compat_core)
set(_compat_prelude "${CMAKE_CURRENT_SOURCE_DIR}/vcl/legacy_prelude.h")
if(MSVC)
    target_compile_options(compat_vcl INTERFACE "/FI${_compat_prelude}")
else()
    target_compile_options(compat_vcl INTERFACE "SHELL:-include ${_compat_prelude}")
endif()
if(MSVC)
    target_include_directories(compat_vcl INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vcl/msvc")
    target_sources(compat_core PRIVATE src/msvc_dirent.cpp)
elseif(NOT WIN32)
    target_include_directories(compat_vcl INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vcl/posix")
endif()
