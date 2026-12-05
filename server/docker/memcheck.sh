#!/bin/sh
# Tests under valgrind's memcheck (SEMANTICS.md S-UNINIT, ADAPTATIONS.md A-UNINIT-n, A-NUL), inside the image's deps
# stage, from a read-only checkout mounted at /src and an output folder at /out:
#
#   docker build -f server/docker/Dockerfile --target deps -t verity-server-deps .
#   docker run --rm --cpus=2 -v "$PWD:/src:ro" -v <out>:/out -v verity-memcheck-build:/work verity-server-deps \
#       sh /src/server/docker/memcheck.sh TARGET TEST...
#
# Each TEST (a gtest filter) of TARGET (game_tests, world_tests) runs on its own under memcheck with the origins
# tracked, capped at 600 s: a loader that reads past its block can parse what it found for a long time. Valgrind's
# operator new replaces the zeroed one (src/app/ZeroedHeap.cpp), so a member no code sets reads as uninitialised and
# a zero-length block has no byte to read, which the tests' own runs cannot show. REDZONE (bytes, 16 by default) sets
# memcheck's redzone: 128 finds a read well past a block (A-RELOADMAP). The linux-clang build lives in /work (a named
# volume keeps it between runs). Each test's report is /out/<TEST>.log; the output is each test's verdict, its error
# summary and each error with its first frame in the server's or the tests' sources. The exit code is the number of
# tests with an error or a failure.
set -eu
target="$1"
shift
command -v valgrind > /dev/null || { apt-get update -qq > /dev/null && apt-get install -y -qq valgrind > /dev/null; }
mkdir -p /work/src
cd /src
tar --exclude=./build --exclude=./platform --exclude=./tests/client --exclude=./tests/e2e \
    --exclude=./.git -cf - . | tar -C /work/src -xf -
cd /work/src
if [ ! -f build/linux-clang/build.ninja ]; then
  cmake --preset linux-clang -DVCPKG_INSTALLED_DIR=/opt/vcpkg_installed > /out/configure.log 2>&1 \
    || { tail -50 /out/configure.log; exit 1; }
fi
nice -n 19 cmake --build --preset linux-clang --target "$target" > /out/build.log 2>&1 \
  || { grep -E "error|FAILED" /out/build.log | head -40; exit 1; }
cd build/linux-clang/tests/server
failed=0
for test in "$@"; do
  log="/out/$(printf '%s' "$test" | tr -c 'A-Za-z0-9._-' '_').log"
  status=0
  timeout 600 nice -n 19 valgrind --tool=memcheck --error-exitcode=99 --error-limit=no --track-origins=yes \
    --redzone-size="${REDZONE:-16}" --log-file="$log" "./$target" --gtest_filter="$test" > "$log.out" 2>&1 \
    || status=$?
  [ "$status" -eq 0 ] || failed=$((failed + 1))
  echo "$test: exit $status $(grep -E '^\[  (PASSED|FAILED)  \] [0-9]+ test' "$log.out" | head -1)"
  grep -E "ERROR SUMMARY" "$log" | sed 's/^==[0-9]*== /  /'
  awk '/== (Invalid (read|write)|Conditional jump|Use of uninitialised|Syscall param)/ {
         kind = $0; sub(/^==[0-9]+== /, "", kind); n = 12 }
       n > 0 && /\/src\/(server|tests|compat)\// { line = $0; sub(/^==[0-9]+== +(at|by) 0x[0-9A-F]+: /, "", line);
         print "  " kind " | " line; n = 0 }
       n > 0 { n-- }' "$log" | sort | uniq -c
done
exit "$failed"
