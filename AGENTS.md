# AGENTS.md

Instructions for a coding agent (or a new contributor) working in this repository. Everything named here is in the
repository; where a step needs something that is not, this file says so.

## First steps

First CMake and a C++ compiler, the bootstrap build's only needs:

- **Windows:** `winget install Kitware.CMake`, and Visual Studio 2022 or 18 with the C++ workload.
- **Linux:** Debian or Ubuntu: `sudo apt-get update && sudo apt-get install -y cmake g++ make`. Fedora:
  `sudo dnf install -y cmake gcc-c++ make`. Arch: `sudo pacman -S --needed cmake gcc make`.
- **macOS:** `xcode-select --install`, then `brew install cmake`. macOS builds from source only, checked by CI
  (`.github/workflows/macos.yml`); there is no macOS package.

Then, on every system:

```
cmake --preset bootstrap                 # verity-doctor and verity-test: needs only CMake and a C++ compiler
cmake --build --preset bootstrap
build/bootstrap/bin/verity-doctor       # what verity-test needs: present, missing or the wrong version, how to get it
build/bootstrap/bin/verity-test         # the developer suite: build once, every deterministic test, one summary
```

Run them from the repository's root. The bootstrap build needs no vcpkg, Ninja or `PATH` setup (Visual Studio
finds its own compiler), so it works on a fresh clone; rebuild it after a change under `tools/`. `verity-doctor`
gives each missing tool's exact install command for the system: winget on Windows; apt, dnf or pacman on Linux (by
the os-release file); Homebrew on macOS. On Linux and macOS it also prints one line that installs every missing
package: run that first, then its clone steps (vcpkg, emsdk), then run `verity-doctor` again. `verity-test`
needs no game data and no browser. A first run builds the server and the client's test programs,
then runs every test. On Windows the client's tests build natively, both game trees in one tree, test programs
only (`verity-clientdev build --client both --tests-only`). `--web` also builds them with Emscripten and runs them under
node. They are the same tests, so nothing runs only on the web, and the client gate and the release run them anyway.
Elsewhere the web build is the client's C++ suite.

Measured cold on a 12-core Windows machine, at idle priority, with builds held to 4 jobs and vcpkg's binary cache
already filled: the server half took 5 minutes and the client half 6, about 11 minutes in all. Builds use every core
unless `VERITY_BUILD_JOBS` or `verity-clientdev build --jobs` says otherwise. A later run rebuilds only what changed and
takes about 2 minutes. The builds print as they go.

To split a run, use `--only server` or `--only client`, and pass the client's options after `--` (`--web`,
`--no-native`). The run ends with every skip and its reason. Green here is the floor for every change.

- **Network, once.** The first build fetches its pinned, hash-checked sources: vcpkg's packages for the server,
  SDL3 and doctest for the client (`client/cmake/SDL3.cmake`, `client/cmake/Testing.cmake`), emsdk's SDL3 port for
  the web build. After that no step uses the network.
- **Windows: a short checkout path.** SDL3's object paths are long, and a checkout path of about 130 characters
  fails the native build with "path too long". Keep the checkout path under 80 characters (`verity-doctor` checks it).
- **The server half needs vcpkg** (`VCPKG_ROOT`) and `clang-cl` on `PATH` (the client's LLVM bin will do); without
  them it stops at once. Set both in your system or shell profile so every shell has them. `verity-check` loads
  the Visual Studio environment itself, so no "Native Tools" prompt is needed.
- **`verity-test` checks the tools before it configures anything.** A missing one (such as `clang-cl` not on
  `PATH`) stops the run with `verity-doctor`'s exact fix. A build folder whose CMake cache names a compiler that no
  longer resolves also stops it; rerun with `--fresh` to remove that cache and configure from the start.
- **Warnings are expected.** The client build prints many warnings, mostly from the original-derived trees and the
  stand-ins' headers (`-Wmismatched-tags` and the like). New code must not add any.

Next steps (each needs your own copy of data this repository never holds):

1. **Play locally with your own 0.0.28 data.**
   1. Build the server: `cmake --preset windows-clang-release && cmake --build --preset windows-clang-release`
      (Linux: `linux-gcc-release`).
   2. Build the page and the fonts: `build/bootstrap/bin/verity-clientdev build web --config Release` and
      `build/bootstrap/bin/verity-clientdev build native --target verity_fontgen`.
   3. Make the site's data: `build/windows-clang-release/client/tools/assets/verity-assets --from <your 0.0.28 client
      folder> --server 127.0.0.1:<ws port>`.
   4. Start the server and serve the page by docs/OPERATING.md, "Run".
2. **Work on 0.3.29K.**
   1. Build its trees: `build/bootstrap/bin/verity-clientdev build web --client 0.3.29k` (and `native --client
      0.3.29k`).
   2. Make its data: `build/windows-clang-release/client/tools/assets/verity-assets --version 0.3.29k --from <your
      0.0.28 client folder> --update <your 0.3.29K release folder>`.
   3. Follow docs/OPERATING.md, "Choosing a game version", for the server and site settings.

## What this project is

EO Verity is the original Endless Online 0.0.28 server and client, rebuilt on modern compilers and playable in the
browser, with a second client, 0.3.29K (the last 0.3 build), beside it. Its slug is `eo-verity`; in code it is
`verity` (the `verity::` namespace, `VERITY_` settings, the page's `verity-` scripts). **The original's behaviour is
the spec**, even where it looks like a bug. In this repository the original is:

- the original-derived trees, `server/src/game/` (the 0.0.28 GameServer's units), `client/game/` (the 0.0.28
  GameClient) and `client/game-0.3.29k/` (the 0.3.29K GameClient);
- and the ledgers that record every line in which those trees differ from the archived originals:
  `docs/server/adaptations.ledger`, `client/game/adaptations.json` and `client/game-0.3.29k/adaptations.json`,
  each id explained in `docs/server/ADAPTATIONS.md` or `docs/client/ADAPTATIONS.md`.

The archived originals themselves are not in the repository. To prove what the original does:

- read the original-derived code and cite `file:line` in it;
- check the ledger to see whether that line is the original's or an adaptation (a ledger hunk shows both texts).

Never trust memory, a name, or a comment over the code.

Everything else is ours: the platform stand-ins (`platform/`, `compat/core/`, `server/vcl/`) that give the game code
the VCL, DirectX, Win32 and Borland runtime it was written against; the new features (`client/adapt/`,
`server/src/v03/`, `server/src/resume/`, `server/src/versions/`, `server/src/security/`); the page (`client/web/`); the
tools and tests.

## Repository map

| path | what | origin |
|---|---|---|
| `server/src/game/` | the 0.0.28 GameServer units | original, ledgered |
| `server/src/{app,db,net,resume,security,versions,v03,tools}` | runtime, database, listeners, new features, dbtool | ours |
| `server/vcl/`, `compat/core/` | VCL, BDE, ScktComp stand-ins; `verity_port.h` is the game code's door to settings | ours |
| `server/config/verity.example.ini`, `server/sql/` | every operator key, commented; the schemas | ours |
| `client/game/`, `client/game-0.3.29k/` | the two GameClients, each with its `adaptations.json` | original, ledgered |
| `client/adapt/` | client features the game code calls through one ledgered line (draw rate, reconnect, prefetch, 0.3.29K fixes, others' TP) | ours |
| `platform/` | VCL, TDx/DirectX, Win32, Winsock stand-ins over SDL3 and the browser | ours |
| `client/web/` | the page: loader, touch, controls, settings, presentation, service worker | ours |
| `client/tools/` | `assets/` (verity-assets, verity-soundfont, verity-egfpatch) | ours |
| `presets/0.0.28/`, `presets/0.3.29k/` | drop-in server fragment and site files per client version | ours |
| `tools/` | the C++ developer tools, one folder each (`tools/doctor/`, `tools/client/` (verity-clientdev: the client's build, gate, ledger and generators), `tools/test/`, `tools/check/`, `tools/release/` and the rest) | ours |
| `tests/client/`, `tests/server/` | unit tests (client: doctest; server: GoogleTest), packet scripts, golden files | ours |
| `tests/e2e/` | the browser harness: `client.mjs`, `mobile.mjs`, `tests/e2e/flows/*.steps`, `tests/e2e/unit/*.test.mjs` | ours |
| `tests/tools/` | the world tool's tests (`tests/tools/cpp/`: `worldtool_tests` on its code, `worldtool_program_tests` on the built program) and its fixture worlds (`world_fixture.h`; `verity-worldfixture` writes them as folders) | ours |
| `tests/migration/` | the fresh-agent migration test: its prompts, expected results and `migration_tests` (the harness is `verity-flow migration-sandbox`, `migration-scripted` and `migration-accept`) | ours |
| `docs/` | architecture, adaptations, semantics, quirks, config, schema, plans | ours |

What changes together:

- `compat/core/` is built into both the server and the client: a change there runs both halves of `verity-test`.
- A server key lives in four places: its code, `server/config/verity.example.ini`, `docs/server/CONFIG.md`, and the
  preset fragments (`presets/*/verity.ini.fragment`). A site key goes in `presets/*/setup.ini` and
  `docs/client/SETUP_INI.md`.
- The seamless reconnect spans `docs/server/PROTOCOL-EXT.md`, `server/src/resume/`, `platform/src/net/Resume.cpp`
  and `client/web/verity-loader.js`: change them together.
- Cache and storage names in `client/web/verity-loader.js` and `verity-sw.js` are what a 1.0.0 site already holds.
  The `compat` stage checks them; never rename one without a migration (ADAPTATIONS.md, "The browser storage's
  names").

## Build, test, gate

| what | command | needs |
|---|---|---|
| developer suite | `build/bootstrap/bin/verity-test` (the `bootstrap` preset builds it and `verity-doctor`) | tools only |
| server build | `cmake --preset windows-clang` (or `linux-clang`, `-release` for operators), `cmake --build --preset ...`, `ctest --preset ...` | vcpkg (`VCPKG_ROOT`) |
| server gate | `build/windows-tools/tools/check/verity-check --quick` (one compiler; built by the `windows-tools` preset, docs/server/BUILD.md "The check gate"), without `--quick` every compiler of the OS, `--sanitizers` adds ASan and UBSan, `--tidy` | tools; the ledger step needs the archived GameServer source |
| server live stages | `verity-check --root <server folder>` (`--no-fuzz` leaves out the fuzzer's short run, about twelve minutes) | a server folder with the game's data |
| client build | `build/bootstrap/bin/verity-clientdev build native|web [--client 0.3.29k] [--config Release] [--sanitize]` | LLVM, Visual Studio (native); emsdk (web) |
| client gate | `build/bootstrap/bin/verity-clientdev check [--only a,b] [--skip a,b]` | tools; inventory, ledger and compat need outside inputs |
| release | `build/windows-tools/tools/release/verity-release [--no-linux]` (built by the `windows-tools` preset), then `--verify PACKAGE...` | Docker for the Linux package |

The first configure of a server preset builds the vcpkg dependencies, which takes a long time. After that a Debug
build takes minutes. All builds and gates run their children at the lowest CPU priority.

### Inputs from outside the repository

Some stages need input that no clone has. You supply it. An agent must never search the machine for it, download it,
or make up a stand-in for it.

| input | what | used by | without it |
|---|---|---|---|
| `VERITY_GAME_DATA` (or `--archive`, `VERITY_ARCHIVE`) | a folder laid out as the 0.0.28 archive: `GameClient/src`, `GameServer/src` | both ledgers, the client inventory, `verity-assets`, the server's live stages, the browser flows | client gate: `SKIPPED: needs ...` per stage, last line names them; server gate: `ledger SKIPPED`, ends `check: OK (skipped: ledger)` |
| `VERITY_ARCHIVE_03` (or `--archive-03`) | the archived 0.3.29K client's `GameClient/src` | the 0.3.29K halves of inventory and ledger | those halves skipped, as above |
| `VERITY_GAME_DATA_03` (or `--update`) | the 0.3.29K release's files | `verity-assets --version 0.3.29k` | no 0.3.29K site |
| `VERITY_RELEASE_1_0_0` (or `--release-1.0.0`) | the EO Verity 1.0.0 packages and `SHA256SUMS` | the client gate's `compat` stage | `compat SKIPPED` |
| `--oracle` | captures of the original server's runs (default: an `oracle-out` folder beside the checkout) | the packet tests that name a capture, and `--replays` | see `docs/server/BUILD.md`, "The packet tests" |
| `--root` | a server folder with the game's data | the server's live stages, `verity-flow v03` among them | not run (opt-in) |
| `VERITY_TEST_MYSQL` (`host:port`, with `VERITY_TEST_MYSQL_USER`, `VERITY_TEST_MYSQL_PASSWORD`) | a throwaway MariaDB or MySQL server | the database suite's mysql half | `SKIPPED: 15 tests (...): needs VERITY_TEST_MYSQL=host:port` |
| `VERITY_ASSETS` | a folder with your own 0.0.28 client data (its gfx folder) | one client test that parses every bitmap of the real `.egf` files | `SKIPPED: 1 case(s) in client_tests: ...` |

A path that is given but does not exist fails the run; only an input that was never given is skipped. A skip is
never a pass for the thing skipped: a change to an original-derived tree is not done until the ledger stage has run.

## Changing original-derived code

1. **Prefer not to.** Put new behaviour in our code (`client/adapt/`, `server/src/v03/`, the stand-ins) and call it
   from the smallest change that can call it: often one line.
2. **Ledger every hunk.** Client: `build/bootstrap/bin/verity-clientdev ledger --archive <GameClient/src> --record
   A0NN=<file>` (`--tree game-0.3.29k` for K), then add the `| A0NN | ...` row to `docs/client/ADAPTATIONS.md`. Server:
   add the hunk under `@@ <file> <id>` to `docs/server/adaptations.ledger` and the row to `docs/server/ADAPTATIONS.md`.
   A row says what, why (what forces it), original vs new, and its test.
3. **Mark the evidence.** Every claim about the original, in docs and comments: **[code]** (with file and function),
   **[notes]** (the published patch notes), or **[inferred]** (our reading, proved by neither). See
   `docs/VERSIONS_PLAN.md`, "Evidence marks".
4. **Decide the default.** A fix of an original bug is a separate change, off by default, with a key in
   `server/config/verity.example.ini` and `docs/server/CONFIG.md` (example: `refused_step_refresh`, A-STEPSYNC).
   Always-on changes are recorded decisions: security (A-SQLTEXT), lost data (A-BANROW, A-BANKEEP), or what
   undefined behaviour forces (A-ITERERASE, A-TILEBITS).
5. **Keep 0.0.28 byte-identical.** A 0.0.28 connection must get exactly the bytes the original sent, unless the change
   is a recorded security fix. `verity-flow replay` proves it against traces of the original. The
   client gate's `compat` stage proves that a 1.0.0 install upgraded with its own settings runs unchanged.

A bug worth an adaptation: security, lost data, or something a player clearly hits (`docs/QUIRKS.md` lists what is
kept and why). A quirk is kept: the server's silent ACCOUNT NEW refusal and its ping-out
(`docs/server/BUILD.md`, the fuzzer's "original's own silence"), the npc's click box taking a left click meant for a
walk (`client/game/Sys_mouse.cpp`, `tests/e2e/lib/tiles.mjs` `npcTakesClick`), the repeated-query drop (S-DBDEDUPE).

## Recipes (copy the example)

- **A server setting.** Follow `[v03] item_lookup`:
  - its field in its section's struct (`[v03]`: `V03Settings` in `server/src/versions/Versions.h`; the other
    sections: `server/src/app/Settings.h`), the key list in Settings.h's header comment, and its setter in `keys()`
    in `server/src/app/Settings.cpp`, with `parseBool` or `parseRange`;
  - the accessor in `server/vcl/verity_port.h` and `server/vcl/PortVersions.cpp`, and its one call site
    (`server/src/v03/V03Packets.cpp`);
  - the key, commented, in `server/config/verity.example.ini`, and in a preset's `verity.ini.fragment` and
    `README.txt` when the preset sets its siblings (`presets/0.3.29k/`);
  - its row in `docs/server/CONFIG.md`, and for a ranged key its line in the start-up error table;
  - the ADAPTATIONS row of the feature it switches, and `docs/VERSIONS_PLAN.md` 3.1's switch list for `[v03]`;
  - `tests/server/app/settings_test.cpp` (in the developer suite), and the behaviour in `verity-flow v03`
    (tools/flows/V03Flow.cpp) (a live stage: it needs `verity-check --root` and game data);
  - a CHANGELOG line (see "Hard rules" for where it goes).
  - Red before green: write the test and the struct field first, then run the server half. The new test fails, and
    so do the tests that read the example ini and the presets (`TheExampleFileIsTheDefaults` and the like) once
    those files have the key. Then write the code, and they pass.
  - To prove the behaviour itself inside the developer suite, add a case to `tests/server/world/` (the whole server
    in the test process, on our own authored world: see `account_test.cpp`) where its helpers reach it. Otherwise it
    is a live stage's job, which is a release gate.
- **A 0.3 server packet pair.**
  - The handler goes in `server/src/v03/V03Packets.cpp`, reached from the one A-V03-PAIRS hunk in `Packets.cpp`.
  - The script goes in `tests/server/packets/v03_pairs.json` (`verity-flow packets`, tools/flows/PacketTests.cpp).
  - Add the pair to the fuzzer (`verity-flow fuzz`, tools/flows/FuzzFlow.cpp) and to `docs/VERSIONS_PLAN.md`, section 2.
- **A client adaptation.** Follow A029:
  - one added line in `client/game-0.3.29k/Ctrl_game.cpp`, recorded with `verity-clientdev ledger --record`;
  - its row in `docs/client/ADAPTATIONS.md`;
  - its test in `tests/client/game/HunkTest03.cpp`;
  - its line in `docs/client/TEST_COVERAGE.md`.
- **A page behaviour.**
  - The code goes in `client/web/verity-*.js`, with a row in `docs/client/ADAPTATIONS.md`, "Browser page and
    build options".
  - Add a node unit test under a fake clock in `tests/e2e/unit/` (see `touch-timing.test.mjs`).
- **An e2e flow.** Copy `tests/e2e/flows/enter-game.steps`.
  - Act, then wait for the reply with `packet:in FAMILY ACTION@SECONDS` (grammar: `tests/e2e/lib/session.mjs`).
  - Run it with `node client.mjs <build> --server --steps-file flows/<name>.steps` from `tests/e2e/`.
  - The flows need game data: they are a release gate, not the developer suite.
- **A release-package file.**
  - Add it to its package's allow-list in `tools/release/Release.cpp`, with a `Since` entry for the version it
    starts in (see `kPresetReadme`).
  - Add a check to `tools/release/tests/release_test.cpp`.

## Testing norms

- Wait for a reply, never a fixed sleep: an e2e step waits on the packet (`packet:`) or the state (`at:`), and a unit
  test drives a fake clock. A `wait:` only lets the original's own animation finish.
- No flaky tests. A test that fails once is a bug to find, not a rerun.
- Take npc positions from the server's own packets, never from where they were: npcs wander, and a tile next to
  one, or inside its click box, is not free (`tests/e2e/lib/tiles.mjs`).
- Live test servers run at below-normal priority, never Idle. An Idle server on a busy machine answers seconds late
  and refuses steps the client already showed (docs/OPERATING.md, "Run").
- Bind only loopback, on ports the OS assigns or a test has proved free. Each test leaves no files behind
  (`verity-test`'s client half checks its temporary folder).
- The standard of proof: a test that fails on the old code and passes on the new.

## Traps this code has already hit

- **BCB5 is not Emscripten.**
  - `clock()` counts in BCB5's units (ADAPTATIONS.md, "BCB5's clock()").
  - VCL objects are zero-filled, plain `new` is not (client SEMANTICS.md 8 and 25; server S-UNINIT).
  - A function that falls off its end traps in wasm (A007, A008).
  - Backslash paths are not separators (A028).
  - A field the constructor never set is garbage (A029).
- **The page replays input at the program's own times** (`platform/src/legacy/Forms.cpp`, `KeyPacing.h`). A page
  that stalls between a key's down and up can repeat it. `client/web/verity-touch.js` therefore sends each keyup
  right after its keydown, and decides tap, drag or long press by the events' timestamps, never by when a timer
  ran (`tests/e2e/unit/touch-timing.test.mjs`).
- **The server is single-threaded and timed.** A starved server drops ticks and silently refuses actions. The
  database queue drops a repeated query of the same player and kind (S-DBDEDUPE). A connection marked `removing`
  without a dirty list hears nothing until its ping-out (`docs/server/BUILD.md`, the fuzzer).
- **The 0.3.29K client has its own rules.** Its name box keeps up to two capitals, so name lookups must ignore case
  (A-V03-NAMES; `tests/e2e/lib/seed.mjs`). Its create limits come from LOGIN CONFIG (`[v03]` in CONFIG.md).
- **Storage is per client.** Each client mounts its own IndexedDB folder (ADAPTATIONS.md, "Each client's own
  persistent folder"), and 0.0.28 keeps 1.0.0's names. Resume tokens are session state: `verity-dbtool export` leaves
  them out.
- **Tests.** A connection can be open but no longer answering (the fuzzer re-checks it after each packet). Separate
  Playwright pages do not share storage unless they share a context.

## Why it is this way (do not "fix")

- **One server binary.** It reads each connection's version from its first packet; `[game] clients` picks what it
  serves (A-VERSIONS, `docs/VERSIONS_PLAN.md` 3.1).
- **A separate 0.3.29K page** (the web package's `site-0.3.29k` folder). Each client is its own wasm with its own
  data and cache (VERSIONS_PLAN 3.2, 3.3).
- **`password_hash` defaults to legacy** when the key is absent. A 1.0.0 database and its settings keep working; the
  example ini turns argon2id on (A-PWHASH).
- **Switches default to the original's behaviour** for the client in question; fixes are opt-in (point 4 above).
- **Original-derived files keep their includes and their text.** A hunk adds only what it uses.
- **History is not rewritten.** Fix a mistake with a new commit.

## Hard rules

- Never commit, ship or publish licensed data: the game's data files, the fonts the game names, the music bank, the
  TDx library, or anything derived from them. `.gitignore` and the release deny-list (`tools/release/Release.cpp`)
  back this up, but they are not a licence check.
- No SQL text built from client input without `SqlText` (`server/vcl/verity_sql.h`) or bound parameters
  (`docs/server/SQL_AUDIT.md`).
- Version: SemVer. `VERSION` is the one source. `vcpkg.json`'s `version-string` and the newest `## X.Y.Z` heading in
  `CHANGELOG.md` must agree (`tools/release/tests/release_test.cpp`, ReleaseVersion). Changelog entries are written for
  operators. New entries go under `## Unreleased` at the top (add it if the newest heading is a version); the version
  commit renames it and bumps `VERSION` and `vcpkg.json` together. Never add to a released version's section.
- Lines are at most 120 columns. New C++ passes `clang-format` (the gates' format stage).

## Done means

1. `verity-test` is green.
2. Every release gate the change touches has run with its inputs:
   - the server gate with its ledger for `server/src/game/`, and with `--root` for live behaviour;
   - the client gate's `ledger` and `inventory` for `client/game*/`;
   - `compat` for anything a 1.0.0 site or server sees;
   - the e2e flows for what a player sees;
   - `verity-release --verify` for packaging.
3. A changed original-derived line has its ledger hunk and its ADAPTATIONS row; a new setting has its CONFIG.md row
   and its example-ini line; an operator-visible change has its CHANGELOG line.
4. The report gives the evidence: the commands run, their last lines, the test that failed before and passes now,
   and every stage that was skipped and why.

## Deeper documents

- `ARCHITECTURE.md`, `docs/client/ARCHITECTURE.md`, `docs/server/ARCHITECTURE.md`: how the parts fit.
- `docs/client/ADAPTATIONS.md`, `docs/server/ADAPTATIONS.md`: every difference from the original, with its test.
- `docs/client/SEMANTICS.md`, `docs/server/SEMANTICS.md`: the platform behaviour the stand-ins keep.
- `docs/QUIRKS.md`: the original bugs kept on purpose.
- `docs/server/CONFIG.md`, `docs/client/SETUP_INI.md`: every setting.
- `docs/server/SCHEMA.md`, `docs/server/PROTOCOL-EXT.md`, `docs/server/BUILD.md`: database, protocol additions,
  server build and gate.
- `docs/VERSIONS_PLAN.md`: the 0.3.29K design, its evidence marks and its open questions.
- `docs/client/TEST_COVERAGE.md`: which test covers each client adaptation.
