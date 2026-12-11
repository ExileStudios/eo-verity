# Compiler and linker options shared by every client target.
#
# Web: JSPI keeps the original blocking loop (Sleep, modal loops) as written and yields at those points; wasm
# exceptions use the standard exnref encoding. Native: the same code with MSVC or clang-cl, used for debugging and
# tests (SDL's dummy/offscreen video driver, never a visible window).

# VERITY_SANITIZE: the root build's list ("", "address", "undefined" or "address;undefined"; cmake/VeritySanitizers.cmake).
# The client applies it per target, so compat/core, the platform and the game units are instrumented alike.
set(VERITY_CLIENT_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(VERITY_SANITIZE "" CACHE STRING "Sanitizers to build with: address, undefined, or both")
string(REPLACE ";" "," VERITY_SANITIZE_FLAGS "${VERITY_SANITIZE}")
if("address" IN_LIST VERITY_SANITIZE)
    set(VERITY_SANITIZE_ADDRESS ON)
else()
    set(VERITY_SANITIZE_ADDRESS OFF)
endif()

# VERITY_UNINIT_PROBE: the uninitialised-memory probe (never a build for players; the server's is
# cmake/VeritySanitizers.cmake). "stack" fills every automatic variable with 0xAA bytes before its first write
# (-ftrivial-auto-var-init=pattern); "heap" makes the program's operator new (platform/src/legacy/Heap.cpp) fill each
# block with 0xA5 instead of zero. A flow whose packets or frames differ from a normal build's reads memory before
# writing it: under "stack" a live bug, under "heap" alone a reliance on SEMANTICS.md #25's zeroed heap.
set(VERITY_UNINIT_PROBE "" CACHE STRING "Uninitialised-memory probe: stack, heap, or both")

if(VERITY_SANITIZE AND MSVC)
    # The sanitizer runtimes want the release CRT and no /RTC run-time checks, for every target including SDL.
    set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
    string(REPLACE "/RTC1" "" CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG}")
    string(REPLACE "/RTC1" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
    # lld-link is called directly, so the runtimes are named explicitly: the dynamic ASan runtime (which carries the
    # UBSan handlers too) with ASan, the static UBSan runtime without it. Native builds are x86 (verity-clientdev
    # build); the i386 runtimes come with the MSVC toolset, on its LIB path.
    if(CMAKE_SIZEOF_VOID_P EQUAL 4)
        set(VERITY_SANITIZER_ARCH i386)
    else()
        set(VERITY_SANITIZER_ARCH x86_64)
    endif()
    if(VERITY_SANITIZE_ADDRESS)
        set(_verity_sanitizer_probe "clang_rt.asan_dynamic-${VERITY_SANITIZER_ARCH}.lib")
    else()
        set(_verity_sanitizer_probe "clang_rt.ubsan_standalone-${VERITY_SANITIZER_ARCH}.lib")
    endif()
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" /clang:-print-resource-dir
        OUTPUT_VARIABLE _verity_clang_resource_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
    find_path(VERITY_SANITIZER_RUNTIME_DIR "${_verity_sanitizer_probe}"
        PATHS "${_verity_clang_resource_dir}/lib/windows" ENV LIB NO_DEFAULT_PATH REQUIRED)
elseif(VERITY_DESKTOP_CLIENT AND MSVC)
    # The desktop client's Windows programs carry the C and C++ runtime inside them (the static CRT, for every target
    # including SDL), so a player installs nothing to start one. verity-release refuses one that imports the runtime.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# The code-generation and runtime options every client target shares, whatever its warning set: wasm exceptions
# and JSPI on the web, signed char and wrapping signed arithmetic everywhere (docs/client/SEMANTICS.md), and the
# sanitizers when asked for. compat/core gets them too, so every object in a link agrees.
function(verity_client_base_options target)
    get_target_property(_type ${target} TYPE)
    if("stack" IN_LIST VERITY_UNINIT_PROBE)
        if(MSVC)
            target_compile_options(${target} PRIVATE /clang:-ftrivial-auto-var-init=pattern)
        else()
            target_compile_options(${target} PRIVATE -ftrivial-auto-var-init=pattern)
        endif()
    endif()
    if("heap" IN_LIST VERITY_UNINIT_PROBE)
        target_compile_definitions(${target} PRIVATE VERITY_HEAP_PROBE_FILL=0xA5)
    endif()
    if(EMSCRIPTEN)
        target_compile_options(${target} PRIVATE -fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0 -fsigned-char -fwrapv)
        if(_type STREQUAL "EXECUTABLE")
            target_link_options(${target} PRIVATE
                -fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0
                -sJSPI
                -sALLOW_MEMORY_GROWTH=1
                -sEXIT_RUNTIME=1
                -lwebsocket.js)
        endif()
        # ASan and UBSan for wasm32 (Emscripten's own runtimes): the sanitizer coverage the native x86 build cannot
        # give (SEMANTICS.md #26), on the same ILP32 data model.
        if(VERITY_SANITIZE)
            # The packet handler (PacketProcessor, Packetproces.cpp) is one very large function; with inline ASan checks
            # it outgrows the 7.6 MB a browser compiles per wasm function. ASan checks as calls and -O1 keep it under.
            target_compile_options(${target} PRIVATE -fsanitize=${VERITY_SANITIZE_FLAGS} -fno-sanitize-recover=all -O1)
            if("address" IN_LIST VERITY_SANITIZE)
                target_compile_options(${target} PRIVATE "SHELL:-mllvm -asan-instrumentation-with-call-threshold=0")
            endif()
            if(_type STREQUAL "EXECUTABLE")
                target_link_options(${target} PRIVATE -fsanitize=${VERITY_SANITIZE_FLAGS} -sINITIAL_MEMORY=256MB -O1)
            endif()
        endif()
        if(CMAKE_BUILD_TYPE STREQUAL "Debug")
            target_compile_options(${target} PRIVATE -g)
            if(_type STREQUAL "EXECUTABLE")
                target_link_options(${target} PRIVATE -g -gseparate-dwarf)
            endif()
        endif()
    elseif(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${target} PRIVATE /utf-8 /EHsc)
    elseif(MSVC)
        # clang-cl: MSVC command line, clang semantics.
        target_compile_options(${target} PRIVATE /utf-8 /EHsc /clang:-fsigned-char /clang:-fwrapv)
        # The ISO C library as written (getenv, fopen, sprintf); MSVC's _s variants are not portable.
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
        if(VERITY_SANITIZE)
            target_compile_options(${target} PRIVATE -fsanitize=${VERITY_SANITIZE_FLAGS} /clang:-fno-sanitize-recover=all)
            # Two UBSan checks are off on x86:
            # - function: the MSVC toolset's i386 runtime predates it (no __ubsan_handle_function_type_mismatch);
            # - alignment: the Win32 ABI places 8-byte-aligned types (double, std::function) on a 4-byte-aligned stack
            #   by design, so the check reports the ABI itself; x86 and wasm both load misaligned data correctly, so
            #   it has nothing to find in the port either.
            if(VERITY_SANITIZER_ARCH STREQUAL "i386" AND "undefined" IN_LIST VERITY_SANITIZE)
                target_compile_options(${target} PRIVATE -fno-sanitize=function,alignment)
            endif()
            if(VERITY_SANITIZE_ADDRESS AND _type STREQUAL "EXECUTABLE")
                target_link_options(${target} PRIVATE /INCREMENTAL:NO
                    "${VERITY_SANITIZER_RUNTIME_DIR}/clang_rt.asan_dynamic-${VERITY_SANITIZER_ARCH}.lib"
                    "${VERITY_SANITIZER_RUNTIME_DIR}/clang_rt.asan_dynamic_runtime_thunk-${VERITY_SANITIZER_ARCH}.lib")
            endif()
            if(NOT VERITY_SANITIZE_ADDRESS AND _type STREQUAL "EXECUTABLE")
                # clang-cl names LLVM's own per-target runtime in every object (/defaultlib:clang_rt.ubsan_standalone);
                # the toolset's i386 runtime replaces it.
                target_link_options(${target} PRIVATE
                    /NODEFAULTLIB:clang_rt.ubsan_standalone.lib /NODEFAULTLIB:clang_rt.ubsan_standalone_cxx.lib
                    "${VERITY_SANITIZER_RUNTIME_DIR}/clang_rt.ubsan_standalone-${VERITY_SANITIZER_ARCH}.lib"
                    "${VERITY_SANITIZER_RUNTIME_DIR}/clang_rt.ubsan_standalone_cxx-${VERITY_SANITIZER_ARCH}.lib")
                if(VERITY_SANITIZER_ARCH STREQUAL "i386")
                    # Hooks that runtime calls but leaves to its ASan counterpart (UbsanContinueOnError.cpp).
                    target_sources(${target} PRIVATE "${VERITY_CLIENT_CMAKE_DIR}/UbsanContinueOnError.cpp")
                endif()
            endif()
        endif()
    else()
        target_compile_options(${target} PRIVATE -fsigned-char -fwrapv)
        if(VERITY_SANITIZE)
            target_compile_options(${target} PRIVATE -fsanitize=${VERITY_SANITIZE_FLAGS} -fno-sanitize-recover=all)
            target_link_options(${target} PRIVATE -fsanitize=${VERITY_SANITIZE_FLAGS})
        endif()
    endif()
endfunction()

# New code (platform, tests, tools): warnings are errors.
function(verity_client_target_options target)
    verity_client_base_options(${target})
    get_target_property(_type ${target} TYPE)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND _type STREQUAL "EXECUTABLE")
        # A program a player downloads runs on any distribution's C library of the time: the C++ runtime goes in it.
        target_link_options(${target} PRIVATE -static-libstdc++ -static-libgcc)
    endif()
    if(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${target} PRIVATE /W4 /WX /permissive-)
    elseif(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
    endif()
endfunction()

# The ported game units: kept as the original wrote them, so they get the shared legacy warning set
# (cmake/VerityWarnings.cmake: each silenced warning listed with its reason). The native Windows build (clang-cl,
# i686) compiles them with no warning left, so there a warning is an error; the 64-bit builds keep the pointer-cast
# warnings below on purpose, as a review list.
function(verity_client_legacy_options target)
    verity_client_base_options(${target})
    verity_legacy_warnings(${target})
    if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_SIZEOF_VOID_P EQUAL 4)
        target_compile_options(${target} PRIVATE /WX)
    endif()
    # The client's own additions to the shared set, each a construct BCB5 accepted that the client's units use:
    # - address-of-temporary: `BltFast(x, y, s, &GetRect(...), f)` passes the address of a returned TRect; the
    #   temporary lives until the end of the full expression, so the call reads a valid rectangle (SEMANTICS.md #22).
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${target} PRIVATE -Wno-address-of-temporary)
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        # gcc has no switch for that one construct: taking the address of a returned TRect is an error that only
        # -fpermissive turns into a warning (the same full-expression lifetime, SEMANTICS.md #22, which shows it
        # downgrades that one diagnostic and nothing else in the game units). The game units alone get it; the
        # platform, tests and tools stay -Werror without it.
        target_compile_options(${target} PRIVATE -fpermissive)
    endif()
    # - `(int)library`: the game keeps each HMODULE in an int (SEMANTICS.md #21). With 64-bit pointers clang refuses
    #   that cast unless MS extensions are on (clang-cl has them always); then it compiles as Win32's truncating cast
    #   and warns (-Wvoid-pointer-to-int-cast), which loses nothing because an HMODULE is a small number
    #   (platform/src/legacy/HandleTable.h), as are the HMENU, HGLOBAL and HDC that 0.3.29K keeps in an int. The
    #   warning stays on: it lists every such cast for review (each one's verdict is in SEMANTICS.md #21).
    if(NOT MSVC AND NOT EMSCRIPTEN AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        target_compile_options(${target} PRIVATE -fms-extensions)
    endif()
endfunction()
