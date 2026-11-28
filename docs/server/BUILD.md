# Building and checking the server and compat/core

## Requirements

- CMake 3.25 or newer, Ninja.
- vcpkg: clone it and set `VCPKG_ROOT`. The presets use vcpkg manifest mode (`vcpkg.json`); dependencies build on
  first configure into `build/vcpkg_installed*`.
- Compilers: clang 20 or newer (primary; `clang-cl` on Windows: the Visual Studio 18 STL refuses older clang), MSVC
  (Visual Studio 2022 or newer), gcc (MinGW i686 on Windows, native on Linux). The presets name `clang-cl` and
  `clang` without a path, so their folder must be on `PATH`: on Windows, add the `bin` folder of an LLVM release (or
  of Visual Studio's "C++ Clang Compiler for Windows" component, when that is clang 20 or newer) after opening the
  x64 Native Tools prompt. Check with `clang-cl --version`.

## Configure, build, test

A server that players use is a release build. On Windows, run from a "x64 Native Tools" prompt (or let `verity-check`
load vcvars itself):

    cmake --preset windows-clang-release
    cmake --build --preset windows-clang-release
    ctest --preset windows-clang-release

The server is `build/windows-clang-release/server/verity-server.exe`, with its PDB beside it. On Linux the same with
`linux-gcc-release` (or `linux-clang-release`); the Docker image ([DOCKER.md](DOCKER.md)) builds `linux-gcc-image`.

Presets:

| Build | Presets |
| --- | --- |
| Release (`RelWithDebInfo`: optimised, `NDEBUG`, debug information; for operators) | `windows-clang-release`, `windows-msvc-release`, `windows-mingw-gcc-release`, `linux-clang-release`, `linux-gcc-release` |
| Release without tests (`Release`, the Docker image) | `linux-gcc-image` |
| Debug (development: the debug CRT and checked iterators on Windows) | `windows-clang`, `windows-msvc`, `windows-mingw-gcc`, `linux-clang`, `linux-gcc` |
| Sanitizers | `windows-clang-asan`, `windows-clang-ubsan`, `linux-clang-asan`, `linux-clang-ubsan` |
| Lockstep replay hooks (Debug; never for players) | `windows-clang-hooks`, `linux-clang-hooks` |
| Uninitialised-memory probe (never for players) | any clang or gcc preset with `-DVERITY_UNINIT_PROBE=stack` (locals filled with 0xAA) or `"-DVERITY_UNINIT_PROBE=stack;heap"` (operator new fills 0xA5 instead of zero) into its own build folder (`-B build/probe-stack`); a test or replay that passes normally and fails there reads memory before writing it (SEMANTICS.md S-UNINIT) |

`windows-clang-asan` needs no ASan component in Visual Studio (`cmake/VeritySanitizers.cmake`). It builds without the
STL's container annotations, because vcpkg's libraries are not annotated. It also builds without the fake stack for
use-after-return, because with that, a throw from inside a catch block crashes the MSVC runtime. The ASan runtime DLL
is copied beside the executables.

MinGW (`windows-mingw-gcc`, `windows-mingw-gcc-release`, i686) uses the overlay triplet `x86-mingw-static` (see
"vcpkg overlay"). The first configure builds every MinGW dependency from source; openssl alone takes about 20 minutes
at two jobs, so on a slow machine build it once on its own (`vcpkg install openssl:x86-mingw-static --classic
--overlay-triplets=cmake/vcpkg-overlay/triplets`) and the manifest install restores it from vcpkg's binary cache.

A fault never opens a window (`server/src/app/Seh.h`): the debug CRT's reports go to stderr, the MSVC STL's checks
(`_MSVC_STL_USE_ABORT_AS_DOOM_FUNCTION`) and the CRT's invalid-parameter checks end in `abort()`, which exits with
code 3 without a message box or Windows Error Reporting dialog.

The presets turn on all of the server's optional parts:

- vcpkg features `server;mysql;tls;tests`;
- `VERITY_WITH_MYSQL`: the MariaDB/MySQL backend, through Boost.MySQL (BSL-1.0);
- `VERITY_WITH_TLS`: wss:// for the WebSocket listener, through OpenSSL.

The server feature also brings libsodium (ISC), for `[security] password_hash = argon2id`. On Linux its vcpkg port
builds with autotools: `autoconf autoconf-archive automake libtool` from the system package manager.

So an operator chooses the listeners and the database in `config/verity.ini` ([CONFIG.md](CONFIG.md)), with no
rebuild. Building with either option off leaves that part out, and the server says so if the settings ask for it.

More test runs, all optional:

- **The database suite on MariaDB/MySQL.** Set `VERITY_TEST_MYSQL=host:port`, `VERITY_TEST_MYSQL_USER` and
  `VERITY_TEST_MYSQL_PASSWORD`. Each test creates and drops its own database, so use a throwaway server. Without these
  variables, the mysql half of the suite is skipped.
- **The listener smoke test.** Run `verity-flow listeners --exe <verity-server> --root <server folder>`. It starts the
  built server once per listener combination (and with `--mysql`, once on MariaDB), on 127.0.0.1 only. It checks:
  - each listener's init reply;
  - the `status` line;
  - the documented failures for bad settings.
- **The packet tests.** Run `verity-flow packets --exe <verity-server> --dbtool <verity-dbtool> --root <server folder>`
  from the repository. Each file in `tests/server/packets/` scripts client packets and the server packets they
  must bring, on a fresh database. A file's `provenance` is `derived` (read from the original code, not yet
  trace-confirmed) or names a capture of the original server in `oracle-out/` (`--oracle DIR`); with a capture, the
  expected bytes come from it. The format is at the top of tools/flows/PacketTests.h.
- **The seamless reconnect.** Run `verity-flow resume --exe <verity-server> --dbtool
  <verity-dbtool> --root <server folder>`. It covers:
  - a drop and resume, with token rotation;
  - the one-shot empty-password grant and its refusals;
  - a resume while the account is online, and a ban during the window;
  - a console `restart` with four players in the game: close code 4001, exit code 75, and each player resumes on a
    new server process at the saved position.

  `verity-check --root` runs it.
- **The packet fuzzer under AddressSanitizer** (SEMANTICS.md S-AV). In the deps image, `server/docker/fuzz.sh`
  builds the `linux-clang-asan` preset and runs `verity-flow fuzz` against it: every family and action
  with boundary-length, break-byte, NUL and random data, from characters that are in the game (`--admin`: with
  privilege 4, adding every `$` command). The usage line is at the top of tools/flows/FuzzFlow.h; each fault leaves
  an ASan report and the packets before it in the output folder.
- **The lockstep replay of an oracle run.** Build a `*-clang-hooks` preset (`-DVERITY_TEST_HOOKS=ON`; never a
  server for players: it adds `test.*` console commands and the replay's seed, clock and id hooks), then run
  `verity-flow replay --exe <hooks verity-server> --dbtool <verity-dbtool> --root <server folder> --trace
  oracle-out/runs/<run>/full_trace.jsonl`. The original's clock seeds, its clock (each map load and
  each timer firing; with hook v5 traces also each Npc constructor's reading and the readings of the respawn checks
  in every npc tick), its socket handles and the order of its database results are given to our server, which
  then must send every byte the original sent and hold the original's RNG state before every timer firing. The
  first difference stops the run with its trace line. `--keep-going`, `--until-tick` and `--sql-log` help
  diagnose one.

`compat/core` alone has no third-party dependencies; it also builds with Emscripten (wasm32, no threads), and the
top-level `CMakeLists.txt` forces the server off under Emscripten.

## The check gate

The gate is `verity-check` (tools/check). It is built by a preset of its own, `windows-tools` (`linux-tools`,
`macos-tools`), into `build/<preset>/`, a folder no step of the gate builds, so it never has to relink the program
that is running it. Build it once, and again after a change under tools/:

    cmake --preset windows-tools
    cmake --build --preset windows-tools

Then, from the repository's root, every commit passes:

    # format, source ledger, all compilers of this OS, Debug and Release
    build/windows-tools/tools/check/verity-check
    # format, source ledger, primary compiler only (Debug and Release)
    build/windows-tools/tools/check/verity-check --quick
    build/windows-tools/tools/check/verity-check --sanitizers --tidy

The live stages (`--root`) run `verity-flow` (tools/flows), built by the primary preset.

The source ledger needs the 0.0.28 archive's `GameServer` folder: `--archive DIR`, `VERITY_ARCHIVE`, or
`VERITY_GAME_DATA` naming a folder laid out as the 0.0.28 archive (its `GameServer`). Without one it stops with an
error.

## vcpkg overlay

`cmake/vcpkg-overlay/ports/vcpkg-boost` is the upstream `vcpkg-boost` helper port with one change: its directory
renames drop the trailing slashes (`file(RENAME "<dir>/" "<dir>.tmp/")`), which some Windows machines reject with
"The parameter is incorrect". `vcpkg-configuration.json` points vcpkg at the overlay. The overlay has no effect on any
package's content.

`cmake/vcpkg-overlay/triplets/x86-mingw-static.cmake` is vcpkg's community triplet with two additions:
`-D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00` (MinGW-w64 gcc's i686 default is older than Vista, so sqlite3's Windows VFS
finds no `GetTickCount64`; the server itself targets Windows 10) and `VCPKG_BUILD_TYPE release` (MinGW has one C
runtime for both configurations, so the Debug preset links the release libraries and each dependency builds once).
