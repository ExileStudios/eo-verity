# Architecture

EO Verity runs the original 0.0.28 game code on both sides. The server's and the client's units are the archive's
text. What changed is underneath them: the platform they were written against (C++Builder 5's VCL and runtime,
DirectX, Win32, Winsock) is replaced by stand-ins with the same names and behaviour. Every edit to an original unit is
a recorded difference with a reason and a test, and a gate proves that nothing else differs.

```
browser page (client/web)            presentation, input, touch, asset store, settings, reconnect glue
   |
wasm client (client/game)            the 0.0.28 GameClient units, unchanged except the client ledger
   |  platform (platform/, compat/core)  VCL, TDx/DirectX, Win32, ScktComp stand-ins over SDL3 and the browser
   |
WebSocket: one binary message per original packet send (the TCP port still serves the 0.0.28 client)
   |
server (server/src/game)             the 0.0.28 GameServer units, unchanged except the server ledger
   |  runtime (server/vcl, server/src/{net,db,app,resume}, compat/core)
   |
SQLite or MariaDB/MySQL              the original schema and SQL text
```

## Rules the code keeps

- **The game code is the original's.** `client/game/` and `server/src/game/` are the archive's units. The ledgers
  hold every difference: `docs/client/ADAPTATIONS.md` (checked by `verity-clientdev ledger`, tools/client) and
  `docs/server/ADAPTATIONS.md` (checked by `verity-source-ledger`, tools/ledger). New behaviour lives outside those
  folders (`client/adapt/`, `server/src/resume/`) and is called from the smallest possible recorded change.
- **The stand-ins behave as the originals did.** Each one has the original's names and interfaces, and is tested
  against the behaviour the game relies on: the Borland RTL's `random`, `AnsiString`'s 1-based copy-on-write strings,
  x87 80-bit arithmetic, GDI's text and colour rules, DirectSound's attenuation, Delphi 5's socket event order.
  `docs/*/SEMANTICS.md` lists each case.
- **The protocol is the original's.** A WebSocket message carries exactly the bytes of one original send, so the
  browser client and the 0.0.28 client share the server. The only additions are WebSocket text frames for the
  seamless reconnect, which the game never sees (`docs/server/PROTOCOL-EXT.md`).

## Server

As in the original, there are two threads. The main thread runs one event loop for the socket events, the game timer
and the console, and is the only one to touch game state. The database thread runs the queued queries and hands each
result back to it. `config/verity.ini` adds everything
the original had no setting for: bind addresses, TLS, proxies, the database driver, password hashing. Details:
[docs/server/ARCHITECTURE.md](docs/server/ARCHITECTURE.md).

## Client

The client keeps `Application->Run()` and its message loop as written. Each pass polls input, dispatches socket
events, runs the timers due and the game's idle handler, then presents the frame. The original's 12 ms multimedia
timer becomes ticks owed by a monotonic clock. `Sleep` and every blocking read yield to the browser through JSPI, so
WebSocket messages, input and asset downloads arrive where the original's message loop would have delivered them.

The page around the program:

- shows the unchanged 640 x 480 frame at the screen's size;
- downloads the 141.7 MB of data on demand: a map's bitmaps before its first frame, cached by content hash;
- turns touches into the original's two-button mouse and keyboard;
- resumes a dropped connection without a new login.

Details: [docs/client/ARCHITECTURE.md](docs/client/ARCHITECTURE.md).

## Tests

- **Unit tests** (`tests/client`, `tests/server`) for the stand-ins and the semantics they keep. The client's run
  natively, under the sanitizers and as wasm under node.
- **Server replay.** A trace of the original 0.0.28 server is replayed in lockstep against ours and compared byte
  for byte on the wire (`verity-flow replay`).
- **End to end** (`tests/e2e`): the real wasm client in headless Chrome against a real local server, walking the
  features in [docs/client/FEATURES.md](docs/client/FEATURES.md) with screenshots and packet logs. Duos cover what
  needs two players. Also: presentation at many screen sizes, loading on slow networks, reconnects, phones.
- **Gates**: `verity-clientdev check` (tools/client) and `verity-check` (tools/check) run before every commit.

## Documents

| | client | server |
|---|---|---|
| Architecture | [docs/client/ARCHITECTURE.md](docs/client/ARCHITECTURE.md) | [docs/server/ARCHITECTURE.md](docs/server/ARCHITECTURE.md) |
| Every difference from the original | [docs/client/ADAPTATIONS.md](docs/client/ADAPTATIONS.md) | [docs/server/ADAPTATIONS.md](docs/server/ADAPTATIONS.md) |
| Behaviour kept from the original's platform | [docs/client/SEMANTICS.md](docs/client/SEMANTICS.md) | [docs/server/SEMANTICS.md](docs/server/SEMANTICS.md) |
| Features and their proof | [docs/client/FEATURES.md](docs/client/FEATURES.md) | [docs/server/FEATURES.md](docs/server/FEATURES.md) |
| Every name the code uses, classified | [docs/client/INVENTORY.md](docs/client/INVENTORY.md) | [docs/server/INVENTORY.md](docs/server/INVENTORY.md) |
| Build, configuration | [client/README.md](client/README.md), [docs/OPERATING.md](docs/OPERATING.md) | [docs/server/BUILD.md](docs/server/BUILD.md), [docs/server/CONFIG.md](docs/server/CONFIG.md), [docs/server/DOCKER.md](docs/server/DOCKER.md) |
