# eo-verity client

The Endless Online 0.0.28 GameClient, from `endless-online-archive/0.0.x/0.0.28/GameClient`, built for the browser
(WebAssembly) and natively for debugging. The game code is the original. Only the platform under it is new (see
[docs/client/ARCHITECTURE.md](../docs/client/ARCHITECTURE.md)).

## Tools (user-level, no admin rights)

| tool | version | where (default) | how |
|---|---|---|---|
| emsdk | 7.0.1 | `C:/Tools/emsdk` (`VERITY_EMSDK`) | `git clone https://github.com/emscripten-core/emsdk C:/Tools/emsdk`, `git -C C:/Tools/emsdk checkout 7.0.1`, `python C:/Tools/emsdk/emsdk.py install 7.0.1`, `python C:/Tools/emsdk/emsdk.py activate 7.0.1` |
| LLVM | 23.1.5 | `C:/Tools/llvm-23.1.5` (`VERITY_LLVM`) | extract `clang+llvm-23.1.5-x86_64-pc-windows-msvc.tar.xz` from the LLVM GitHub release |
| Visual Studio | 2022 or 18, C++ workload | standard install | gives clang-cl the MSVC headers and libraries |
| CMake, Ninja | 3.28+ | on PATH | |
| Python | 3.12 | on PATH | emsdk's own installer (`emsdk.py`) runs on it |
| Node.js | 22+ | on PATH | `npm install --ignore-scripts` in `tests/e2e` (playwright-core only; it drives your installed Chrome or Edge) |

## Build

```
build/bootstrap/bin/verity-clientdev build web            # build/client-web-debug
build/bootstrap/bin/verity-clientdev build native         # build/client-native-debug (clang-cl)
build/bootstrap/bin/verity-clientdev build native --sanitize
build/bootstrap/bin/verity-clientdev build web --config Release   # build/client-web-release: the page a site serves
```

`verity-clientdev build web` writes the page and the program: `index.html`, `verity_client.js`, `verity_client.wasm` and
`verity-*.js`. `--client 0.3.29k` builds the 0.3.29K client instead, `--operator` the operator release and
`--play-lan` the LAN play build ([docs/OPERATING.md](../docs/OPERATING.md)). Every build runs its processes at Idle
priority. The tests need Node 22+ (`npm ci` in `tests/e2e/`) and an installed Chrome or Edge (`VERITY_BROWSER`
picks one).

## Toolchain probe

`client/probe/hello.cpp` proves JSPI, wasm exceptions, SDL3 and a binary WebSocket in one program:

```
cd tests/e2e && node probe.mjs ../../build/client-web-debug
```

It serves the build and an echo WebSocket on loopback ports the OS assigns, runs headless Chrome, and prints
`PROBE RESULT ok`.

## Game data

The game's data files are copyrighted and never committed. The asset step copies your own 0.0.28 client's `gfx/`,
`sfx/`, `mfx/`, `jbox/`, `data/`, `pub/`, `maps/`, `help/`, `screen/` and `config/` folders unchanged into `assets/`
at the repository root (gitignored), and takes the fonts from GDI on your machine into `assets/verity/fonts`:

```
build/bootstrap/bin/verity-clientdev build native --target verity_fontgen
verity-assets --from <your 0.0.28 client folder> [--text-quality nonantialiased]
verity-assets --fonts-only --server 127.0.0.1:<port>   # point setup.ini at a local server
```

`verity_fontgen` needs the LLVM above. `verity-assets` is built with the host tools
(`build/<preset>/client/tools/assets/`) and runs from the repository's root. It fills the gitignored `assets/`
folder: the data files unchanged, a manifest with a content hash for each file, the bitmap and start-up packs, `.br`
and `.gz` copies, the fonts and the music bank. `--server` writes a game server on this machine (`127.0.0.1` or
`localhost`) into
`assets/config/setup.ini`, changing only its `Host=` and `Port=` lines; `--site-server HOST:PORT` writes any other
host (a DNS name or an IPv4 address). Run the asset step again when the data changes (`--manifest-only` when only the
manifest and the compressed copies need it). The release's tools packages run the same step on Windows and Linux, with
fonts drawn from freely licensed ones ([docs/OPERATING.md](../docs/OPERATING.md), "Releases").

The gates and tests find your data through `VERITY_GAME_DATA`: a folder laid out as the original 0.0.28 source (not
included), `GameClient/src` holding the client's data folders and `GameServer` the server's, its `src/` the data. The
asset step takes `--from` instead, and `VERITY_SERVER_DATA`, `VERITY_ARCHIVE` and `--archive` name one folder each.
`verity-doctor --for all` (AGENTS.md, "First steps") lists every outside input and whether it is set.

## Checks

`build/bootstrap/bin/verity-clientdev check` is the client's gate. It runs:

- the format check and the source ledger;
- the native, sanitizer and web builds, with their unit tests;
- the toolchain probe and the presentation tests in headless Chrome.

End to end, `tests/e2e/` drives the real client against a local server in headless Chrome. The flows under
`tests/e2e/flows/` walk the features listed in [docs/client/FEATURES.md](../docs/client/FEATURES.md). The server's
gate is `verity-check` ([docs/server/BUILD.md](../docs/server/BUILD.md), "The check gate").

## Run natively

```
build/bootstrap/bin/verity-clientdev build native --target verity_client
build/client-native-debug/verity_client.exe assets
```

The window is SDL's offscreen one.

## Run in a browser

```
build/bootstrap/bin/verity-clientdev build web --config Release --target verity_client
cd tests/e2e && node client.mjs ../../build/client-web-release --server --steps-file flows/new-player.steps
```

`client.mjs` serves the build and `assets/` on a loopback port the OS assigns, opens the page in headless Chrome,
waits for the game to start, plays `--steps` (`click:x,y`, `type:text`, `key:Tab`, `wait:ms`, `shot:name`,
`log:text`) and saves canvas screenshots in `out/e2e/`. `--server` first starts the repository's `verity-server`
(`VERITY_SERVER_BIN`, default its `windows-clang` build) in a fresh `out/e2e/server-root` with SQLite, the WebSocket
listener only, on 127.0.0.1 and a port proved free; the page gets a `setup.ini` pointing there, and the run stops
that one PID at the end. `--server-setting section.key=value` adds to its config/verity.ini, `--password-hash
legacy|argon2id` sets `[security] password_hash` (argon2id also runs `verity-dbtool upgrade-schema`), and
`--server-reuse` keeps the last run's database. `tests/e2e/flows/` holds the step files: `new-player.steps` (account,
login, character, into the game) and `enter-game.steps` (an existing player, with `--server-reuse`). The page (`client/web`) downloads the files listed in `assets/verity/manifest.json` into `/game`, keeps
`config/` and the registry stand-in in IndexedDB (`/persist`), then starts the program. `VERITY_EXIT_AFTER_MS=<ms>` closes the program after that long and
`VERITY_SCREENSHOT=<file.bmp>` saves the last frame, for unattended runs.
