<p align="center"><img src="branding/readme-banner.svg" alt="EO Verity" width="100%"></p>

# EO Verity

The original Endless Online server and client (0.0.28), rebuilt on modern compilers and playable in the browser.

- `server/`: the 0.0.28 GameServer, ported from C++Builder 5 to CMake and standard C++. It runs on Windows, Linux and
  Docker, with SQLite or MariaDB/MySQL, and listens on the original TCP port and on a WebSocket port for the browser.
- `client/`: the 0.0.28 GameClient, compiled to WebAssembly with Emscripten (and natively, for tests). The game's own
  code is the original's; only the platform under it is new.
- `platform/`, `compat/core/`: the stand-ins for what the original was written against (VCL, DirectX, Win32, the
  Borland runtime).

The source of record is the 0.0.28 archive (`endless-online-archive/0.0.x/0.0.28`). Every difference from it is
listed with its reason and its test in [docs/server/ADAPTATIONS.md](docs/server/ADAPTATIONS.md) and
[docs/client/ADAPTATIONS.md](docs/client/ADAPTATIONS.md). [ARCHITECTURE.md](ARCHITECTURE.md) describes how the parts
fit together; [PLAYING.md](PLAYING.md) is for players.

The project is EO Verity (slug `eo-verity`); in code, `verity` (`verity::`, `VERITY_`, `verity-*.js`).

## Requirements

- Server: CMake 3.25+, Ninja, vcpkg (`VCPKG_ROOT`), clang 20+ (clang-cl on Windows, on `PATH`), MSVC or gcc.
  Details in [docs/server/BUILD.md](docs/server/BUILD.md).
- Client: Emscripten 7.0.1 (`VERITY_EMSDK`, default `C:/Tools/emsdk`), LLVM 23.1.5 for the native and check builds
  (`VERITY_LLVM`, default `C:/Tools/llvm-23.1.5`).
- Data: your own copy of the 0.0.28 client's data (`gfx/`, `sfx/`, `mfx/`, `jbox/`, `data/`, `pub/`, `maps/`,
  `help/`, `config/`) and of the GameServer's folder (`config/`, `maps/`, `pub/`, `quests/`). Neither is in the
  repository. The gates and tests find them through `VERITY_GAME_DATA`, a folder laid out as the 0.0.28 archive
  (`GameClient/src` holding the client's data folders, `GameServer` the server's, its `src/` the data); the asset
  step takes `--from` instead, and `VERITY_SERVER_DATA`, `VERITY_ARCHIVE` and `--archive` name one folder each.
- Tests: Node 22+ (`npm ci` in `tests/e2e/`) and an installed Chrome or Edge (`VERITY_BROWSER` picks one).

## Build

The server, as a release build (on Linux, `linux-gcc-release` or `linux-clang-release`):

```
cmake --preset windows-clang-release
cmake --build --preset windows-clang-release
ctest --preset windows-clang-release
```

The client, for the browser, with two programs the server's build also makes: `verity-clientdev`
(`build/windows-clang-release/tools/client/`) and `verity-assets` (`build/windows-clang-release/client/tools/assets/`):

```
verity-clientdev build web --config Release        # into build/client-web-release
verity-assets --from <0.0.28 client folder> --server 127.0.0.1:<ws port> --map-index <server>/maps
```

`verity-clientdev build` writes the page and the program: `index.html`, `verity_client.js`, `verity_client.wasm` and
`verity-*.js`. `verity-assets` fills the gitignored `assets/` folder: the data files unchanged, a manifest with a
content hash for each file, the bitmap and start-up packs, `.br` and `.gz` copies, the fonts and the music bank.
`--server` writes a game server on this machine (`127.0.0.1` or `localhost`) into `assets/config/setup.ini`, changing
only its `Host=` and `Port=` lines; `--site-server HOST:PORT` writes any other host (a DNS name or an IPv4 address).
Run the asset step again when the data changes (`--manifest-only` when only the manifest and the compressed copies need
it).

From this repository the fonts are drawn from the machine's own Windows fonts by `verity_fontgen`, so build it first
with `verity-clientdev build native --target verity_fontgen` (which needs LLVM, above); the release's tools
packages run the asset step with fonts drawn from freely licensed ones (below).

`verity-clientdev build native` builds the native client and its tests. Both builds run every process at
Idle priority.

## Run

1. Start the server from the GameServer folder:

   ```
   mkdir data
   verity-dbtool init data/endless_db.sqlite
   cp <repo>/server/config/verity.example.ini config/verity.ini      # optional: every key has a default
   verity-server
   ```

   The programs are in `build/windows-clang-release/server/` (Linux: `build/linux-gcc-release/server/`). The server
   listens on server.ini's TCP port and on WebSocket port 8079. Type `status` or `shutdown` at its console.

   Run it at normal or below-normal priority, not Idle. On a busy machine an Idle server's timer and packet reads
   fall seconds behind: measured on one core 70% loaded by a below-normal program, its answers to walks and attacks
   came up to 4.3 s late (median 61 ms, against 9 ms unloaded). Walks then fail on npcs the client has not seen move
   yet, so the player is shown where the server does not have them, and damage shows several swings late.

2. Serve the page. Serve the page's files from the build folder (`index.html`, `verity-*` and `verity_client.*`;
   not the rest of the folder, which holds CMake's files and the tests) as the site root, and the `assets/` folder
   at `assets/`, from any static HTTP server that answers Range requests. Optional extras:
   - a server that sends `FILE.br` or `FILE.gz` for the matching `Accept-Encoding` saves most of the download;
   - a server that accepts `POST crash-log` receives the page's crash reports.

3. Open the page in a current Chrome, Microsoft Edge or Firefox, or Safari 27+ (iOS 27): the game needs WebAssembly
   JSPI (Chrome and Edge 137+, Firefox 153+). An older browser shows a message naming these instead of the game. The
   tests run on Chrome; `VERITY_BROWSER_ENGINE=firefox` runs an e2e session in Playwright's Firefox instead (`node
   node_modules/playwright-core/cli.js install firefox` in `tests/e2e/` once; not the throttles or `--host-map`).

## Play on a phone on the same network

```
verity-clientdev build web --config Release --play-lan    # into build/client-web-release-play
```

The play build connects to a private or link-local IPv4 address (10/8, 172.16/12, 192.168/16, 169.254/16), so a
phone on the same network can play against a server bound to this machine's LAN address. Point setup.ini at that
address (`verity-assets --site-server 192.168.x.y:8079`) and serve the page on the same address.

## Run a private server for players

The operator release is the client a private server's site serves to its players:

```
verity-clientdev build web --config Release --operator    # into build/client-web-release-operator
```

It differs from the other builds in one thing: its connection guard dials whatever host the site's `setup.ini` names,
a DNS name or an address, on any port but 8078 (the author's own service and the official servers' port, refused by
every build). It keeps no test hooks. Everything else is configured, not built in:

1. **Where the server is.** `assets/config/setup.ini`, in the original's format: `Host=eo.example.org` and
   `Port=443` (or the server's own `ws_port`). The page reads `config/` fresh on every visit.
2. **How the page reaches it.** The scheme follows the page: an `https://` page dials `wss://`, an `http://` page
   dials `ws://` (a browser refuses `ws://` from an https page anyway, so there is no setting for it). A default
   port is left out of the URL (443 for wss, 80 for ws). The path is `server.path` in `verity-site.json` (below),
   `/` by default.
3. **TLS.** Serve the page over https, then either:
   - end TLS in a reverse proxy in front of both the page and the game (the usual setup). nginx:

     ```
     server {
         listen 443 ssl;
         server_name eo.example.org;
         ssl_certificate     /etc/letsencrypt/live/eo.example.org/fullchain.pem;
         ssl_certificate_key /etc/letsencrypt/live/eo.example.org/privkey.pem;
         root /srv/verity/client-web-release-operator;   # assets/ inside it, or an alias
         location /game {
             proxy_pass http://127.0.0.1:8079;
             proxy_http_version 1.1;
             proxy_set_header Upgrade $http_upgrade;
             proxy_set_header Connection "upgrade";
             proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
             proxy_read_timeout 1h;
         }
     }
     ```

     Caddy does the same with `reverse_proxy /game 127.0.0.1:8079` beside `file_server`, and gets the certificate
     itself. The server then has `ws_bind = 127.0.0.1`, `ws_path = /game` and `trusted_proxies = 127.0.0.1`
     ([docs/server/CONFIG.md](docs/server/CONFIG.md), "Behind a proxy"); the site has `Host=eo.example.org`,
     `Port=443` and `"server": { "path": "/game" }`. Players open `https://eo.example.org/`, and the game connects
     to `wss://eo.example.org/game`.
   - or let the game server end TLS itself: `wss_enabled = on` with `cert_file` and `key_file` (PEM) on its
     WebSocket listener, and `Port=` that listener's port, path `/`. The page may then come from any https host.
4. **Check it.** `node tests/e2e/operator.mjs build/client-web-release-operator build/client-web-release` plays both
   setups on this machine: an https page under its own host name (mapped to 127.0.0.1 in the browser) entering the
   game over the server's own wss listener, and through a TLS proxy at `/game`.

## Operator configuration

- **Server.** `config/verity.ini` covers:
  - listeners, ports and bind addresses;
  - `wss://` with a certificate, and proxies;
  - MariaDB/MySQL instead of SQLite;
  - password hashing: read [Security](docs/server/CONFIG.md#security) before a server goes public;
  - the seamless reconnect's window.

  Every key has a default and can also come from the environment (`VERITY_NETWORK_WS_PORT=8080`,
  `VERITY_DB_PASSWORD=...`). See [docs/server/CONFIG.md](docs/server/CONFIG.md), and
  [docs/server/DOCKER.md](docs/server/DOCKER.md) for Docker.
- **Client.** The site serves `assets/config/setup.ini`. Its `Host=` and `Port=` name the server's WebSocket
  listener; the page opens it as `ws://HOST:PORT/PATH`, or `wss://` when the page itself is https, with the path from
  `verity-site.json` (`/` by default, matching the server's `ws_path`). The page fetches `config/` fresh on every
  visit and replaces the browser's kept copy with it, so any change reaches every player at their next load. Every
  other key is the original's (`Fullscreen=`, `Skipintro=`, ...): [docs/client/SETUP_INI.md](docs/client/SETUP_INI.md)
  lists them all, how a line is read, and what the player switches in game.
- **Connection guard.** Every build checks the host first: a DNS name or an address, nothing that could change the
  URL. Development and test builds connect only to this machine (loopback); the play build also to a private LAN
  address; the operator release to any host. No build ever dials port 8078.
- **Page options.** `?prefetch=0` turns off the idle download of sounds and music.

## Site configuration

`verity-site.json`, next to `index.html`, holds what the site decides about the page around the game. The game's
`setup.ini` keeps the original's format. The page fetches the file fresh on every visit, so a change applies at the
next load.

```json
{ "drawing": { "default": "modern", "playerChoice": true }, "server": { "path": "/" } }
```

- `drawing.default`: the drawing rate players start with, `"modern"` (smooth walking and scrolling) or `"classic"`
  (the original's, about 8 pictures a second).
- `drawing.playerChoice`: `true` lets players switch from the gear menu; their own choice, kept in their browser,
  wins over the default. `false` hides the item and draws everyone at the default, whatever they chose before.
- `server.path`: the path of the game server's WebSocket after `setup.ini`'s host and port: `"/"` for a server
  reached directly, or the path a reverse proxy forwards (`"/game"`), which is also the server's `ws_path`. It is `/`
  followed by letters, digits, `-`, `.`, `_`, `~` and `%XX`, with single slashes. The scheme is not a setting: it
  follows the page (https: `wss://`).

The shipped file is the one above. A missing file, one that is not JSON, or a value of the wrong type keeps the
shipped value for what it got wrong and warns in the browser's console; the page always starts.
`node tests/e2e/site.mjs <build dir>` checks four cases: a classic default, a locked choice, a player's own choice
kept over the shipped default, and a missing file.

## Releases

The version is the `VERSION` file, its one source: the CMake projects read it, `verity-server` and `verity-dbtool`
print it (`--version`, and the server at start-up), and the page's `verity-version.json` carries it. What changed in
each version, for operators, is in [CHANGELOG.md](CHANGELOG.md).

```
cmake --preset windows-tools && cmake --build --preset windows-tools
build/windows-tools/tools/release/verity-release            # into out/release/
```

builds and packs what an operator downloads: `eo-verity-VERSION-server-windows-x64.zip`,
`eo-verity-VERSION-server-linux-x64.tar.gz` (built in Docker, `server/docker/Dockerfile` stage `release-bin`;
`--no-linux` without Docker, which also leaves out the Linux tools package), `eo-verity-VERSION-web.zip` (the operator
release), `eo-verity-VERSION-tools-windows-x64.zip` and `eo-verity-VERSION-tools-linux-x64.tar.gz` (the asset step,
below), and `SHA256SUMS`. Each holds a
`QUICKSTART.md` (from `tools/release/`), the changelog, the example configs, and the licence and notice files at the
repository's root. A package holds only the files on its allow-list and nothing on the deny-list (game data, fonts,
sound banks, the TDx library, databases, keys, debug files, and any font face but the ones the run drew from the
free fonts); either stops the packing. Each carries `MANIFEST.txt`
(every file's SHA-256), and the archives are reproducible. `--verify PACKAGE...` checks finished packages;
`tools/release/tests/` (in `devtools_tests`) unpacks packages into a scratch folder and checks them.

The tools packages are the asset step for operators, one per system: `verity-assets` with `verity-soundfont`,
`startup-assets.json` and a `fonts/` folder, built for Windows or Linux with nothing else to install (on macOS, build
them with the `macos-tools` preset; `--out` names the site's `assets/`, `--site-server HOST:PORT` its server). Their
fonts are the client's two faces drawn from freely licensed fonts (`verity-release fonts`: Wine's MS Sans Serif
replacement and Liberation Sans, from pinned Debian packages, through the same GDI path, Liberation set in Arial's
cells), with their licences; no original font ships. Here, without `--fonts`, `verity-assets` still draws the
machine's own MS Sans Serif and Arial. `verity-release font-compare` measures the difference
(docs/client/ADAPTATIONS.md, "The release's fonts").

## Checks

- Server: `verity-check` (see the check gate in [docs/server/BUILD.md](docs/server/BUILD.md)).
- Client: `verity-clientdev check`. It runs:
  - the format check and the source ledger;
  - the native, sanitizer and web builds, with their unit tests;
  - the toolchain probe and the presentation tests in headless Chrome.
- End to end: `tests/e2e/` drives the real client against a local server in headless Chrome. The flows under
  `tests/e2e/flows/` walk the features listed in [docs/client/FEATURES.md](docs/client/FEATURES.md).

## License

EO Verity's code is under the MIT license: [LICENSE](LICENSE). The third-party
components it is built with, their licenses, and which of them ship are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). The font faces in the release's tools package keep their own
licenses, the LGPL 2.1 or later (MS Sans Serif, from Wine's `ms_sans_serif.sfd`) and the SIL Open Font License 1.1
(Arial, from Liberation Sans), with their texts beside them and the Wine face's corresponding source in the package's
`fonts/source/`; they do not change the MIT terms of the code. "Arial" and "MS Sans Serif" are used only as the face
names the original game looks up (functional names), not as branding.

The license covers this repository's code only. The game's data files (`gfx/`, `sfx/`, `mfx/`, `jbox/`, `maps/`,
`pub/` and the rest of the 0.0.28 client's and GameServer's data) and the original client program are not covered by
it, and this project does not distribute them: an operator uses their own copies.
