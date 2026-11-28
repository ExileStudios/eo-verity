# 0.0.28 GameServer: inventory of the original

Source of record: `endless-online-archive/0.0.x/0.0.28/GameServer` (read-only). The sections headed
"Generated" are produced by `verity-inventory <archive>/GameServer all` (tools/inventory); regenerate them with
`verity-inventory --docs <archive>/GameServer`, run from the repository's root, rather than editing them.

## Summary

- **Code**: 66 units (`.cpp`) plus `Constants.h`, 26,484 lines. `Packets.cpp` alone is 10,749 lines
  (`Player_HandlePacket`, the database callbacks, combat, walking, encryption). Project: `GameServer.bpr`,
  flags `-v -Od -tWM -k -c` (debug, no optimisation, multithreaded RTL); no `-a`, `-b` or `-K`, so BCB5 defaults
  (8-byte alignment, int-sized enums, signed `char`).
- **The VCL surface is small and concentrated**:
  - `MainForm` (`TGUI : TForm`): one `TServerSocket` (non-blocking, all interfaces), a BDE `TDatabase`/`TQuery`/
    `TSession`, one `TTimer` (10 ms), four `TPanel`s, a `TApplicationEvents` exception logger. No buttons, no
    menus. Closing the window runs `Server_Shutdown`.
  - ScktComp in 8 files: the socket handle **is the player id** (`SocketHandle`, sent on the wire as a 2-byte EO
    number, bounded by `MAX_PLAYER_ID`); `SendText`, `ReceiveText`, `RemoteAddress`, `ActiveConnections`, `Close`.
  - BDE in 5 files: every query goes through the single shared `GUI->myquery`; callbacks read the live result
    set (`Db_GetString`, `RecordCount`, `Eof`, `FieldByName`).
  - A `TThread` database worker (`MySQLthread`): `Suspend`/`Resume`, `Synchronize(OnResult)` back to the main
    thread, a `TCriticalSection` around the queue.
  - Everything else is RTL: `String` (AnsiString, 1-based, 972 uses in 86 files), `TStringList` (22 files),
    `TDateTime`/`TTimeStamp`/`Now` (19 files), `IntToStr`/`StrToInt`/`IntToHex`/`LowerCase` (18 files),
    `FileOpen`/`FileSeek`/`FileRead` for maps and pub files, `random()`/`randomize()` (10 files, 65 calls),
    the Borland STL headers `<vector.h>` etc. (65 files), `__fastcall` (4 files, VCL handlers only).
  - Windows API: `GetComputerNameA` and `GetVolumeInformationA("c:\\")` (licence, `Serial.cpp`), `Sleep(25)`
    (DB thread), `DWORD` casts.
- **No raw struct is written to disk or the wire**: maps and pub files are parsed byte by byte, the caches are
  `TStringList` text. Packing/alignment is therefore not a wire/disk risk (SEMANTICS.md, S-PACK).
- **Database**: MySQL through the BDE and an ODBC alias `endless_database`, database `endless_db`, the login
  hidden in the exe. 6 tables (`endl_accounts`, `endl_characters`, `endl_guilds`, `endl_banlist`, `endl_server`,
  `endl_wordfilter`), 22 query types (`DbQueryType_*`), about 45 SQL statements. MySQL-only constructs:
  `DECODE()`/`ENCODE()` with the key `'eoeokeyendl'` (passwords), `SHOW TABLE STATUS FROM endless_db` (row counts
  taken only when `Row_format` is `Fixed`), `GROUP BY ident_guild desc`, `LIMIT`, `NOW()`. **No schema file exists
  in the archive**; the columns below are derived from the statements and must be confirmed against an original
  dump.
- **Config**: `config/server.ini` (its own parser, 38 keys, read relative to the exe folder), `config/news.ini`,
  `config/serial.ini` plus `pub/dvf001.evf` (licence). `mysqlhost`/`mysqlport` are read but never used (the BDE
  alias decides). `mmtimer`, `serverstatus`, `sqlqueque`, `dbshutdown`, `popupstyle`, `groupbalance` are read and
  never used.
- **Runtime data** from the working folder: `pub/` (11 files), `maps/` (289 `.emf`), `quests/` (37); it writes
  `cache/*.chk`, `logs/boot.log`, `logs/error.log`, `logs/chat<n>.log`, `error.log` (working folder), and the
  message board through `std::ofstream`.
- **Licence**: the socket opens only if `serial.ini` validates against the computer's **C: volume serial**
  (`Serial.cpp`), and every 1000 s with players online the registered name in `pub/dvf001.evf` is checked again
  (`TGUI::timerTimer`), closing the listener on a mismatch.
- **Timing**: one 10 ms `TTimer` drives everything (`Game_Tick` and `players->Tick` every 10 ticks, NPCs every 20,
  logins/doors/effects/events/weddings every 100, status every 1000, chests every 5000). A 10 ms `WM_TIMER` fires
  at the system timer granularity (15.625 ms on most Windows machines), so the shipped server ran at 64 Hz; the port
  runs at 64 Hz by default on every platform (SEMANTICS.md, S-TIMER).

## Packet handlers

The full ledger, with test status, is FEATURES.md: 120 family/action branches of `Player_HandlePacket`
(43 families), 16 admin `$` commands and 1 player `#` command in chat, 20 database result callbacks, and the
timed systems.

## The original window, mapped to the console

| original | what it shows or does | console equivalent |
|---|---|---|
| caption | `settings->GetServerName()` | first log line, and `status` |
| `panel_connections` | `"<n> con / <m> players"`, every 10 s | `status`; a status log line every 10 s at debug level |
| `panel_buffer` | `"<n> sql"`, the queued queries | `status` |
| `panel_send` / `panel_received` | `Server_FormatSentTraffic()` / `Server_FormatReceivedTraffic()` | `status` |
| close button (`FormClose`) | `Server_Shutdown()`: tells everyone, removes all, saves, quits once the DB queue is empty | `shutdown` command, Ctrl+C, SIGTERM |
| `MessageDlg("No mysql database was found (115)")` | startup failure | the same text as an error log line, and a non-zero exit code |
| `ApplicationEvents1Exception` | appends to `logs/error.log` with the last action and family | the same file and format, plus the log |
| minimise, system menu | nothing | nothing |

