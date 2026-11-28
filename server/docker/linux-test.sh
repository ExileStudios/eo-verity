#!/bin/sh
# Builds and tests the server on Linux inside the image's deps stage, from a read-only checkout mounted at /src.
#
#   docker build -f server/docker/Dockerfile --target deps -t verity-server-deps .
#   docker run --rm --cpus=2 -v "$PWD:/src:ro" verity-server-deps sh /src/server/docker/linux-test.sh linux-gcc
#
# The checkout is copied to /work first (the presets build under the source folder). The output is the build log and
# ctest's summary; the exit code is ctest's. Everything runs at nice 19 with two jobs (the --cpus=2 limit).
set -eu
preset="${1:-linux-gcc}"
mkdir -p /work
cd /src
tar --exclude=./build --exclude=./client --exclude=./platform --exclude=./tests/client --exclude=./tests/e2e \
    --exclude=./.git -cf - . | tar -C /work -xf -
cd /work
nice -n 19 cmake --preset "$preset" -DVCPKG_INSTALLED_DIR=/opt/vcpkg_installed > configure.log 2>&1 ||
    { tail -50 configure.log; exit 1; }
nice -n 19 cmake --build --preset "$preset" -j 2 -- -k 0 2>&1 | grep -E "error|warning: |FAILED|^\[[0-9]+/[0-9]+\] Linking" | head -200 || true
nice -n 19 cmake --build --preset "$preset" -j 2 > /dev/null 2>&1 || { echo "build failed"; exit 1; }
nice -n 19 ctest --preset "$preset" -j 2 2>&1 | tail -30
