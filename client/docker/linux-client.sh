#!/bin/sh
# Builds the native client for Linux (32-bit x86) in the verity-client-linux image (client/docker/Dockerfile) from a
# read-only checkout at /src, and runs the client's test programs under SDL's offscreen video and dummy audio.
#
#   sh /src/client/docker/linux-client.sh [gcc|clang] [test|desktop] [i686|x86_64]
#
# test     (default) the development build with both game trees, then client_tests, client_game_tests and
#          client_game_tests_0329k; the exit code is the tests'
# desktop  the desktop client (Release, the operator guard, no test hooks): verity_client and verity_client-0.3.29k,
#          stripped, into /out/bin
#
# i686     (default) the released clients' target, the original's ILP32 data model (docs/client/SEMANTICS.md #21)
# x86_64   the 64-bit check: the test build for Linux x86-64, an LP64 target as macOS arm64 is, so every pointer and
#          `long` the game units meet is 64 bits wide. SDL3 has its offscreen and dummy drivers only (the image has
#          the 32-bit desktop headers, not the 64-bit ones); the programs run as the tests do. The Linux release is
#          32-bit, so `desktop` is i686 only. Its results go to /out with x86_64 in their names.
#
# The checkout is copied to /work first. Everything runs at nice 19 with two jobs (the --cpus=2 limit).
set -eu
compiler="${1:-clang}"
mode="${2:-test}"
arch="${3:-i686}"
case "$compiler" in
gcc) cc=gcc-14 cxx=g++-14 ;;
clang) cc=clang cxx=clang++ ;;
*) echo "linux-client.sh: the compiler is gcc or clang" >&2; exit 2 ;;
esac
case "$arch" in
i686) target="--toolchain /work/client/cmake/linux-i686.cmake" name="$compiler" ;;
x86_64) target="-DSDL_UNIX_CONSOLE_BUILD=ON" name="$compiler-x86_64" ;;
*) echo "linux-client.sh: the target is i686 or x86_64" >&2; exit 2 ;;
esac
if [ "$arch" = x86_64 ] && [ "$mode" = desktop ]; then
    echo "linux-client.sh: the desktop client is built for i686 only" >&2
    exit 2
fi
mkdir -p /work
cd /src
tar --exclude=./build --exclude=./out --exclude=./.git --exclude=./tests/e2e/node_modules -cf - . | tar -C /work -xf -
cd /work

# verity-clientdev for this machine (64-bit): the generator of each tree's form code.
nice -n 19 cmake --preset bootstrap -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ > bootstrap.log 2>&1 ||
    { tail -40 bootstrap.log; exit 1; }
nice -n 19 cmake --build --preset bootstrap --target verity-clientdev -j 2 >> bootstrap.log 2>&1 ||
    { tail -40 bootstrap.log; exit 1; }

if [ "$mode" = desktop ]; then
    options="-DCMAKE_BUILD_TYPE=Release -DVERITY_OPERATOR_BUILD=ON -DVERITY_DESKTOP_CLIENT=ON -DVERITY_TEST_HOOKS=OFF"
    options="$options -DVERITY_CLIENT_TESTS=OFF -DVERITY_CLIENT_PROBE=OFF"
else
    options="-DCMAKE_BUILD_TYPE=Debug -DVERITY_TEST_HOOKS=ON" # as verity-clientdev build passes it
fi
build="build/client-linux-$name-$mode"
# shellcheck disable=SC2086 # $target and $options are lists of words
nice -n 19 cmake -S client -B "$build" -G Ninja $target \
    -DCMAKE_C_COMPILER="$cc" -DCMAKE_CXX_COMPILER="$cxx" -DVERITY_CLIENT_GAME_0329K=ON \
    -DVERITY_CLIENT_TOOL=/work/build/bootstrap/bin/verity-clientdev $options > configure.log 2>&1 ||
    { tail -60 configure.log; exit 1; }
nice -n 19 cmake --build "$build" -j 2 > build.log 2>&1 ||
    { grep -E -A3 "error:|FAILED:" build.log | head -80; exit 1; }
echo "built: $(grep -c "warning:" build.log) warnings in the log"

if [ "$mode" = desktop ]; then
    mkdir -p /out/bin
    for program in verity_client verity_client-0.3.29k; do
        strip -o "/out/bin/$program" "$build/$program"
        file "/out/bin/$program" 2>/dev/null || true
    done
    exit 0
fi

export SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy
status=0
for program in client_tests client_game_tests client_game_tests_0329k; do
    nice -n 19 "$build/tests/$program" > "$program.txt" 2>&1 || status=1
    mkdir -p /out
    cp "$program.txt" "/out/$name-$program.txt"
    tail -2 "$program.txt"
done
exit $status
