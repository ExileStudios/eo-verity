# Server architecture

The port runs the 0.0.28 GameServer's own game code, unchanged except for the hunks listed in ADAPTATIONS.md. It
runs on a small portable runtime that stands in for the parts of C++ Builder 5 the code was written against: VCL,
BDE, ScktComp and the Borland RTL. Everything below `server/src/game` is the original. Everything else exists so
that code runs on Windows, Linux and Docker, from clang, MSVC and gcc, and behaves as it did under BCB5.

## Layers

| layer | where | what it is |
|---|---|---|
| game | `server/src/game/` | The archive's units: `Packets.cpp` (every handler), `MainForm.cpp` (`TGUI`, the timer dispatch), the controllers (maps, NPCs, doors, chests, effects, events, weddings, jukeboxes, logins) and the pub-file loaders. The text is the archive's; `verity-source-ledger` (tools/ledger) proves that every difference is a ledgered hunk. |
| VCL stand-ins | `server/vcl/` | The VCL and BDE classes the units name, with only the members they use. `ScktComp` (`TServerSocket`, `TCustomWinSocket`) is backed by `net/`. `DBTables` (`TQuery`, `TDatabase`) is backed by `db/`. Also `Forms`, `ExtCtrls` (the form, timer and panels as plain objects), `Dialogs` and `AppEvnts`, plus the Windows API calls the units make (`winapi_compat`). |
| Borland runtime | `compat/core/` | No third-party dependencies (it also builds for wasm32). `AnsiString` (1-based, copy-on-write semantics), `SysUtils` (`Now`, `DateTimeToTimeStamp`, `IntToStr`, file I/O, exceptions), `Classes` (`TList`, `TStringList`), `TThread` with BCB5's suspend/resume rules, `BorlandRandom` (the RTL's `rand`/`random`/`randomize`, per thread, bit for bit), `X87` (the 80-bit products the code relied on), `Paths` (case-insensitive, backslash paths on POSIX). `compat/core/vcl/` holds the legacy headers (`vector.h`, `vcl.h`, ...) that the units include. |
| network | `server/src/net/` | One Boost.Asio event loop with the original TCP port, a WebSocket port (Boost.Beast; ws:// or wss://), or both. A WebSocket binary message carries exactly the bytes one `SendText` would have written. `IdAllocator` gives out the player ids the units use as `SocketHandle` (1..64008, round robin). `ClientAddress` takes the client's address from trusted proxies only. |
| database | `server/src/db/` | The `Db` interface behind `TQuery`: SQLite (default) or MariaDB/MySQL. The game's SQL text is unchanged. On SQLite, `MysqlDialect` translates the MySQL 4/5 text the statements use (S-SQL), and `Sqlite.cpp` registers the MySQL functions and collation they need (`ENCODE`/`DECODE` from `MysqlCrypt`, `MYSQL_CI`, ...). `PasswordStore` and `security/` hold the opt-in password hashing. |
| resume | `server/src/resume/` | The seamless reconnect for WebSocket clients (A-RESUME, PROTOCOL-EXT.md). WebSocket text frames carry its messages, which the game never sees. It issues and checks tokens (stored as SHA-256 in `endl_resume_tokens`) and the content ids. A valid resume grants one password-free LOGIN to the token's account; the units reach it through `verity::port` (`vcl/PortResume.cpp`). |
| application | `server/src/app/` | `main.cpp` builds the runtime in the order `Application->CreateForm` did, then runs the loop. `Settings` reads `config/verity.ini` (CONFIG.md). `Timers` is the `TTimer` stand-in (S-TIMER). `Console` replaces the window. `Seh` turns access violations into the exceptions BCB5 raised (S-AV). `ZeroedHeap` makes every allocation start zeroed, as the BCB5 heap's fresh pages did (S-UNINIT). `TestHooks` is the lockstep replay's control surface, in test builds only. |
| tools | `server/src/tools/`, `server/tools/` | `verity-dbtool` (init, import/export/verify a MySQL dump, upgrade-schema, migrate-passwords, restore-accounts). The live flows, the packet tests, the fuzzer and the lockstep replay: `verity-flow` (tools/flows). C++ developer tools in `tools/`: `verity-check` (the gate), `verity-gen-schema` (the schemas), `verity-inventory` (INVENTORY.md, FEATURES.md), `verity-source-ledger` (the ported units against the archive, by adaptations.ledger), `verity-replay-coverage` (features_status.tsv from matched replays). |

## Threads

The original had two threads, and so does the port:

- **The main thread** runs one event loop. It handles socket events (`OnClientConnect`/`Read`/`Disconnect`/`Error`,
  in that order per connection), timer firings (`TGUI::timerTimer`), the console, and every `Synchronize` call from
  the database thread. Game state is touched only here, as under the VCL message loop.
- **The database thread** (`MySQLthread`, a `TThread`) takes queued queries, runs them, and hands each result back
  through `Synchronize`. The original suspended itself on an empty queue; `EnqueueTask` resumed it.
  - The port keeps that protocol and its observable rules: the S-DBDEDUPE drop and the 25 ms sleep.
  - It does not keep the original's lost wake-up, in which a query could wait more than 10 s (S-THREAD, a deliberate
    difference).

## A packet's path

1. `net::Endpoint` accepts a TCP or WebSocket connection. It assigns an id from `IdAllocator` and creates a
   `TCustomWinSocket` with that `SocketHandle` and the client's address.
2. `TServerSocket` calls `TGUI::serverClientConnect`. That is the original handler: the address guard, then
   `Players::Add`.
3. The connection's bytes are given to `TGUI::serverClientRead` → `Packets::Server_ClientRead`. The original code
   splits, decodes and dispatches them (`Player_HandlePacket`).
4. Replies go through `Client_SendEncoded`/`Client_SendRaw` → `TCustomWinSocket::SendText`, which queues the bytes on
   the connection: TCP as they are, WebSocket as one binary message.
5. A handler that needs the database calls `Mysql_SubmitQuery`. The database thread runs it, and
   `MysqlCallback_Dispatch` continues on the main thread with the result.

## The timer

`Timers` fires `TGUI::timerTimer` at `tick_ms`, 15.625 ms by default, which is how often the original's 10 ms
`WM_TIMER` actually ran. As `WM_TIMER` did, it skips missed firings instead of bursting them (S-TIMER). Inside each
firing the original dispatch runs as written:
- every 10th firing: the game tick and the players tick;
- every 20th: NPCs;
- every 100th: logins, doors, effects, events and weddings;
- every 1000th: the status row;
- every 5000th: chests.

`Now()` is quantised to the same period (S-NOW).

## Configuration and data

The server folder has the original's layout: `config/`, `maps/`, `pub/`, `quests/`, `cache/` and `logs/`.
- The original files are read as they were, including `server.ini`, whose MySQL keys are read and not used.
- Port-only settings (listeners, the database backend, TLS, proxies, opt-in fixes) live in `config/verity.ini` and
  can be overridden by `VERITY_*` environment variables (CONFIG.md).
- The schema is the original's MySQL script; `verity-gen-schema` (tools/schema) derives the SQLite and MariaDB
  versions (SCHEMA.md).

## Behaviour decisions

- **SEMANTICS.md:** every place where standard C++ or a modern OS could behave differently from BCB5 on Windows: the
  RNG, x87, uninitialised values, evaluation order, timers, `Now()`, sockets, threads, access violations. Each row
  has its decision, its evidence and the test that holds it.
- **ADAPTATIONS.md:** every text change to a game unit, why the toolchain forced it, and how it is tested.
- **FEATURES.md:** every behaviour of the original (handlers, chat commands, database callbacks, timed systems), with
  the test that covers it.

## Proof against the original

- **The oracle:** the original server, rebuilt from the archive with logging-only hooks. It records full traces:
  every byte in and out, each timer firing with its RNG state, each database result, and its clock readings.
- **`verity-flow replay`:** runs a test build (`-DVERITY_TEST_HOOKS=ON`) in lockstep with a trace.
  - It gives the server the original's seeds, clock readings, socket ids and database result order, then fires the
    timer one firing at a time.
  - The server must send every byte the original sent, and hold the original's RNG state before every firing.
  - `test.*` console commands drive it. They exist only in that build.
- **`verity-replay-coverage`** (tools/coverage)**:** marks in features_status.tsv the FEATURES.md rows a matched
  replay reached.
- **`verity-flow packets`:** runs the normal build against fixed packet files, including trace-confirmed ones taken from
  the oracle runs.
- **`verity-check`** (tools/check)**:** runs the whole gate in order: format, source ledger, builds and tests on each
  compiler, packet tests and replays.
