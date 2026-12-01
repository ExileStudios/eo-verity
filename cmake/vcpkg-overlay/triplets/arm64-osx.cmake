# vcpkg's arm64-osx triplet, plus the oldest macOS the programs run on.
#
# Without a deployment target every dependency is built for the macOS of the machine that builds it (the CI runner's),
# and the programs linked against them would refuse an older one. 13.3 is the macOS where libc++'s floating-point
# std::to_chars is available; the macos presets build the project's own code for the same (CMakePresets.json).
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)

set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)
set(VCPKG_OSX_DEPLOYMENT_TARGET 13.3)
