# vcpkg's community x86-mingw-static triplet, plus the Windows version every dependency is built for.
#
# MinGW-w64 gcc defaults _WIN32_WINNT below Vista on i686, so sqlite3's Windows VFS fails to build (GetTickCount64 and
# the SRW lock functions are undeclared). The server itself is built for Windows 10 (_WIN32_WINNT=0x0A00, server/
# CMakeLists.txt); the dependencies get the same.
set(VCPKG_TARGET_ARCHITECTURE x86)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_ENV_PASSTHROUGH_UNTRACKED PATH)

set(VCPKG_CMAKE_SYSTEM_NAME MinGW)

# Release libraries only: MinGW gcc has one C runtime for both configurations, so the Debug presets link them too, and
# every dependency builds once instead of twice (openssl alone outlasts a 30-minute build slice at two jobs otherwise).
set(VCPKG_BUILD_TYPE release)

set(VCPKG_C_FLAGS "-D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00")
set(VCPKG_CXX_FLAGS "-D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00")
