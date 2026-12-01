#!/bin/sh
# Builds the native client for Linux (32-bit x86) in the verity-client-linux image (client/docker/Dockerfile) from a
# read-only checkout at /src, and runs the client's test programs under SDL's offscreen video and dummy audio.
#
#   sh /src/client/docker/linux-client.sh [gcc|clang] [test|desktop]
#
# test     (default) the development build with both game trees, then client_tests, client_game_tests and
#          client_game_tests_0329k; the exit code is the tests'
# desktop  the desktop client (Release, the operator guard, no test hooks): verity_client and verity_client-0.3.29k,
#          stripped, into /out/bin
#
# The checkout is copied to /work first. Everything runs at nice 19 with two jobs (the --cpus=2 limit).
set -eu
compiler="${1:-clang}"
mode="${2:-test}"
case "$compiler" in
gcc) cc=gcc-14 cxx=g++-14 ;;
clang) cc=clang cxx=clang++ ;;
*) echo "linux-client.sh: the compiler is gcc or clang" >&2; exit 2 ;;
esac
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
build="build/client-linux-$compiler-$mode"
# shellcheck disable=SC2086 # $options is a list of words
nice -n 19 cmake -S client -B "$build" -G Ninja --toolchain /work/client/cmake/linux-i686.cmake \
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
    cp "$program.txt" "/out/$compiler-$program.txt"
    tail -2 "$program.txt"
done
exit $status
