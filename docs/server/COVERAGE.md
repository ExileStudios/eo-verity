# Test coverage: every adaptation and every server change

Each row of ADAPTATIONS.md and each server item of CHANGELOG.md 1.1.0 and 1.0.1, and the tests that check it. The
**quick** column is what `verity-test --only server` runs (no network, port or game data, and no process but the
build's own programs on temporary folders: BUILD.md, "The developer suite"); the **gate** column is what only
verity-check runs (the socket and process suites on every preset, and the live flows with `--root`). No ADAPTATIONS.md
row and no CHANGELOG item is covered by a live flow alone.

## ADAPTATIONS.md

| id | quick | gate (as well) |
|---|---|---|
| A-INC, A-PRAGMA, A-FASTCALL, A-WARN-1 | the build itself (the units compile on every preset) | every compiler |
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
| A-ACTIVITY | world_tests `WorldActivity.*` (with `ARefusedCreateAndADropNameTheirReasonAndPacket`: a create refused as taken, then a drop named CHARACTER NEW); server_tests `ActivityFixture.*`, `Resume.AnEndedConnectionTellsWhichTokenItHolds`, `SettingsFile.ActivityLog` | |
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
| A-WARPLEVELS | server_tests `WarpLevels.*`, `SettingsFile.IgnoreWarpLevels`; world_tests `WorldWarpLevels.*` (off: the refusal; on: the warp, the changed id and the file served with it) | e2e k-warp-level-off, k-warp-level-on |
| A-LEVELUPKILL | server_tests `SettingsFile.CountLevelUpKills`; world_tests `WorldLevelUpKill.*` (a swing's and a spell's level-up kill: off, the quest's step unchanged; on, advanced; the same packets on and off; a kill without a level-up advances it either way) | |
| A-RESPAWNHP | server_tests `SettingsFile.RestoreHpOnRespawn`; world_tests `WorldRespawnHp.*` (a death on the spikes: off, 0 hp after the respawn and saved as 0, no added packet; on, max hp, one GAMEBAR SET, the saved row as off's but hp_now) | |
| A-TRADESTALE | server_tests `SettingsFile.DropStaleTrades`; world_tests `WorldStaleTrade.*` (a trade closed by the partner, then an agree, add or remove: off, the connection closed; on, kept and told TRADE CLOSE with its own id, its trade cleared; a former partner's close: off, the target's new trade ended; on, left as it is; a short add closes it either way) | |
| A-ARENAS | server_tests `ArenaFile.*` (the layout's bytes, the built-in set's round trip and its fixture file, Data Studio's export decoded and its `ADF` original refused, each malformed file); world_tests `WorldArenas.*` (no file: the built-in arenas and their draws; a file of the built-in set against no file, round for round over 250 s; spawn_time 0 as 60, spawn_time, active, min_players; Data Studio's export with and without map 317; each refusal); server_tests `ArenaBuiltIn.*` (the tools' built-in set is FormCreate's, and when a file runs as it); the import of the arenas (EOSERV_IMPORT.md 5.1): worldtool_program_tests `ArenaTest.*`, `ReoservArenaTest.*` (arenas.ini, etheos, Arenas.ron with Arenas.local.ron, Data Studio's files, each read back by the server's ArenaFile Load; real seconds as the original's, an EOSERV time of 60 as 38, REOSERV's rate 90 as 58, at the base's tick_ms and its refused value; the built-in set writes no file; each loss code), worldtool_tests `Ron.*` (the RON reader) | |
| A-CREATE-RETRY | world_tests `WorldCreateRetry.*` (a taken and a filtered name, then a good one, for each client; "full", a delete, then the name) | tests/e2e/create-skins.mjs (the 0.3.29K client's second try in one form) |
| A-ACTIONDATE | server_tests `Switch/ActionGap.*` (off and on: one day, across midnight, a day idle at an earlier time of day, a week, a default tick, a clock set back), `SettingsFile.ActionTimerCountsDate`; world_tests `WorldActionDate.*` (the last action days ago, later in the day: on, a step taken at once and a queued step run at the next tick; off, both wait) | |
| A-GUILDCREATE | world_tests `WorldGuildCreate.*` (ten agree: off, one member; on, all ten; one who left skipped; one in a guild kept), server_tests `SettingsFile.GuildCreateAllMembers` | |
| A-NPCTALK | server_tests `NpcTalk.*`, `NpcTalkPacer.*` (the scale, the override and its parse, each gap, both, a clock set back), `SettingsFile.NpcTalk`; world_tests `WorldNpcTalk.*` (25 crows in view: the defaults' lines, a scale, an override, a map gap, a same npc gap) | |
| A-VERSIONS | server_tests `Versions.*`; world_tests `WorldInit.*` (accepted, reply 1, reply 20, a mixed server) | packet tests `versions_*` |
| A-V03-PAIRS | world_tests `WorldV03Screen.*` (the recovery replies, ACCOUNT and LOGIN CONFIG, the drops), `WorldV03Pairs.*` (in the game: no reply, kept), `WorldV03Lookup.*` (S7: #item and #npc from a drop file, the switch off, an unknown kind) | packet tests `v03_pairs`, `v03_config`; verity-flow v03 |
| A-V03-SWAP | world_tests `WorldV03Swap.*` (SWAP both ways, a 0.0.28 player's and hotswap off's silence) | verity-flow v03 |
| A-V03-ITEMS | world_tests `WorldV03Items.*` (each type's ITEM RESULT, the hair tool's and shaver's PLAYER UPDATE, a static item kept, the certificate's refusals and the title saved as typed; a 0.0.28 player dropped) | verity-flow v03 |
| A-V03-TITLE | world_tests `WorldV03Items.*` (Ann's;X enters as Ann'sX for 0.3, annsx for 0.0.28) | verity-flow v03 |
| A-V03-BOSS | world_tests `WorldBossBars.*` (each hit's bar to the attacker and the 0.3 player on the map, the kill's state 1, none to a 0.0.28 player, off) | verity-flow v03 |
| A-V03-CREATE | world_tests `WorldV03Create.*` (the limits; each of 12 skins), `WorldV03Screen.LoginConfigCarriesTheV03Limits`; server_tests (the keys) | packet test `v03_config_limits`; verity-flow v03; tests/e2e/create-skins.mjs (the 0.3.29K client creates, enters and walks with each of 12 skins; a 0.0.28 player is shown skins 4 to 11 as 0) |
| A-V03-CAPTCHA | world_tests `WorldV03Captcha.*` (open, no experience, a new picture, a wrong answer, the right letters in any case and the reward; off by default) | verity-flow v03 |
| A-V03-NAMES | world_tests `WorldV03Names.*` (two capitals kept, any-case uniqueness, the rest lowered; 0.0.28 lowered) | verity-flow v03 (and the whisper) |
| A-V03-LOOKS | world_tests `WorldV03Looks.*` (arrival and refresh mapped for 0.0.28, as stored for 0.3 and on a 0.0.28-only server) | verity-flow v03 (the barber's haircut, the list) |
| A-V03-GAMEBAR | world_tests `WorldV03Gamebar.*` (17 bytes with the maxima for 0.3, the original's 11 for 0.0.28) | verity-flow v03 |
| A-V03-ADMINCMD | world_tests `WorldV03AdminCommands.*` (CHAT ERROR and UPDATE for 0.3, CHAT SYSTEM for 0.0.28) | verity-flow v03 |
| A-V03-BARBER | world_tests `WorldV03Barber.*` (the fields and 20 a level for 0.3, the session alone and 200 a level for 0.0.28) | verity-flow v03 |
| A-V03-TPOTHERS | world_tests `WorldV03OthersTp.*` (a TP-drain map's list to the 0.3 players, a TP potion's entry to the 0.3 player in view, HP and TP both for an elixir; off byte for byte as without it; none to a 0.0.28 player; none on an HP-drain map); server_tests `SettingsFile.V03ShowOthersTp`, `SettingsFile.The0329kExtendedPresetFragmentAddsItsKeys` (the 0.3.29k-extended preset is the 0.3.29k one with the key on, and activity_log); server_tests `Presets.*` (the 0.3.29k preset is 1.1.0's, without the key; the extended one is its text plus its keys) | |
| A-SLN | world_tests `Sln.*` (before the login the online list marks a bot with icon 20 and the names list leaves it out; a player in the game sees bots as players; the Watchdog's LIST shows admin level 20 and "S" leaves bots out of online and peak; off, nothing changes); server_tests `SlnCheckIn.*`, `SlnSettings.*`, `SlnFake.*` (a local https SLN: the request's parameters, the reply codes 104, 300, 401, 500 and HTTP 503 with their periods, an untrusted certificate, the default sending nothing) | |
| A-VIEWEDGE | world_tests `WorldViewEdge.*` (walkers and chasing npcs leaving a still K and 0.0.28 viewer in 8 ways, a viewer walking toward the tile one left, a viewer stepping away and back within the clients' cleanup grace while a walker moves, an npc moves and a walker warps away, a viewer's step in flight, a walker warped next to a viewer that still holds it, kills by a swing from out of view and by a spell, warps at the edge of view by a step to another map and on the same map, the idle warp and `Player_Warp`: neither client draws one where the server does not have it; off, the original draws them wrong, the 0.0.28 viewer's packets are the same on and off, and the warps are right on and off; a walker pacing 15 and 16 steps to a viewer's lower right is asked for again off, never on; a pickup's removal for a viewer 12 steps from the item, on alone; a cleared item's removal before the drop that reuses its index, on alone, and none past 12 steps); server_tests `SettingsFile.ViewEdgeUpdates`, `SettingsFile.The0329kExtendedPresetFragmentAddsItsKeys`, `Presets.*` | |
| A-EVAL-1 | compat_core_tests `EvalOrder.*` | |
| A-DIRCLOSE | game_tests `QuestCounterFolder.*` (Linux) | |
| A-UNINIT-1, A-UNINIT-2, A-UNINIT-3 | game_tests `DatabaseTryShutdown.*`, `OnlinePlayers.*` | |
| A-UNINIT-8 | game_tests `OnlinePlayers.AConnectionAtTheLoginStandsOnNoTileAndHasNoFastAction` | `server/docker/memcheck.sh` (by hand) |
| A-UNINIT-4 | world_tests `WorldUninit.*` (the ping history at start-up; a refresh's sequence checked against it) | `server/docker/memcheck.sh` (by hand) |
| A-UNINIT-5, A-UNINIT-6, A-UNINIT-7, A-UNINIT-9 | game_tests `UnsetMembers.*` | `server/docker/memcheck.sh` (by hand) |
| A-NUL | game_tests `MissingPubFile.*` (the five loaders of one file that never check `FileOpen`); world_tests (every pub and map file read) | the asan preset; `server/docker/memcheck.sh` (by hand) |
| A-IDTABLE | game_tests `PlayersById.*` | the asan fuzz |
| A-SCROLLHOME | world_tests `WorldHomeScroll.*` (no inn file; a home past the inns on a world of 282 maps; a rescuemap past the maps; an inn spawning on map 0 and past the maps; a home in the inns; view_edge_updates off and on) | the asan preset |
| A-WARPGUARD | world_tests `WorldWarpGuard.*` (`Player_Warp` to maps 0, -1 and past the maps, staying and leaving; the idle warp to maps 0 and past the maps) | the asan preset |
| A-INNSLEEP | world_tests `WorldInnSleep.*` (an innkeeper one past the inns gives no night; the last inn's night as before) | the asan preset |
| A-WELCOMEMAP | world_tests `WorldClientMaps.*` (the welcome's map file of maps 0, 283 and 64008 of 282, then map 1; map 1 before a login) | the asan preset |
| A-WARPACCEPT | world_tests `WorldWarpAccept.*` (an Accept and a Take of map 0 with no warp; a Take of a warp already accepted) | the asan preset |
| A-NOMAP | world_tests `WorldNoMap.*` (a drop, an arena fighter leaving and a light guide's $w between a warp's Take and its Accept) | the asan preset |
| A-ADMINTARGET | world_tests `WorldAdminTarget.*` ($w from a light guide and a high game master, and $j, with no name and with the name of a character at the welcome) | the asan preset |
| A-RELOADMAP | world_tests `WorldReloadMap.*` ($r map on the last of 2 maps) | `server/docker/memcheck.sh` with `REDZONE=128` (by hand) |
| A-SEH | server_tests `FaultTranslator.*` (where the build has it) | the MSVC presets |
| A-AV-n | (no site yet) | |

## CHANGELOG.md, Server

| item | quick | gate (as well) |
|---|---|---|
| Unreleased `[game] action_timer_counts_date` | A-ACTIONDATE | |
| Unreleased `[game] guild_create_all_members` | A-GUILDCREATE | |
| Unreleased `[game] npc_talk_scale`, `npc_talk_map_gap_ms`, `npc_talk_same_npc_gap_ms`, `npc_talk_rate_override` | A-NPCTALK | |
| Unreleased `[sln]`, the SLN check-in and the bot marker | A-SLN | |
| Unreleased `[server] view_edge_updates` | A-VIEWEDGE | |
| Unreleased the Scroll of Recall from a home past the inns, a warp to a map that is not one, the night one past the inns | A-SCROLLHOME, A-WARPGUARD, A-INNSLEEP | |
| Unreleased a map a client names (the welcome's map file, a Warp Take or Accept with no warp), a player with no map mid-warp, an admin command naming a connection at the login, $r map on the last map | A-WELCOMEMAP, A-WARPACCEPT, A-NOMAP, A-ADMINTARGET, A-RELOADMAP | |
| Unreleased a missing pub file read at start-up, values the original never set | A-NUL, A-UNINIT-4, A-UNINIT-5, A-UNINIT-6, A-UNINIT-7, A-UNINIT-8, A-UNINIT-9, A-DIRCLOSE | |
| Unreleased `[game] count_levelup_kills` | A-LEVELUPKILL | |
| Unreleased `[game] restore_hp_on_respawn` | A-RESPAWNHP | |
| Unreleased `[game] drop_stale_trades` | A-TRADESTALE | |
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
