# Reproducible Windows binaries with clang-cl and lld-link (the release preset windows-clang-release, verity-release):
# two builds of one commit from different folders, at different times, give the same bytes (the executables and their
# PDBs), and no path of the source or build folder is in them. The libraries vcpkg builds keep their own: OpenSSL's
# error locations name its files under the vcpkg root's buildtrees, the same for every build with that vcpkg.
#
# - The source tree's folder is mapped to "." in every path the compiler writes: __FILE__ (Boost.Asio's error
#   locations and asserts name their headers, under build/vcpkg_installed) and the debug information. Both separator
#   forms are given, as the include paths CMake passes use '/' and the sources '\'.
# - The debug information names the compiler's working folder as "." and leaves out the compiler's command line (it
#   holds the mapped folder itself); the PDB makes the relative paths it holds absolute against "." too.
# - /Brepro, for the compiler and the linker: no timestamp in the objects, and a PE timestamp and PDB id made from the
#   content's hash instead of the time. lld-link hashes the PDB for that id, so the PDB must hold no folder either.
# - /pdbaltpath:%_PDB%: the executable's debug directory names its PDB by file name alone, not by its full path.
# - verity_reproducible_imports(): the vcpkg libraries are linked by a path relative to the build folder, as lld-link
#   writes each library's path, as given, into the PDB.
set(VERITY_REPRODUCIBLE OFF)
if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(VERITY_REPRODUCIBLE ON)
    file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}" _verity_root_native)
    file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}" _verity_root_cmake)
    add_compile_options("/clang:-ffile-prefix-map=${_verity_root_native}=."
                        "/clang:-ffile-prefix-map=${_verity_root_cmake}=."
                        /clang:-fdebug-compilation-dir=. /clang:-gno-codeview-command-line /Brepro)
    add_link_options(/Brepro "/pdbaltpath:%_PDB%" /pdbsourcepath:.)
endif()

# Called by a directory after its find_package calls: rewrites the file paths of the imported targets it found under
# VCPKG_INSTALLED_DIR to be relative to the build folder, where the linker runs. Does nothing outside the clang-cl
# build.
function(verity_reproducible_imports)
    if(NOT VERITY_REPRODUCIBLE OR NOT VCPKG_INSTALLED_DIR)
        return()
    endif()
    file(TO_CMAKE_PATH "${VCPKG_INSTALLED_DIR}" _installed)
    file(RELATIVE_PATH _relative "${CMAKE_BINARY_DIR}" "${_installed}")
    get_directory_property(_targets IMPORTED_TARGETS)
    foreach(_target IN LISTS _targets)
        get_target_property(_configs ${_target} IMPORTED_CONFIGURATIONS)
        set(_properties INTERFACE_LINK_LIBRARIES IMPORTED_LOCATION IMPORTED_IMPLIB)
        if(_configs)
            foreach(_config IN LISTS _configs)
                string(TOUPPER "${_config}" _config)
                list(APPEND _properties IMPORTED_LOCATION_${_config} IMPORTED_IMPLIB_${_config})
            endforeach()
        endif()
        foreach(_property IN LISTS _properties)
            get_target_property(_value ${_target} ${_property})
            string(FIND "${_value}" "${_installed}/" _at)
            if(_value AND _at GREATER -1)
                string(REPLACE "${_installed}/" "${_relative}/" _value "${_value}")
                set_target_properties(${_target} PROPERTIES ${_property} "${_value}")
            endif()
        endforeach()
    endforeach()
endfunction()
