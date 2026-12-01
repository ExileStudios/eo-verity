#!/bin/sh
# Packet fuzzing under AddressSanitizer (SEMANTICS.md S-AV), inside the image's deps stage, from a read-only checkout
# mounted at /src, a server folder (config/, maps/, pub/, ...) at /run-root and an output folder at /out:
#
#   docker build -f server/docker/Dockerfile --target deps -t verity-server-deps .
#   docker run --rm --cpus=2 -v "$PWD:/src:ro" -v <server folder>:/run-root:ro -v <out>:/out \
#       -v verity-asan-build:/work verity-server-deps sh /src/server/docker/fuzz.sh WORKERS FAMILIES [fuzz options]
#
# FAMILIES is a comma list (verity-flow fuzz's family numbers); WORKERS servers, each with its own copy of the server
# folder and its own fuzzer, take an equal share of them. The linux-clang-asan build lives in /work (a named volume
# keeps it between runs). ASan reports land in /out/w<N>/asan.<pid>; each fuzzer's record of the packets before a
# fault in /out/w<N>/crashes.jsonl, its progress in /out/w<N>/fuzz.log.
set -eu
workers="$1"
families="$2"
shift 2
mkdir -p /work/src
cd /src
tar --exclude=./build --exclude=./client --exclude=./platform --exclude=./tests/client --exclude=./tests/e2e \
    --exclude=./.git -cf - . | tar -C /work/src -xf -
cd /work/src
if [ ! -f build/linux-clang-asan/build.ninja ]; then
  cmake --preset linux-clang-asan -DVCPKG_INSTALLED_DIR=/opt/vcpkg_installed > /out/configure.log 2>&1 \
    || { tail -50 /out/configure.log; exit 1; }
fi
nice -n 19 cmake --build --preset linux-clang-asan --target verity-server verity-dbtool verity-flow \
  > /out/build.log 2>&1 || { grep -E "error|FAILED" /out/build.log | head -40; exit 1; }
bin=/work/src/build/linux-clang-asan/server
export UBSAN_OPTIONS="print_stacktrace=1"
export ASAN_SYMBOLIZER_PATH=/usr/bin/llvm-symbolizer-18
i=0
pids=""
while [ "$i" -lt "$workers" ]; do
  # every WORKERS-th family, starting at the i-th
  share=$(echo "$families" | tr ',' '\n' | awk -v n="$workers" -v k="$i" '(NR - 1) % n == k' | paste -sd, -)
  if [ -n "$share" ]; then
    rm -rf "/work/run$i" && mkdir -p "/work/run$i" && cp -r /run-root/. "/work/run$i/" && mkdir -p "/work/run$i/data"
    mkdir -p "/out/w$i"
    ASAN_OPTIONS="log_path=/out/w$i/asan:detect_leaks=0:symbolize=1" nice -n 19 \
      /work/src/build/linux-clang-asan/tools/flows/verity-flow fuzz --exe "$bin/verity-server" \
      --dbtool "$bin/verity-dbtool" --root "/work/run$i" --out "/out/w$i" --families "$share" --seed "$((i + 1))" \
      "$@" > "/out/w$i/fuzz.log" 2>&1 &
    pids="$pids $!"
  fi
  i=$((i + 1))
done
status=0
for pid in $pids; do
  wait "$pid" || status=1
done
cat /out/w*/fuzz.log | grep -E "^family|CRASH|^done|budget|Error|failed enters" || true
exit $status
