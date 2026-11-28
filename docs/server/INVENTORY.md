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


## Generated: units

| unit | .cpp lines | .h lines | first comment |
|---|---:|---:|---|
| Banned | 200 | 48 | One ban: an ip ( a part may be * ), an hdid, its type, and how many seconds it lasts from ban_date. |
| Chestcontrol | 144 | 41 | The chests: refills their slots and shows the change to the players standing at them. |
| Classvalue | 15 | 39 | A class from the pub class file: its stat group and the stats it adds. |
| Classvalues | 146 | 46 | The classes, read from the pub/dat*.ecf files. |
| Doorcontrol | 58 | 33 | Closes the open doors again. |
| Effectcontrol | 172 | 44 | The map effects: quakes, hp and tp drain, and spikes. |
| Eventcontrol | 122 | 40 | The map events: the evacuations and the arenas. |
| Filecache | 194 | 72 | The top players and the top guilds, kept between runs in cache/players.chk and cache/guilds.chk. |
| Gamecontrol | 117 | 35 | The game's formulas: experience per level, hit rate, armor and element damage. |
| GameServer | 85 | 0 |  |
| Innvalue | 15 | 44 | An inn: where its citizens spawn and sleep, the alternate spawn, and its three questions and answers. |
| Innvalues | 177 | 47 | The inns, read from pub/din001.eid: where their citizens spawn and sleep, and their three questions. |
| Itemchest | 15 | 40 | One slot of a map chest. |
| Itemground | 14 | 37 | An item lying on a map. |
| Itemvalue | 19 | 95 | The item types of the pub item file that the server acts on. |
| Itemvalues | 362 | 78 | The items, read from the pub/dat*.eif files. |
| Jukebox | 16 | 33 | A map's jukebox: the last track and when it played. |
| Jukeboxcontrol | 101 | 38 | The jukeboxes: the track playing on each map that has one. |
| Killcounter | 22 | 32 | A player's kills today. |
| Killcounters | 122 | 40 | The kills of each player, in 27 lists by the first letter ( a to z, then the rest ), kept in cache/kills.chk. |
| Learnitem | 19 | 44 | A spell a skill master teaches: its price and what it needs. |
| Learnvalue | 68 | 41 | A skill master: the skills it teaches and what each needs. |
| Learnvalues | 198 | 47 | The skill masters, read from pub/dsm001.emf. |
| Logins | 122 | 52 | The connection guard: an ip that just connected is held off for a while; reserved names get a pass. |
| MainForm | 339 | 111 | The server's main form: the listening socket, the database, the 10 ms game timer and every controller. |
| Map | 42 | 80 | One map: its size and type, its tiles, warps, chests, npcs and the items on its ground. |
| Mapchest | 22 | 37 | A chest on a map: its spot, the key it needs and its slots. |
| Mapcontrol | 1555 | 137 | The maps, read from maps/<id>.emf: their tiles, warps, doors, chests, npcs and the items on the ground. |
| Mapobject | 18 | 52 | The special tiles, by their value ( the map file's tile code less one ). |
| Mapwarp | 20 | 35 | A warp tile: stepping on from_x, from_y goes to dest_map at to_x, to_y. |
| Msgboard | 22 | 34 | A post on a message board. |
| Msgboardcontrol | 372 | 64 | The 8 message boards, kept in pub/dbb001.ebf. |
| Mysqlcontrols | 470 | 68 | The database: direct queries while the server starts, and the queue of queries the database thread runs. |
| Mysqltask | 62 | 77 | The queue of queries for the database thread; the server and the thread share it under a critical section. |
| MySQLthread | 87 | 39 | The database thread: runs the queued queries one by one and hands each result to the server. |
| Newscontrol | 81 | 33 | The news lines from config/news.ini. |
| Npc | 54 | 74 | An npc standing on a map. |
| Npccontrol | 873 | 55 | Moves the npcs on every map: their respawns, wandering, chases, attacks and talk. |
| Npcdrop | 15 | 33 | One drop of an npc: the item, the amounts and the rate. |
| Npcvalue | 45 | 60 | An npc's record: its stats, drops and talk lines. |
| Npcvalues | 385 | 70 | The npcs, read from the pub/dtn*.enf files, with their drops ( pub/dtd001.edf ) and talk ( pub/ttd001.etf ). |
| Packets | 10749 | 367 | The game server: reads each player's packets and answers them, and runs the timed work of the game. |
| Player | 190 | 277 | A connection and, once logged in, its character: the account, the stats, the items and the state of play. |
| Playercommand | 17 | 84 | A packet held back in a player's action queue until its turn. |
| Playerinventory | 15 | 31 | An item and its amount, in the inventory, the bank or a trade. |
| Playerquest | 20 | 35 | A quest a player is on: its state, its file's version and the counts of its rules. |
| Players | 1502 | 91 | Every connection, in order and by socket handle, with what is done to a player's items, spells and party. |
| Playerskill | 15 | 31 | A spell a player knows, and its level. |
| Quest | 17 | 37 | A quest file: its name, version and states. |
| Questcounter | 114 | 42 | The finish counts of one quest, by player name ( lower case ). |
| Questcounterlist | 22 | 32 | How many times a player finished a quest today. |
| Questcounters | 109 | 37 | How often each player finished each quest, one cache/quest<id>.chk file per quest. |
| Questengine | 637 | 96 | The quests, read from quests/00001.txt and up: each quest's states, their actions, and the rules that move on. |
| Queststate | 38 | 87 | The actions a quest state can take. |
| Questtype | 16 | 31 | A name the quest files use, and its id. |
| Serial | 306 | 49 | The server's licence, from config/serial.ini, and the registered name in pub/dvf001.evf. |
| Settings | 486 | 107 | The server's settings, from config/server.ini. |
| Shopcraft | 19 | 33 | A craft of a shop: the item and its four ingredients. |
| Shopitem | 15 | 33 | A trade of a shop: the item, its prices and the most at once. |
| Shopvalue | 44 | 45 | A shop: the items it trades and the items it crafts. |
| Shopvalues | 319 | 96 | A pair of numbers; the union names the pair for each use ( x and y, item and amount, min and max damage, .. ). |
| Skillvalue | 15 | 62 | A spell from the pub spell file: its costs, cast time, target and damage. |
| Skillvalues | 256 | 55 | The spells, read from the pub/dsl*.esf files. |
| Weaponmap | 24 | 40 | Tells the ranged weapons by their graphic. |
| Wedding | 18 | 39 | A wedding at a priest: the two players, whether each has said yes, and the step it has reached. |
| Weddings | 316 | 45 | The weddings in progress, one a priest; each ceremony runs as a script on a countdown. |

## Generated: borland

| construct | files | hits | files (when few) |
|---|---:|---:|---|
| VCL form/app | 7 | 19 | GameServer.cpp, MainForm.cpp, MainForm.h, Newscontrol.cpp, Packets.cpp, Serial.cpp, Settings.cpp |
| ScktComp sockets | 8 | 68 | MainForm.cpp, MainForm.h, Packets.cpp, Packets.h, Player.cpp, Player.h, Players.cpp, Players.h |
| BDE database | 5 | 95 | MainForm.h, Mysqlcontrols.cpp, MySQLthread.cpp, Mysqlthread.h, Packets.cpp |
| TThread/sync | 5 | 10 | Mysqlcontrols.cpp, Mysqltask.cpp, Mysqltask.h, MySQLthread.cpp, Mysqlthread.h |
| AnsiString (String) | 86 | 972 |  |
| TStringList | 22 | 22 |  |
| TDateTime/TTimeStamp | 19 | 165 |  |
| SysUtils conv | 18 | 255 |  |
| Borland RTL random | 10 | 65 |  |
| __fastcall | 4 | 24 | MainForm.cpp, MainForm.h, MySQLthread.cpp, Mysqlthread.h |
| Borland STL headers | 65 | 325 |  |
| io.h/dirent/fstream.h | 5 | 5 | Filecache.cpp, Killcounters.cpp, Msgboardcontrol.cpp, Questcounter.cpp, Questcounters.cpp |
| Windows API | 6 | 18 | GameServer.cpp, MainForm.cpp, MySQLthread.cpp, Packets.cpp, Players.cpp, Serial.cpp |

## Generated: sql

| where | statement (first lines) |
|---|---|
| Banned.cpp:17 | `this->db_handle->Query("SELECT bandate, permanent, ipaddress, serial_h FROM endl_banlist"); if (this->db_handle->GetResultCount() > 0) { while (!this->db_handle->ResultAtEnd())` |
| Mysqlcontrols.cpp:54 | `ExecDrop("UPDATE endl_characters SET online = 0 WHERE online = 1"); ExecDrop("DELETE FROM endl_server"); String connect_string = "INSERT INTO endl_server (version, characters, connections, players, uptime, upload, " "download) VAL` |
| Mysqlcontrols.cpp:55 | `ExecDrop("DELETE FROM endl_server"); String connect_string = "INSERT INTO endl_server (version, characters, connections, players, uptime, upload, " "download) VALUES ("; connect_string = connect_string + "'" + IntToStr(version_maj` |
| Mysqlcontrols.cpp:56 | `String connect_string = "INSERT INTO endl_server (version, characters, connections, players, uptime, upload, " "download) VALUES ("; connect_string = connect_string + "'" + IntToStr(version_major) + "." + IntToStr(version_minor) +` |
| Mysqlcontrols.cpp:62 | `Query("SHOW TABLE STATUS FROM endless_db"); while (!GUI->myquery->Eof) { if (GUI->myquery->Fields->Fields[0]->AsString == "endl_accounts")` |
| Mysqlcontrols.cpp:103 | `Query("SELECT privilege, name, title, level, experience, gender FROM endl_characters WHERE privilege = 0 ORDER " "BY experience desc LIMIT 100"); LoadCachedPlayers(); }` |
| Mysqlcontrols.cpp:111 | `Query("SELECT ident_guild, guild, SUM(level) as exptotal, MAX(level) as exphigh, COUNT(ident_guild) as members " "FROM endl_characters WHERE LENGTH(ident_guild) > 1 AND privilege = 0 GROUP BY ident_guild desc ORDER BY " "exptotal ` |
| Mysqlcontrols.cpp:173 | `String query = "UPDATE endl_server SET "; query = query + "uptime = " + IntToStr(uptime) + ","; query = query + "connections = " + IntToStr(connections) + ","; query = query + "players = " + IntToStr(players) + ",";` |
| Packets.cpp:78 | `this->mysql_controls->Query("SELECT * FROM endl_wordfilter"); this->wordfilter = new TStringList(); while (!this->mysql_controls->ResultAtEnd()) {` |
| Packets.cpp:836 | `"UPDATE endl_accounts SET banned = 1 WHERE ident = " + IntToStr((DWORD)account_ban_target->account_ident)); } }` |
| Packets.cpp:869 | `"UPDATE endl_accounts SET banned = 1 WHERE ident = " + IntToStr((DWORD)ip_ban_target->account_ident)); this->mysql_controls->Mysql_SubmitExec(ip_ban_target->account_ident, "INSERT INTO endl_banlist (bandate,permanent,executor,ipad` |
| Packets.cpp:872 | `"INSERT INTO endl_banlist (bandate,permanent,executor,ipaddress,serial_h,reason) " "VALUES (NOW(),1,'" + player->name + "','" + ip_ban_target->remote_ip + "','" + ip_ban_target->hdid + "','perm-ban by HGM'");` |
| Packets.cpp:1059 | `"SELECT ident_guild, guild, SUM(level) as exptotal, MAX(level) as exphigh, " "COUNT(ident_guild) as members FROM endl_characters WHERE LENGTH(ident_guild) > 1 AND " "privilege = 0 GROUP BY ident_guild desc ORDER BY exptotal desc L` |
| Packets.cpp:1395 | `"SELECT ident, account, DECODE(password,'eoeokeyendl') as password, type, signup, serial_c, serial_h, " "ipaddress, banned FROM endl_accounts WHERE account = '" + login_account + "' LIMIT 1"); return true;` |
| Packets.cpp:1409 | `"SELECT ident, account, DECODE(password,'eoeokeyendl') as password, type, signup, serial_c, serial_h, " "ipaddress, banned FROM endl_accounts WHERE ident = '" + IntToStr((DWORD)player->account_ident) + "' LIMIT 1"); return true;` |
| Packets.cpp:1437 | `"SELECT ident, account, DECODE(password,'eoeokeyendl') as password, type, signup, serial_c, serial_h, " "ipaddress, banned FROM endl_accounts WHERE account = '" + this->mysql_controls->Db_SanitizeString(data) + "' LIMIT 1"); retur` |
| Packets.cpp:1453 | `"SELECT ident, account, DECODE(password,'eoeokeyendl') as password, type, signup, serial_c, serial_h, " "ipaddress, banned FROM endl_accounts WHERE account = '" + account + "' LIMIT 1"); return true;` |
| Packets.cpp:1481 | `"DELETE FROM endl_characters WHERE ident = " + IntToStr(character_id) + " AND ident_account = " + IntToStr((DWORD)player->account_ident)); this->mysql_controls->file_cache->characters_count--; if (player->character_slots[0])` |
| Packets.cpp:1610 | `data, "SELECT ident FROM endl_characters WHERE name = '" + character_name + "' LIMIT 1"); return true; } }` |
| Packets.cpp:2135 | `"UPDATE endl_characters SET online = 1 WHERE ident = " + IntToStr(player->character_id)); this->players->UpdatePeakOnline(); return true; }` |
| Packets.cpp:4674 | `"UPDATE endl_guilds SET money = money + " + IntToStr(player->item_change_count) + " WHERE tag = '" + player->guild_tag + "'"); this->Client_SendEncoded(player, AC_BUY, OP_GUILD, EO_EncodeNumber(player->item_change_remaining, 4));` |
| Packets.cpp:4706 | `data, "SELECT " + rank_field + " FROM endl_guilds WHERE tag = '" + player->guild_tag + "' LIMIT 1"); return true; } // .. Guild Kick: the leader removes a member; an offline one goes through the database` |
| Packets.cpp:4735 | `"SELECT ident_guild, ident_rank FROM endl_characters WHERE name = '" + kick_member_name + "' AND ident_guild = '" + player->guild_tag + "' LIMIT 1"); return true; }` |
| Packets.cpp:4786 | `"UPDATE endl_guilds SET description = '" + this->mysql_controls->Mysql_SanitizeString(rest, false) + "' WHERE tag = '" + player->guild_tag + "'"); this->Client_SendEncoded(player, AC_RESULT, OP_GUILD, EO_EncodeNumber(GuildReply_Up` |
| Packets.cpp:4795 | `String out = "UPDATE endl_guilds SET "; out.Insert("rank1 = '" + this->mysql_controls->Mysql_SanitizeString(PacketReader_GetBreakString(), false) + "',", out.Length() + 1); out.Insert("rank2 = '" + this->mysql_controls->Mysql_Sani` |
| Packets.cpp:4846 | `"SELECT description FROM endl_guilds WHERE tag = '" + player->guild_tag + "' LIMIT 1"); return true; } if (view_info_type == GuildInfoType_Ranks)` |
| Packets.cpp:4853 | `"SELECT rank1,rank2,rank3,rank4,rank5,rank6,rank7,rank8,rank9 FROM endl_guilds WHERE tag = '" + player->guild_tag + "' LIMIT 1"); return true; }` |
| Packets.cpp:4860 | `data, "SELECT money FROM endl_guilds WHERE tag = '" + player->guild_tag + "' LIMIT 1"); return true; } }` |
| Packets.cpp:4885 | `String info_query = "SELECT ident_rank, name, rank FROM endl_characters WHERE ident_guild = '" + info_guild + "' ORDER BY ident_rank, name LIMIT 100"; this->mysql_controls->Mysql_SubmitQuery(DbQueryType_GuildMemberList, player->pl` |
| Packets.cpp:4912 | `String info_query = "SELECT * FROM endl_guilds WHERE tag = '" + info_guild + "' LIMIT 1"; this->mysql_controls->Mysql_SubmitQuery(DbQueryType_GuildInfo, player->player_id, player->query_id, data, info_query); return true;` |
| Packets.cpp:5044 | `"SELECT name FROM endl_guilds WHERE name = '" + guild_create_name + "' OR tag = '" + tag_upper + "'"); return true; } // .. Guild Use: a recruiter takes in the player who asked them` |
| Packets.cpp:5068 | `"SELECT * FROM endl_guilds WHERE tag = '" + player->guild_tag + "' LIMIT 1"); return true; } // .. Guild Accept: a player agrees to be in a guild that is being made` |
| Packets.cpp:5171 | `"SELECT name FROM endl_guilds WHERE name = '" + guild_request_name + "' OR tag = '" + tag + "' LIMIT 1"); return true; }` |
| Packets.cpp:5761 | `"UPDATE endl_characters SET partner = 'DV-' WHERE name = '" + marriage_name + "'"); } player->partner_name = ""; String divorce_msg = EO_EncodeNumber(MarriageReply_Success, 2);` |
| Packets.cpp:6193 | `"UPDATE endl_accounts SET lastvisit = '" + login_now.DateString() + "' WHERE ident = " + IntToStr(ident)); mysql_controls->Mysql_SubmitQuery_FromCallback(DbQueryType_LoginCharacters, player->player_id, player->query_id, "", "SELEC` |
| Packets.cpp:6196 | `"SELECT * FROM endl_characters WHERE ident_account = " + IntToStr((DWORD)player->account_ident) + " ORDER BY level DESC LIMIT 3"); return; }` |
| Packets.cpp:6221 | `String character_create_sql = "INSERT INTO endl_characters (ident_account, ident_guild, ident_class, name, " "signup, gender, hairmodal, haircolor, skincolor, nav_map, nav_x, nav_y, hp_max, hp_now, mp_max, mp_now, " "sp_max, clien` |
| Packets.cpp:6240 | `"SELECT * FROM endl_characters WHERE ident_account = " + IntToStr((DWORD)player->account_ident) + " ORDER BY level DESC LIMIT 3"); mysql_controls->file_cache->characters_count++; return;` |
| Packets.cpp:6295 | `String account_create_sql = "INSERT INTO endl_accounts (account, password, realname, location, email, signup, " "lastvisit, serial_c, serial_h , ipaddress, banned) VALUES ("; account_create_sql = account_create_sql + "'" + create_` |
| Packets.cpp:6338 | `"UPDATE endl_accounts SET password = ENCODE('" + Account_EncodePassword(new_password) + "','eoeokeyendl') WHERE ident = " + IntToStr((DWORD)player->account_ident)); return; }` |
| Packets.cpp:6358 | `"SELECT ident_guild, ident_rank FROM endl_characters WHERE name = '" + rank_lookup_char_name + "' AND ident_guild = '" + player->guild_tag + "' LIMIT 1"); return; }` |
| Packets.cpp:6400 | `"UPDATE endl_characters SET ident_rank = " + IntToStr(rank_change_token) + ", rank = '" + player->guild_query_text + "' WHERE name = '" + rank_change_char_name + "' AND ident_guild = '" + player->guild_tag + "'"); Client_SendEncod` |
| Packets.cpp:6425 | `"UPDATE endl_characters SET ident_guild = '0', ident_rank = 9, guild = '', rank = '' WHERE name = '" + guild_kick_char_name + "' AND ident_guild = '" + player->guild_tag + "'"); Client_SendEncoded(player, AC_RESULT, OP_GUILD, EO_E` |
| Packets.cpp:6546 | `"SELECT ident_rank, name FROM endl_characters WHERE ident_rank < 3 AND ident_guild = '" + guild_info_tag + "' ORDER by ident_rank asc LIMIT 20"); return; }` |
| Packets.cpp:6624 | `String guild_create_sql = "INSERT INTO endl_guilds (tag, name, description, money, signup, rank1, rank2 ) " "VALUES ("; guild_create_sql = guild_create_sql + "'" + UpperCase(guild_create_tag) + "',"; guild_create_sql = guild_creat` |
| Packets.cpp:6672 | `"UPDATE endl_guilds SET money = " + IntToStr(guild_join_money) + " WHERE tag = '" + player->guild_tag + "'"); other->guild_tag = guild_join_tag; other->guild_name = guild_join_name;` |
| Players.cpp:287 | `String query = "UPDATE endl_characters SET "; query.Insert("ident_class = " + IntToStr(player->class_id), query.Length() + 1); query.Insert(",ident_rank = " + IntToStr(player->guild_rank_id), query.Length() + 1); query.Insert(",id` |

## Generated: columns

- **(Db_Get*/FieldByName labels)**: account, alignment_good, banned, citizenship, clientusge, description, eq_armlet_l, eq_armlet_r, eq_armor, eq_belt, eq_boots, eq_bracer_l, eq_bracer_r, eq_gloves, eq_hat, eq_necklage, eq_pants, eq_ring_l, eq_ring_r, eq_shield, eq_weapon, experience, exphigh, exptotal, gender, guild, haircolor, hairmodal, hp_max, hp_now, ident, ident_account, ident_class, ident_guild, ident_rank, invblob, invblob2, invblob3, invblob4, ipaddress, level, locker_bank, members, money, money_bank, mp_max, mp_now, name, nav_direction, nav_map, nav_x, nav_y, partner, password, permanent, privilege, questblob, questblob2, questcache, rank, rank1, rank2, rank3, rank4, rank5, rank6, rank7, rank8, rank9, serial_h, signup, sitting, skill_points, skillblob, skillblob2, skincolor, sp_max, stat_agility, stat_charisma, stat_constitution, stat_intelligence, stat_points, stat_strenght, stat_wisdom, tag, title, type, word
- **(UPDATE builders)**: connections, download, most, players, upload, uptime
- **endl_accounts**: account, banned, email, ident, ipaddress, lastvisit, location, password, realname, serial_c, serial_h, signup
- **endl_banlist**: bandate, executor, ipaddress, permanent, reason, serial_h
- **endl_characters**: clientusge, experience, gender, guild, haircolor, hairmodal, hp_max, hp_now, ident, ident_account, ident_class, ident_guild, ident_rank, level, money_bank, mp_max, mp_now, name, nav_map, nav_x, nav_y, online, partner, privilege, rank, signup, skincolor, sp_max, title
- **endl_guilds**: description, money, name, rank1, rank2, rank3, rank4, rank5, rank6, rank7, rank8, rank9, signup, tag
- **endl_server**: characters, connections, download, players, upload, uptime, version

## Generated: config

| key (lower case) | type | field |
|---|---|---|
| servername | String | server_name |
| mysqlhost | String | mysql_host |
| mysqlport | Int | mysql_port |
| welcomemessage | String | welcome_message |
| joinmessage | String | join_message |
| port | Int | port |
| maxplayers | Int | max_players |
| maxconnections | Int | max_connections |
| maxclones | Int | max_clones |
| maxmaps | Int | max_maps |
| maxquests | Int | max_maps |
| startmap | Int | start_map |
| startx | Int | start_x |
| starty | Int | start_y |
| rescuemap | Int | rescue_map |
| rescuex | Int | rescue_x |
| rescuey | Int | rescue_y |
| jailmap | Int | jail_map |
| jailx | Int | jail_x |
| jaily | Int | jail_y |
| adminlevel1 | Int | spy_and_light_guide_flood_rate |
| adminlevel2 | Int | guardian_flood_rate |
| adminlevel3 | Int | game_master_flood_rate |
| adminlevel4 | Int | high_game_master_flood_rate |
| accountlock | Bool | account_lock |
| accesslock | Bool | access_lock |
| maxkills | Int | max_kills |
| serverstatus | Bool | server_status |
| memorymap | Bool | memory_map |
| sqlqueque | Bool | sql_queue |
| sqlsmart | Bool | sql_smart |
| dbshutdown | Bool | db_shutdown |
| mmtimer | Bool | mm_timer |
| refreshtime | Int | refresh_minutes |
| popupstyle | Int | popup_style |
| groupmax | Int | group_max |
| groupbalance | Int | group_balance |
| chatlog | Bool | chat_log |
| loginprotection | String | join_message |

## Generated: files

| path literal | unit |
|---|---|
| ./cache/ | Questcounters.cpp |
| ./cache/cacheok.chk | Filecache.cpp |
| ./cache/guilds.chk | Filecache.cpp |
| ./cache/kills.chk | Killcounters.cpp |
| ./cache/players.chk | Filecache.cpp |
| ./cache/quest | Questcounter.cpp |
| ./config/news.ini | Newscontrol.cpp |
| ./config/serial.ini | Serial.cpp |
| ./config/server.ini | Settings.cpp |
| ./maps/ | Mapcontrol.cpp |
| ./pub/ | Itemvalues.cpp |
| ./pub/dat | Classvalues.cpp |
| ./pub/dbb001.ebf | Msgboardcontrol.cpp |
| ./pub/din001.eid | Innvalues.cpp |
| ./pub/dsl | Skillvalues.cpp |
| ./pub/dsm001.emf | Learnvalues.cpp |
| ./pub/dtd001.edf | Npcvalues.cpp |
| ./pub/dtn | Npcvalues.cpp |
| ./pub/dts001.esf | Shopvalues.cpp |
| ./pub/dvf001.evf | Serial.cpp |
| ./pub/ttd001.etf | Npcvalues.cpp |
| ./quests/ | Questengine.cpp |
| .\\logs\\boot.log | MainForm.cpp |
| .\\logs\\chat | Packets.cpp |
| .\\logs\\error.log | MainForm.cpp |
| config | Packets.cpp |

## Generated: quirks

- The per-character save in the game tick does not run, because its gate is shut at the top of every tick
- When a partner leaves during the vows, the wedding countdown is compared with 1 instead of set to 1
- A map id of 0 or less is compared with 1 instead of set to 1, so the tile lookup would read `maps[-1]`
- A spell list longer than 255 characters is saved whole in `skillblob`, and its tail is saved again in `skillblob2`
- `ResetMap` leaves a kept map's file text in memory, and reads the next map's record to do it
- A member over the kill limit sets the share to 0 for every later member and for the killer
- Learning a spell checks its intelligence requirement against wisdom, and its wisdom requirement against intelligence
- The 27th kill list, for names that do not start with a to z, is left out of the end-of-day clear and the save
- The character-pick reply sends wisdom before intelligence, the other way round from the seven other stat packets
- The item loader reads each item's strength requirement from position 41 of its record, inside the class requirement
- Small ones with no effect
