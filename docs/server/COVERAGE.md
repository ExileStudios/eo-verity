# Test coverage: every adaptation and every server change

Each row of ADAPTATIONS.md and each server item of CHANGELOG.md 1.1.0 and 1.0.1, and the tests that check it. The
**quick** column is what `verity-test --only server` runs (no network, port or game data, and no process but the
build's own programs on temporary folders: BUILD.md, "The developer suite"); the **gate** column is what only
verity-check runs (the socket and process suites on every preset, and the live flows with `--root`). No ADAPTATIONS.md
row and no CHANGELOG item is covered by a live flow alone.

## ADAPTATIONS.md

| id | quick | gate (as well) |
|---|---|---|
| A-INC, A-PRAGMA, A-FASTCALL, A-WARN-1 | the build itself (the units compile on every preset); the source ledger (verity-check) | every compiler |
| A-FORM | world_tests: every World builds TGUI as main.cpp does (LoadMainForm, FormCreate) | |
| A-SOCK | world_tests (connections through the socket stand-in's in-process mode) | `SocketFixture.*` (Delphi 5's event order on TCP and WebSocket) |
| A-BDE | server_tests `Backends/Database.*` (SQLite) | the same on MariaDB with `VERITY_TEST_MYSQL` |
| A-THREAD, A-CLOSURE | compat_core_tests `TThread.*`, `TCriticalSection.*`; world_tests (every database reply comes through Synchronize) | |
| A-TIMER | timer_tests `TickSchedule.*`, `TimerService.*` (each run alone); world_tests (the game timer fired per tick) | |
| A-APP | server_tests `NoDialogs.*`; world_tests (message boxes and unhandled exceptions go to the log) | |
| A-DBLOGIN, A-SETTINGS | server_tests `SettingsFile.*`, `SettingsValidation.*` | |
| A-STRITER, A-ITERPTR | world_tests (every packet decoded through the units' readers) | |
| A-WINAPI | world_tests (FormCreate's serial key) | |
| A-DBERROR | world_tests `DatabaseError.*`, `WorldDatabaseError.*` | |
| A-ACTIVITY | world_tests `WorldActivity.*`; server_tests `ActivityFixture.*`, `Resume.AnEndedConnectionTellsWhichTokenItHolds`, `SettingsFile.ActivityLog` | |
| A-ITERERASE | game_tests `ChestSlots.*` | the lockstep replay of run F |
| A-TILEBITS | game_tests `TileSpecs.*` | |
| A-LDBL | compat_core_tests `EncodeNumber.*` (every uint32 against the x87 product) | |
| A-PATH | compat_core_tests `PathsTest.*` | the Linux presets |
| A-STDIO | game_tests `LegacyStdio.*` | |
| A-LICENCE | server_tests `SettingsFile.*` (the key); world_tests (every World runs with the licence off: the listener opens) | |
| A-WS | | `Listeners.*`, `Proxies.*` (they open sockets) |
| A-CONSOLE | game_tests `Console.*` | `ConsoleDeathTest.*` (it starts a child process) |
| A-FOLDERS | programs_tests `ServerFolder.*` (logs/ and cache/ made before the settings are read; a file in the way of either) | verity-flow folder (a folder without data/, logs/ and cache/: the server starts, writes cache/kills.chk, and stops with code 0) |
| A-IMPORTPW | import_tests `ImportedPassword.*` (the EOSERV value, wrapped, checked as typed), `ImportEoserv.*` (start-up's read and delete); world_tests `ImportedLogin.*` (the first login as typed, the hash of the original's form it stores, a login refused after the password keeping the carried value, no way in without it) | verity-flow dbtool (an imported account on a live server, across a restart) |
| A-PWHASH | server_tests `Password.*`, `PortPassword.*`, `Backends/Database.*` (migrate, the column); world_tests (legacy: every account created and logged in) | verity-flow account (the legacy golden, the upgrade at login) |
| A-RESUME | server_tests `Resume.*`, `ResumeToken.*`, `ResumeMessage.*` (tokens, expiry, rotation, logout, password change, content checks, in use) | verity-flow resume (a live restart under load; with the activity log on, a WebSocket `logout` is a logout and a drop is held, its window's end the logout) |
| A-SQLTEXT | server_tests `SqlText.*`, `Backends/Database.SqlTextKeepsClientTextInsideItsLiteral` | verity-flow sql |
| A-LOGTEXT | server_tests `LogText.*`; world_tests `WorldLogText.*` (the chat log, the activity log, error.log) | |
| A-BANKEEP | game_tests `Banned.*` | |
| A-BANROW | server_tests `Backends/Database.BanListStatementWritesTheBannedHardwareIdLiterally` | verity-flow sql |
| A-STEPSYNC | world_tests `WorldStepSync.*` (on: the refresh with the server's tile; off: silence; a free step taken) | verity-flow walk, e2e walk-sync |
| A-VERSIONS | server_tests `Versions.*`; world_tests `WorldInit.*` (accepted, reply 1, reply 20, a mixed server) | packet tests `versions_*` |
| A-V03-PAIRS | world_tests `WorldV03Screen.*` (the recovery replies, ACCOUNT and LOGIN CONFIG, the drops), `WorldV03Pairs.*` (in the game: no reply, kept), `WorldV03Lookup.*` (S7: #item and #npc from a drop file, the switch off, an unknown kind) | packet tests `v03_pairs`, `v03_config`; verity-flow v03 |
| A-V03-SWAP | world_tests `WorldV03Swap.*` (SWAP both ways, a 0.0.28 player's and hotswap off's silence) | verity-flow v03 |
| A-V03-ITEMS | world_tests `WorldV03Items.*` (each type's ITEM RESULT, the hair tool's and shaver's PLAYER UPDATE, a static item kept, the certificate's refusals and the title saved as typed; a 0.0.28 player dropped) | verity-flow v03 |
| A-V03-TITLE | world_tests `WorldV03Items.*` (Ann's;X enters as Ann'sX for 0.3, annsx for 0.0.28) | verity-flow v03 |
| A-V03-BOSS | world_tests `WorldBossBars.*` (each hit's bar to the attacker and the 0.3 player on the map, the kill's state 1, none to a 0.0.28 player, off) | verity-flow v03 |
| A-V03-CREATE | world_tests `WorldV03Create.*`, `WorldV03Screen.LoginConfigCarriesTheV03Limits`; server_tests (the keys) | packet test `v03_config_limits`; verity-flow v03 |
| A-V03-CAPTCHA | world_tests `WorldV03Captcha.*` (open, no experience, a new picture, a wrong answer, the right letters in any case and the reward; off by default) | verity-flow v03 |
| A-V03-NAMES | world_tests `WorldV03Names.*` (two capitals kept, any-case uniqueness, the rest lowered; 0.0.28 lowered) | verity-flow v03 (and the whisper) |
| A-V03-LOOKS | world_tests `WorldV03Looks.*` (arrival and refresh mapped for 0.0.28, as stored for 0.3 and on a 0.0.28-only server) | verity-flow v03 (the barber's haircut, the list) |
| A-V03-GAMEBAR | world_tests `WorldV03Gamebar.*` (17 bytes with the maxima for 0.3, the original's 11 for 0.0.28) | verity-flow v03 |
| A-V03-ADMINCMD | world_tests `WorldV03AdminCommands.*` (CHAT ERROR and UPDATE for 0.3, CHAT SYSTEM for 0.0.28) | verity-flow v03 |
| A-V03-BARBER | world_tests `WorldV03Barber.*` (the fields and 20 a level for 0.3, the session alone and 200 a level for 0.0.28) | verity-flow v03 |
| A-V03-TPOTHERS | world_tests `WorldV03OthersTp.*` (a TP-drain map's list to the 0.3 players, a TP potion's entry to the 0.3 player in view, HP and TP both for an elixir; off byte for byte as without it; none to a 0.0.28 player; none on an HP-drain map); server_tests `SettingsFile.V03ShowOthersTp`, `SettingsFile.The0329kExtendedPresetFragmentAddsItsKeys` (the 0.3.29k-extended preset is the 0.3.29k one with the key on, and activity_log); server_tests `Presets.*` (the 0.3.29k preset is 1.1.0's, without the key; the extended one is its text plus its keys) | |
| A-EVAL-1 | compat_core_tests `EvalOrder.*` | |
| A-UNINIT-1, A-UNINIT-2, A-UNINIT-3 | game_tests `DatabaseTryShutdown.*`, `OnlinePlayers.*` | |
| A-NUL | game_tests `MissingPubFile.*`; world_tests (every pub and map file read) | the asan preset |
| A-IDTABLE | game_tests `PlayersById.*` | the asan fuzz |
| A-SEH | server_tests `FaultTranslator.*` (where the build has it) | the MSVC presets |
| A-AV-n | (no site yet) | |

## CHANGELOG.md, Server

| item | quick | gate (as well) |
|---|---|---|
| Unreleased `[v03] show_others_tp` | A-V03-TPOTHERS | |
| Unreleased `[server] activity_log` | A-ACTIVITY | |
| 1.1.0 `[game] clients`, the mixed server's pub check, the start-up log | server_tests `Versions.*`; world_tests `WorldInit.*` | packet tests `versions_*` |
| 1.1.0 a 0.3 client on a 0.0.28 server gets reply 20 | world_tests `WorldInit.AZeroThreeClientOnTheDefaultServerGetsReplyTwenty` | |
| 1.1.0 `[v03]` keys and their checks | server_tests `SettingsFile.*`, `SettingsValidation.*`; world_tests (each key in use) | |
| 1.1.0 the 0.3.29K client's features | the A-V03-* rows above | verity-flow v03 |
| 1.1.0 and 1.0.1 verity-dbtool export without the resume tokens, import of either dump | programs_tests `Dbtool.*` (init's hash column; a legacy and an argon2id account and the token rows, in our dump and mysqldump's: import, verify, export) | verity-flow dbtool (the rows a live server made) |
| 1.1.0 and 1.0.1 the escaped client text | A-SQLTEXT | verity-flow sql |
| 1.1.0 and 1.0.1 the HGM ban's row | A-BANROW | verity-flow sql |
| 1.1.0 a failed database statement is logged | A-DBERROR | |
| 1.0.1 argon2id in verity.example.ini, the rehash at login | server_tests `Password.*`, `SettingsFile.*` (the example file) | verity-flow account |
| 1.0.1 a permanent ban stays | A-BANKEEP | |
| 1.0.1 the server creates logs/, dbtool the database's folder | programs_tests `ServerFolder.*` (logs/ made before the settings are read; a file in the way), `Dbtool.InitMakesTheDatabasesFolderAndTheHashColumn` | verity-flow folder (a server that then starts and listens) |
