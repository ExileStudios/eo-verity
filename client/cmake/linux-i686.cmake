# The native client on Linux: 32-bit x86, the original's ILP32 data model (docs/client/SEMANTICS.md #21), as the Windows
# build targets i686-pc-windows-msvc. SSE2 arithmetic, not the x87's 80-bit intermediates (SEMANTICS.md #5): the same
# IEEE double results as the Windows x86 build and wasm32.
#
#   cmake -S client -B build/client-linux -G Ninja --toolchain client/cmake/linux-i686.cmake \
#       -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
#
# Needs a multilib toolchain (Ubuntu: gcc-14-multilib g++-14-multilib, or clang with g++-multilib) and, to build SDL3's
# X11 and Wayland video and its ALSA, PulseAudio and PipeWire audio, their development headers.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR i686)
set(VERITY_LINUX_I686_FLAGS "-m32 -msse2 -mfpmath=sse")
set(CMAKE_C_FLAGS_INIT "${VERITY_LINUX_I686_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${VERITY_LINUX_I686_FLAGS}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-m32")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-m32")
# A 64-bit std::atomic (compat_core's std::atomic<double>) is 4-aligned on i386, so the compiler calls libatomic for
# it; linked in statically, as the C++ runtime is, so a player needs no libatomic1:i386.
set(CMAKE_C_STANDARD_LIBRARIES "-Wl,--push-state,-Bstatic -latomic -Wl,--pop-state")
set(CMAKE_CXX_STANDARD_LIBRARIES "-Wl,--push-state,-Bstatic -latomic -Wl,--pop-state")
# The 32-bit libraries and pkg-config files (Debian and Ubuntu's multiarch folder).
set(CMAKE_LIBRARY_ARCHITECTURE i386-linux-gnu)
set(ENV{PKG_CONFIG_LIBDIR} "/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig")
