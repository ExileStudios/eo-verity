# Building and checking the server and compat/core

## Requirements

`build/bootstrap/bin/verity-doctor --for server` (AGENTS.md, "First steps") checks each of these and prints the
command that installs a missing one on this system.

- Every system: CMake 3.28 or newer, Ninja 1.10 or newer, and vcpkg: clone it and set `VCPKG_ROOT`. The presets use
  vcpkg manifest mode (`vcpkg.json`); dependencies build on first configure into `build/vcpkg_installed*`.
- **Windows:** clang-cl 20 or newer (primary: the Visual Studio 18 STL refuses older clang), MSVC (Visual Studio
  2022 or newer) and MinGW gcc (i686). The presets name `clang-cl` without a path, so its folder must be on `PATH`:
  add the `bin` folder of an LLVM release (or of Visual Studio's "C++ Clang Compiler for Windows" component, when that
  is clang 20 or newer). Check with `clang-cl --version`.
- **Linux:** g++ 13 or newer (the `linux-gcc` presets, and the compiler vcpkg builds the dependencies with) and
  clang 18 or newer (`linux-clang`: verity-test and verity-check), both as Ubuntu 24.04 has them. vcpkg and its ports
  run git, curl, zip, unzip, tar, pkg-config, make and perl, and libsodium builds with autotools (`autoconf
  autoconf-archive automake libtool`). On Debian or Ubuntu that is:

      sudo apt-get update && sudo apt-get install -y cmake ninja-build g++ clang ca-certificates pkg-config git \
        curl zip unzip tar make autoconf autoconf-archive automake libtool perl

  Fedora: `sudo dnf install -y cmake ninja-build gcc-c++ clang pkgconf-pkg-config git curl zip unzip tar make
  autoconf autoconf-archive automake libtool perl`. Arch: `sudo pacman -S --needed cmake ninja gcc clang pkgconf git
  curl zip unzip tar make autoconf autoconf-archive automake libtool perl`. The server links gcc's libquadmath where
  the compiler has it (x86-64; Boost.MySQL's charconv), and the release's Linux server needs `libquadmath0` to run.
- **macOS:** builds from source, checked by CI (`.github/workflows/macos.yml`, arm64). The arm64 packages are built,
  signed and notarized in CI only (`.github/workflows/release-macos.yml`); the tools package's faces come from the
  Windows release. `xcode-select --install` (AppleClang 16 or newer, git, make), then `brew install cmake ninja
  pkg-config autoconf autoconf-archive automake libtool`. The presets are `macos-clang` and `macos-clang-release`.
- The server, its tests and the developer tools are C++ throughout. The migration test's sandbox writes its
  worlds with the world tool's fixtures (`tests/tools/cpp/world_fixture.h`, which `verity-worldfixture` also writes
  as folders).

## Configure, build, test

A server that players use is a release build. On Windows, run from a "x64 Native Tools" prompt (or let `verity-check`
load vcvars itself):

    cmake --preset windows-clang-release
    cmake --build --preset windows-clang-release
    ctest --preset windows-clang-release

The server is `build/windows-clang-release/server/verity-server.exe`, with its PDB beside it. On Linux the same with
`linux-gcc-release` (or `linux-clang-release`); the Docker image ([DOCKER.md](DOCKER.md)) builds `linux-gcc-image`.
On macOS, `macos-clang-release`.

Presets:

| Build | Presets |
| --- | --- |
| Release (`RelWithDebInfo`: optimised, `NDEBUG`, debug information; for operators) | `windows-clang-release`, `windows-msvc-release`, `windows-mingw-gcc-release`, `linux-clang-release`, `linux-gcc-release` |
| Release without tests (`Release`, the Docker image) | `linux-gcc-image` |
| Debug (development: the debug CRT and checked iterators on Windows) | `windows-clang`, `windows-msvc`, `windows-mingw-gcc`, `linux-clang`, `linux-gcc` |
| Sanitizers | `windows-clang-asan`, `windows-clang-ubsan`, `linux-clang-asan`, `linux-clang-ubsan` |
| Lockstep replay hooks (Debug; never for players) | `windows-clang-hooks`, `linux-clang-hooks` |
| macOS (from source only; checked by CI, `.github/workflows/macos.yml`) | `macos-clang`, `macos-clang-release` |
| Uninitialised-memory probe (never for players) | any clang or gcc preset with `-DVERITY_UNINIT_PROBE=stack` (locals filled with 0xAA) or `"-DVERITY_UNINIT_PROBE=stack;heap"` (operator new fills 0xA5 instead of zero) into its own build folder (`-B build/probe-stack`); a test or replay that passes normally and fails there reads memory before writing it (SEMANTICS.md S-UNINIT) |

`windows-clang-asan` needs no ASan component in Visual Studio (`cmake/VeritySanitizers.cmake`). It builds without the
STL's container annotations, because vcpkg's libraries are not annotated. It also builds without the fake stack for
use-after-return, because with that, a throw from inside a catch block crashes the MSVC runtime. The ASan runtime DLL
is copied beside the executables.

`windows-clang-ubsan` runs every UBSan check but vptr: clang's vptr runtime (`clang_rt.ubsan_standalone_cxx`) is
built with the static C runtime, and a /MD build cannot link it (/failifmismatch RuntimeLibrary). The original units
declare no virtual function, so what vptr would check is the port's own class code.

MinGW (`windows-mingw-gcc`, `windows-mingw-gcc-release`, i686) uses the overlay triplet `x86-mingw-static` (see
"vcpkg overlay"). The first configure builds every MinGW dependency from source; openssl alone takes about 20 minutes
at two jobs, so on a slow machine build it once on its own (`vcpkg install openssl:x86-mingw-static --classic
--overlay-triplets=cmake/vcpkg-overlay/triplets`) and the manifest install restores it from vcpkg's binary cache.

A fault never opens a window (`server/src/app/Seh.h`): the debug CRT's reports go to stderr, the MSVC STL's checks
(`_MSVC_STL_USE_ABORT_AS_DOOM_FUNCTION`) and the CRT's invalid-parameter checks end in `abort()`, which exits with
code 3 without a message box or Windows Error Reporting dialog.

The presets turn on all of the server's optional parts:

- vcpkg features `server;mysql;tls;tools;tests` (`tools`: what the host tools' library, `tools/lib`, uses: libsodium,
  toml++, zlib and brotli);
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
  built server once per listener combination (and with `--mysql`, once on MariaDB), on 127.0.0.1 only. With
  `--dbtool <verity-dbtool>`, a folder without `data/endless_db.sqlite` gets one for the run, removed afterwards
  (`verity-check --root` runs it that way). It checks:
  - each listener's init reply;
  - the `status` line;
  - the documented failures for bad settings.
- **The packet tests.** Run `verity-flow packets --exe <verity-server> --dbtool <verity-dbtool> --root <server folder>`
  from the repository. Each file in `tests/server/packets/` scripts client packets and the server packets they
  must bring, on a fresh database. A file's `provenance` is `derived` (read from the original code, not yet
  trace-confirmed) or names a capture of the original server in `oracle-out/` (`--oracle DIR`); with a capture, the
  expected bytes come from it. The format is in `verity-flow packets --help`'s source, tools/flows/PacketTests.h.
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
  privilege 4, adding every `$` command). The usage line is at the top of tools/flows/FuzzFlow.h; each fault leaves an
  ASan report and the packets before it in the output folder.
  - `--version both` (or `0.3.29`) runs a mixed server and alternates 0.0.28 and 0.3.29K connections. It adds the
    0.3 pairs before the game, the 0.3 parsers' own payloads (the 0.3 item types held, titles, lookups, captcha
    answers, each with junk after its fields) and families 52 (BOSS) and 249 (CAPTCHA).
  - After each family the server must answer a new connection's init within 10 s, else the run records a hang.
    A packet that takes over 5 s (a new login included) is printed as `slow:`.
  - After each packet the connection must still answer (a refresh in the game, the recover button before it), or
    it is replaced by a new one, so no packet goes into a connection that has stopped listening. The packets after
    which one did are counted at the end (`silenced after`): still open, yet not answering. One the server closed
    is a drop, not counted. The fuzz connections answer the server's pings, so none is removed for missing them.
    The original's own silence: ACCOUNT NEW from a character in the game, with a name that exists or a wrong session
    code, sets `removing` without marking the list dirty (the AccountCreate result in Packets.cpp, as in 0.0.28).
    The connection then gets nothing, not even pings, and ignores what it is sent, until the third ping round
    after it removes it: within a minute at 20 s a round, 62 to 99 s measured on a debug build. Other players are
    answered as usual meanwhile.
  - `--short` is the gate's run: `verity-check --root` runs it as its `fuzz` stage (`--no-fuzz` leaves it out), and with
    `--sanitizers` against the asan build, whose reports fail it. It fuzzes the families the 0.3 work touches, from
    both clients, with every 0.3 payload and 2 of the random ones per family and action, in about twelve minutes:
    most packets end their connection, and each costs a new login.
    The longer run is the script without `--short`: every family and payload, with `--rounds`, `--seed` and
    `--families`, or fuzz.sh with the same options under ASan.
- **Memcheck of the tests that read what no code set** (SEMANTICS.md S-UNINIT). In the deps image,
  `server/docker/memcheck.sh TARGET TEST...` builds the `linux-clang` preset's TARGET (game_tests, world_tests)
  and runs each gtest filter on its own under valgrind's memcheck, its report in the output folder. Valgrind's
  `operator new` replaces the zeroed one, so a member no code sets reads as uninitialised and a zero-length block
  has no byte to read: the tests of A-UNINIT-4 to A-UNINIT-7 and A-NUL's missing pub files fail under it before
  their fixes and pass after, where their own runs pass either way. `REDZONE=128` finds a read well past a block
  (A-RELOADMAP). The usage is at the top of the script.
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

## The developer suite

    verity-test --only server                    # one build, every deterministic test; exit 0 or 1
    verity-test --only server -- --list          # what it would run; also --preset NAME and --jobs N (default 4)

The quick check a developer runs while working, from a fresh clone: the server half of `verity-test`
(tools/test/ServerHalf.h). It configures and builds the primary preset once (windows-clang, linux-clang, macos-clang),
and runs ctest on it. About 50 s on a built tree; a first build adds the compile. It needs `VCPKG_ROOT` and the
toolchain of "Requirements", and nothing else: no game data, no archive, no network, no port. The only processes it
starts are the build's own programs, on temporary folders (`programs_tests`, tests/server/app/programs_test.cpp):
verity-dbtool's init, import, export and verify, and verity-server making logs/ and stopping at its settings before it
opens a port. The half's last line is `server: OK (<seconds> s)` or
`server: FAILED: <step>`.

- `world_tests` is its core: the whole server in the test process (tests/server/world). TGUI is built as the server
  builds it (LoadMainForm, FormCreate) in a fresh folder under the test's working folder, connections are in-process
  fakes handed to the socket stand-in, the game timer fires when the test ticks it (each tick moves a fake clock on by
  15.625 ms), and the database is SQLite made from the schema. The tests send the clients' own packets and check the
  server's bytes.
- Decision: the world's pub files are written from records the tests author (tests/server/world/WorldData.h), in the
  layout the server's own loaders read, because the loaders need files (a missing one makes its loader try the next
  file number for ever) and the licensed game data must not be needed or copied.
- Left out, because they open a socket or start a process: the `Listeners`, `Proxies` and `SocketFixture` suites and
  `ConsoleDeathTest`. verity-check runs them on every preset.
- A test that needs an input it does not have prints `SKIPPED: <what>: needs <input>`, one line per input (for
  example the MariaDB backend's tests: `needs VERITY_TEST_MYSQL=host:port`); a skip that only another build can run
  says `needs another build (...)`.

docs/server/COVERAGE.md maps each ADAPTATIONS.md row and each server CHANGELOG item to its tests, in this suite and
in the gate; a row is never covered by a live flow alone.

The long gates stay the release gates: verity-check below (every compiler, the sanitizers, the live flows with
`--root`, the fuzzer, the lockstep replays).

## The check gate

The gate is `verity-check` (tools/check). It is built by a preset of its own, `windows-tools` (`linux-tools`,
`macos-tools`), into `build/<preset>/`, a folder no step of the gate builds, so it never has to relink the program
that is running it. Build it once, and again after a change under tools/:

    cmake --preset windows-tools
    cmake --build --preset windows-tools

Then, from the repository's root, every commit passes:

    build/windows-tools/tools/check/verity-check              # every compiler of this OS, Debug and Release
    build/windows-tools/tools/check/verity-check --quick      # the primary compiler only (Debug and Release)
    build/windows-tools/tools/check/verity-check --sanitizers --tidy

Every program it starts runs at the lowest CPU priority (Idle on Windows, nice 19 elsewhere). On Windows it loads the
Visual Studio environment (vcvars64) itself when it is not already loaded. The live stages (`--root`) run
`verity-flow` (tools/flows), built by the primary preset: `verity-flow account` is the password flow (the legacy
golden, argon2id, the upgrade at login), `verity-flow dbtool` the dbtool round trip and imports (with
`VERITY_TEST_MYSQL` for its MariaDB half), `verity-flow replay` the lockstep replays (`--replays`, from the hooks
build), and `verity-flow FLOW --help` gives a flow's options. `--help` prints the options; an option it does not take
exits 2 with them.

The lockstep replays (`--replays`) read the 0.0.28 archive's `GameServer` folder: `--archive DIR`, `VERITY_ARCHIVE`,
or `VERITY_GAME_DATA` naming a folder laid out as the 0.0.28 archive (its `GameServer`). `--replays` without one stops
the run, as does an archive that is named but has no `src/` (tools/check/tests/check_test.cpp tests it).

Two other outside inputs. `VCPKG_ROOT` must name a vcpkg checkout: without it verity-check stops at once ("set
VCPKG_ROOT to a vcpkg checkout"), before the format step, since every later step builds. `--oracle DIR` (default:
`oracle-out` next to the repository, outside the clone) holds the oracle captures; only the live stages read it
(`--root`: the packet tests' trace-confirmed files, and `--replays`).

## vcpkg overlay

`cmake/vcpkg-overlay/ports/vcpkg-boost` is the upstream `vcpkg-boost` helper port with one change: its directory
renames drop the trailing slashes (`file(RENAME "<dir>/" "<dir>.tmp/")`), which some Windows machines reject with
"The parameter is incorrect". `vcpkg-configuration.json` points vcpkg at the overlay. The overlay has no effect on any
package's content.

`cmake/vcpkg-overlay/triplets/x86-mingw-static.cmake` is vcpkg's community triplet with two additions:
`-D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00` (MinGW-w64 gcc's i686 default is older than Vista, so sqlite3's Windows VFS
finds no `GetTickCount64`; the server itself targets Windows 10) and `VCPKG_BUILD_TYPE release` (MinGW has one C
runtime for both configurations, so the Debug preset links the release libraries and each dependency builds once).

## Reproducible Windows builds

The clang-cl presets (`windows-clang`, `windows-clang-release`, the release packages' build) build reproducibly
(`cmake/VerityReproducible.cmake`): one commit built in two folders, at different times, gives the same
`verity-server.exe`, `verity-dbtool.exe` and PDBs, byte for byte, and no path of the source or build folder is in
them.

- `/clang:-ffile-prefix-map=<source folder>=.` (both separator forms) maps the folder in `__FILE__` and the debug
  information; `/clang:-fdebug-compilation-dir=.` and `/clang:-gno-codeview-command-line` keep the compiler's working
  folder and command line out of the debug information.
- `/Brepro` (compiler and linker): no timestamps; lld-link makes the PE timestamp and the PDB id from a hash of the
  PDB, so the PDB holds no folder either: `/pdbsourcepath:.`, and `verity_reproducible_imports()` (called by
  `server/CMakeLists.txt`) links the vcpkg libraries by a path relative to the build folder.
- `/pdbaltpath:%_PDB%`: the executable names its PDB by file name alone.

What stays: the libraries vcpkg builds keep their own strings. OpenSSL's error locations name its files under the vcpkg
root (`<vcpkg root>\buildtrees\openssl\...`), and its default folders (`C:\Program Files\OpenSSL`,
`C:\Program Files\Common Files\SSL`) are fixed. A build with a vcpkg in another folder differs only there. The
MSVC (`cl`), MinGW and Linux presets are not covered.
