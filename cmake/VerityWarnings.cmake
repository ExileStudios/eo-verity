# Warning sets.
#
# verity_strict_warnings(target): new code. Every warning the compiler offers that is worth having, as errors.
# verity_legacy_warnings(target): the ported 0.0.28 units. They are kept as the original wrote them
#   (docs/server/ADAPTATIONS.md), so the warnings their style triggers are listed and silenced here, one by one,
#   with the reason; everything else stays on. Warnings in legacy code are not errors, so that a newer compiler's
#   new warning cannot force an edit to the original text; `check` still reports their count.

function(verity_strict_warnings target)
    if(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /w14242 /w14254 /w14263 /w14265 /w14287
            /w14296 /w14311 /w14545 /w14546 /w14547 /w14549 /w14555 /w14619 /w14640 /w14826 /w14905 /w14906 /w14928)
    elseif(MSVC)
        # clang-cl
        target_compile_options(${target} PRIVATE /W4 /WX -Wextra -Wshadow -Wconversion -Wsign-conversion
            -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual -Wnull-dereference -Wdouble-promotion)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion
            -Wsign-conversion -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual
            -Wdouble-promotion -Wformat=2 -Wimplicit-fallthrough)
        # gcc's -Wnull-dereference depends on the optimiser and fires inside libstdc++ itself at -O2/-O3
        # (<streambuf>); clang's is a front-end check and stays on.
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(${target} PRIVATE -Wnull-dereference)
        endif()
    endif()
    if(WIN32)
        # The portable C library (fopen, sprintf) is what compat/core implements the RTL with; the MSVC CRT's
        # _s variants are not portable. Deprecation of those names is the only thing silenced.
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
    endif()
endfunction()

function(verity_legacy_warnings target)
    if(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${target} PRIVATE /W3
            /wd4068   # unknown pragma: #pragma hdrstop / package(smart_init) / resource stay in the original text
            /wd4996   # deprecated CRT names (access, fopen) the original calls
            /wd4244   # narrowing conversions the original makes on purpose (int to char bytes of the protocol)
            /wd4267   # size_t to int: the original's vector sizes
            /wd4553   # `a == b;` statements the original writes (no effect, kept)
            /wd4858)  # `pending.empty();`, the original's discarded no-op call
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
    else()
        if(MSVC)
            # clang-cl: /W3 is clang's -Wall (clang-cl's own -Wall means -Weverything).
            target_compile_options(${target} PRIVATE /W3)
        else()
            target_compile_options(${target} PRIVATE -Wall)
        endif()
        target_compile_options(${target} PRIVATE
            -Wno-unknown-pragmas        # #pragma hdrstop / package(smart_init) / resource stay in the original text
            -Wno-unused-variable        # locals the original declares and never reads
            -Wno-unused-but-set-variable
            -Wno-sign-compare           # the original compares int with vector sizes
            -Wno-parentheses            # `a && b || c` as written
            -Wno-misleading-indentation # the original's indentation is kept byte for byte
            -Wno-char-subscripts)
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang") # Clang and AppleClang
            target_compile_options(${target} PRIVATE -Wno-unused-value -Wno-unused-private-field
                -Wno-deprecated-declarations)
        else()
            target_compile_options(${target} PRIVATE -Wno-unused-value
                -Wno-unused-result        # `pending.empty();`, the original's discarded no-op call
                -Wno-sequence-point       # `x = x = y;` as written (sequenced since C++17)
                -Wno-maybe-uninitialized) # optimiser guesses on the original's try/catch file handles
        endif()
        if(MSVC)
            target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
        endif()
    endif()
endfunction()

# Compiler semantics every target shares (docs/server/SEMANTICS.md): signed char everywhere (S-CHAR), two's
# complement wrap on signed overflow like BCB5 (S-INT).
function(verity_semantics target)
    if(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${target} PRIVATE /utf-8 /bigobj)
    elseif(MSVC)
        # clang-cl: char is already signed (MSVC ABI, no /J); -fwrapv needs the /clang: pass-through.
        target_compile_options(${target} PRIVATE /utf-8 /bigobj /clang:-fwrapv)
    else()
        target_compile_options(${target} PRIVATE -fsigned-char -fwrapv)
    endif()
endfunction()
