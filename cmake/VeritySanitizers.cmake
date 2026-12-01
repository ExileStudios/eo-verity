# VERITY_SANITIZE: "" (none), "address", "undefined", or "address;undefined" (gcc/clang on Linux).
# Applied to every target in the build through the global flags, so libraries and tests are instrumented alike.
set(VERITY_SANITIZE "" CACHE STRING "Sanitizers to build with: address, undefined, or both")

if(VERITY_SANITIZE)
    if(MSVC)
        if("address" IN_LIST VERITY_SANITIZE)
            add_compile_options(/fsanitize=address /Zi)
            add_link_options(/INCREMENTAL:NO)
            # The STL's container annotations need stl_asan.lib (Visual Studio's optional ASan component) and every
            # object linked built with them, while vcpkg's libraries (gtest, Boost, OpenSSL...) are not: the link
            # fails on /failifmismatch "annotate_string". Without them ASan still checks every heap, stack and
            # global access; only reads between a string's or vector's size and capacity go unflagged.
            add_compile_definitions(_DISABLE_STL_ANNOTATION)
            if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
                # CMake links through lld-link, not the clang-cl driver, so the runtime is named here as for UBSan
                # (the DLL runtime, with the /MD C runtime). The DLL is copied beside every executable
                # (verity_copy_asan_runtime, called at the end of the top-level CMakeLists.txt), so the tests, their
                # discovery at build time, the tools and the server run without the compiler's folders on PATH.
                if(CMAKE_SIZEOF_VOID_P EQUAL 4)
                    set(_verity_asan_arch i386)
                else()
                    set(_verity_asan_arch x86_64)
                endif()
                execute_process(COMMAND "${CMAKE_CXX_COMPILER}" /clang:-print-resource-dir
                    OUTPUT_VARIABLE _verity_clang_resources OUTPUT_STRIP_TRAILING_WHITESPACE)
                file(TO_CMAKE_PATH "${_verity_clang_resources}" _verity_clang_resources)
                set(_verity_asan_dll "${_verity_clang_resources}/lib/windows/clang_rt.asan_dynamic-${_verity_asan_arch}.dll")
                if(NOT EXISTS "${_verity_asan_dll}")
                    message(FATAL_ERROR "AddressSanitizer runtime not found: ${_verity_asan_dll}")
                endif()
                set_property(GLOBAL PROPERTY VERITY_ASAN_RUNTIME "${_verity_asan_dll}")
                add_link_options(clang_rt.asan_dynamic-${_verity_asan_arch}.lib
                    clang_rt.asan_dynamic_runtime_thunk-${_verity_asan_arch}.lib)
                # clang-cl's default stack-use-after-return instrumentation breaks the MSVC runtime's exception
                # handling: any throw from inside a catch block (`throw;`, a new exception, std::rethrow_exception)
                # dies in VCRUNTIME140 with an access violation, as a 40-line program shows with clang 23 alone.
                # Endpoint::listen rethrows, so its failure paths crashed. Without the fake stack they work.
                add_compile_options(/clang:-fsanitize-address-use-after-return=never)
            endif()
        endif()
        if("undefined" IN_LIST VERITY_SANITIZE)
            if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
                message(FATAL_ERROR "UBSan needs clang-cl or a gcc/clang Linux build")
            endif()
            # Every check but vptr: its runtime (clang_rt.ubsan_standalone_cxx) is built with the static C runtime
            # (/MT), and the link of a /MD build fails on /failifmismatch RuntimeLibrary. vptr checks a member call
            # or downcast through an object of the wrong dynamic type. The original units declare no virtual function
            # and use no dynamic_cast, so what it would check is the port's own class code.
            add_compile_options(-fsanitize=undefined -fno-sanitize=vptr -fno-sanitize-recover=all)
            # The runtime's architecture follows the target (the client's native build is x86, the server x64).
            if(CMAKE_SIZEOF_VOID_P EQUAL 4)
                set(_verity_ubsan_arch i386)
            else()
                set(_verity_ubsan_arch x86_64)
            endif()
            # clang-cl names the vptr runtime in every object it builds with -fsanitize=undefined (a default library)
            add_link_options(clang_rt.ubsan_standalone-${_verity_ubsan_arch}.lib
                /nodefaultlib:clang_rt.ubsan_standalone_cxx-${_verity_ubsan_arch}.lib)
        endif()
    else()
        string(REPLACE ";" "," _verity_san "${VERITY_SANITIZE}")
        add_compile_options(-fsanitize=${_verity_san} -fno-omit-frame-pointer -fno-sanitize-recover=all)
        add_link_options(-fsanitize=${_verity_san})
    endif()
endif()

# The clang-cl ASan build's runtime DLL, copied beside every executable of the build (each target's runtime folder),
# so each runs, and gtest's discovery runs it at build time, without LLVM's folders on PATH. Called once, at the end of
# the top-level CMakeLists.txt, when every target is known; it does nothing in any other build.
function(verity_copy_asan_runtime)
    get_property(_dll GLOBAL PROPERTY VERITY_ASAN_RUNTIME)
    if(NOT _dll)
        return()
    endif()
    set(_folders "")
    set(_pending "${CMAKE_SOURCE_DIR}")
    while(_pending)
        list(POP_FRONT _pending _dir)
        get_property(_subdirs DIRECTORY "${_dir}" PROPERTY SUBDIRECTORIES)
        list(APPEND _pending ${_subdirs})
        get_property(_targets DIRECTORY "${_dir}" PROPERTY BUILDSYSTEM_TARGETS)
        foreach(_target IN LISTS _targets)
            get_target_property(_type ${_target} TYPE)
            if(_type STREQUAL "EXECUTABLE")
                get_target_property(_out ${_target} RUNTIME_OUTPUT_DIRECTORY)
                if(NOT _out)
                    get_target_property(_out ${_target} BINARY_DIR)
                endif()
                list(APPEND _folders "${_out}")
            endif()
        endforeach()
    endwhile()
    # and one folder of its own, which the windows-clang-asan test preset puts on PATH: tests that copy a program
    # into a package or sandbox folder (package_test, migration_tests) run the copy, which has no DLL beside it
    list(APPEND _folders "${CMAKE_BINARY_DIR}/asan-runtime")
    list(REMOVE_DUPLICATES _folders)
    foreach(_folder IN LISTS _folders)
        file(COPY "${_dll}" DESTINATION "${_folder}")
    endforeach()
endfunction()

# VERITY_UNINIT_PROBE: the uninitialised-memory probe (never a build for players). "stack" fills every automatic
# variable with a non-zero pattern before its first write (-ftrivial-auto-var-init=pattern: 0xAA bytes); "heap" makes
# the server's operator new (server/src/app/ZeroedHeap.cpp) fill each block with 0xA5 instead of zero; "stack;heap"
# both. A test or replay that passes on a normal build and fails on a probe build reads memory before writing it:
# under "stack" that is a live bug in a normal build, under "heap" alone a reliance on SEMANTICS.md S-UNINIT's zeroed
# heap.
set(VERITY_UNINIT_PROBE "" CACHE STRING "Uninitialised-memory probe: stack, heap, or both")
if("stack" IN_LIST VERITY_UNINIT_PROBE)
    if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        add_compile_options(/clang:-ftrivial-auto-var-init=pattern)
    elseif(MSVC)
        message(FATAL_ERROR "VERITY_UNINIT_PROBE=stack needs clang, clang-cl or gcc (cl's /RTCs fills debug stacks)")
    else()
        add_compile_options(-ftrivial-auto-var-init=pattern)
    endif()
endif()
if("heap" IN_LIST VERITY_UNINIT_PROBE)
    add_compile_definitions(VERITY_HEAP_PROBE_FILL=0xA5)
endif()
