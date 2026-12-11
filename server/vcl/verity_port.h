// Port settings the adapted units read (ADAPTATIONS.md A-ARENAS, A-IMPORTPW, A-LICENCE, A-PWHASH, A-RESUME,
// A-STEPSYNC, A-VERSIONS, A-WARPLEVELS). Set once by the application from config/verity.ini.
#pragma once

#include <cstddef>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

namespace System {
class AnsiString;
}
namespace Scktcomp {
class TCustomWinSocket;
}
namespace Dbtables {
class TQuery;
}
namespace Sysutils {
struct TTimeStamp;
}

namespace verity::port {

using System::AnsiString;

// licence = on in port.ini: the original's licence check runs as written. Off (the default, the author's decision):
// the listener opens without a licence and the periodic registration check does not close it.
bool LicenceRequired();
void SetLicenceRequired(bool required);

// A-STEPSYNC: [server] refused_step_refresh. On (the default): a step the original refuses without a word, onto a
// tile an npc stands on, gets the refresh the original sends when the client is more than 3 tiles off, so the client
// is put back where the server has it. Off: the original's silence, exactly.
bool RefusedStepRefresh();
void SetRefusedStepRefresh(bool refresh);

// A-VIEWEDGE: [server] view_edge_updates. Off (the default): the original's recipients, byte for byte. On: a step out
// of a client's view, and the kill of an npc that client shows, also reach it (verity::viewedge, below).
bool ViewEdgeUpdates();
void SetViewEdgeUpdates(bool on);

// A-LEVELUPKILL: [game] count_levelup_kills. Off (the default): the kill of an npc that levels its killer up returns
// after the level-up reply (NPC CONFIRM, MAGIC's for a spell) without firing the KilledNpcs quest triggers, as in the
// original, so that kill never counts toward a quest. On: the triggers fire after that reply, as after any other kill.
bool CountLevelUpKills();
void SetCountLevelUpKills(bool on);

// A-RESPAWNHP: [game] restore_hp_on_respawn. Off (the default): a player who dies respawns with 0 hp, which is saved
// and read back at the next login as it is, as in the original, until the minute's recovery. On: the respawn sets hp
// to the player's max hp, as an inn's sleep does, and sends the minute recovery's own hp and tp packet (GAMEBAR SET).
bool RestoreHpOnRespawn();
void SetRestoreHpOnRespawn(bool on);

// A-TRADESTALE: [game] drop_stale_trades. Off (the default): a trade add, remove or agree from a player whose trade is
// over (closed by either side, the partner gone or on another map) makes the handler return false and the server
// close the connection, as in the original: an agree that crosses the partner's close on the wire drops the player.
// On: the packet is dropped and the trade closed on the sender's side (TRADE CLOSE), the connection kept.
bool DropStaleTrades();
void SetDropStaleTrades(bool on);

// A-GUILDCREATE: [game] guild_create_all_members. Off (the default): a guild being made takes in only the first
// player, in the server's player list, of those who agreed to it, as in the original (Players::GuildSetMemberInfo
// stops after one). On: every one of them still in the game, and not in a guild by then, becomes a member.
bool GuildCreateAllMembers();
void SetGuildCreateAllMembers(bool on);

// A-NPCTALK: [game] npc_talk_scale, npc_talk_map_gap_ms, npc_talk_same_npc_gap_ms, npc_talk_rate_override
// (src/npctalk/NpcTalk.h; the application sets them, PortNpcTalk.h). With the defaults each returns the original's at
// once and keeps nothing: NpcTalkRate the data's rate, NpcTalkAllowed true. NpcTalkRate is the rate Npcvalues.cpp
// RollTalk compares its roll with (the roll is drawn either way, so the random numbers run as the original's).
// NpcTalkAllowed is asked by NpcController::Tick for a line an npc of ENF id `npc_id` rolled on map `map_id`, before
// the npc is marked to say it; it reads the game clock (Now()).
int NpcTalkRate(int npc_id, int rate);
bool NpcTalkAllowed(int map_id, int npc_id);

// A-WARPLEVELS: [game] ignore_warp_levels. Off (the default): a map file's bytes stay as the file has them, so every
// warp keeps the level it asks for, as in the original. On: MapFileRead clears the level of every warp in the bytes
// and gives the file a changed id (src/maps/WarpLevels.h), so the server's checks pass and every client downloads the
// changed map through the original's own map download and passes its own check too.
bool IgnoreWarpLevels();
void SetIgnoreWarpLevels(bool ignore);
// Called by MapContainer with each map file's bytes as it reads them from maps/<id>.emf (LoadMap, ParseMapFile,
// ReadRawFile): with ignore_warp_levels on, the bytes as above; off, nothing.
void MapFileRead(AnsiString& bytes);

// --- A-VERSIONS: [game] clients. With the default, 0.0.28 alone, a 0.0 client goes through the original's version
// check exactly as before. ---

// The init packet's version, before the original checks it: the raw init reply that refuses the client (reply 1
// naming the version to get, or reply 20, an incompatible protocol), or "" to let the original's check run. A client
// let through is marked as a 0.3 connection or not.
AnsiString ClientVersionRefusal(Scktcomp::TCustomWinSocket* socket, int major, int minor, int patch);
// The connection's client is a 0.3.29K client: the 0.3 behaviour applies to it.
bool ClientIsV03(Scktcomp::TCustomWinSocket* socket);
// [game] clients serves the 0.3.29K client (alone or with 0.0.28).
bool ServesV03();
// [v03] account_reply_timeout_s: the seconds a 0.3.29K client waits after the account name's check before it sends
// the new account (ACCOUNT CONFIG).
int V03AccountReplyTimeout();
// [v03] skins, hair_styles, name_max_length: LOGIN CONFIG's create limits, which a 0.3 connection's create follows.
int V03Skins();
int V03HairStyles();
int V03NameMaxLength();
// [v03] barber_price_per_level: a 0.3 connection's haircut costs this times the level.
int V03BarberPricePerLevel();
// [v03] captcha_kills (0: off) and captcha_reward_exp: S9's captcha.
int V03CaptchaKills();
int V03CaptchaRewardExp();
// [v03] boss_bars, item_lookup, hotswap: S6's boss bars, S7's lookups and S4's weapon swap (each on by default; off
// gives the request 1.0.0's answer).
bool V03BossBars();
bool V03ItemLookup();
bool V03Hotswap();
// [v03] show_others_tp: A-V03-TPOTHERS (off by default).
bool V03ShowOthersTp();

// --- A-PWHASH: [security] password_hash. With legacy (the default) every function below gives the original's text
// and behaviour exactly: the empty string, the mirrored password itself, the original comparison. ---

// argon2id is on.
bool PasswordHashing();
// "password_hash, " for a column list (SELECT, INSERT), or "".
AnsiString PasswordHashColumn();
// What goes into ENCODE(...): the mirrored password (legacy), or "" (argon2id: no reversible copy is kept).
AnsiString LegacyPasswordText(const AnsiString& mirrored);
// The INSERT value for password_hash: "'<PHC string>'," or "".
AnsiString PasswordHashValue(const AnsiString& password);
// The UPDATE assignment: ", password_hash = '<PHC string>'" or "".
AnsiString PasswordHashAssignment(const AnsiString& password);
// The password check. legacy: typed == legacyDecoded, as the original compared. argon2id: the stored hash is
// verified in constant time; an account without one is checked the legacy way (and an empty legacy value never
// matches). When the account should be rewritten (upgrade_on_login, or a hash made with other parameters),
// `upgradedHash` receives the new PHC string; otherwise it is left empty.
bool PasswordMatches(const AnsiString& typed, const AnsiString& legacyDecoded, const AnsiString& storedHash,
                     AnsiString& upgradedHash);

// --- A-IMPORTPW: a password carried from EOSERV or etheos (docs/server/EOSERV_IMPORT.md 2.3), checked once. ---

// The carried passwords verity-server read from endl_import_passwords at start-up (accounts with no hash yet).
struct ImportedPassword {
    int ident = 0;
    std::string account;
    std::string scheme;
    std::string salt;
    std::string stored;
};
void SetImportedPasswords(const std::vector<ImportedPassword>& passwords);
std::size_t ImportedPasswordCount();
// The login callback, before its checks: `query` holds the account's row (its ident and password_hash), `packet`
// the LOGIN packet as the client sent it (the account, a break, the password as the player typed it, before the
// original's sanitising) and `sanitized` the password the original goes on with. When the account has no
// password_hash and a carried password, and the typed one is the one the source server stored, the very next
// PasswordMatches (a few lines on, in the same callback) is true and gives the Argon2id of `sanitized` (the
// original's rule, as for every argon2id password) as the hash to write. The carried password stays until a login
// finds that hash written (a login refused after the password check writes none).
// Under legacy, and for every other account, it does nothing.
void CheckImportedPassword(Dbtables::TQuery* query, const AnsiString& packet, const AnsiString& sanitized);

// --- A-PWTHREAD: the Argon2id work of a callback, done on the database thread. ---

// The database thread, with a SELECT's result in `query`, before it hands the result to the game thread: for a
// login, an account create or a password change (`queryType`, the task's `packet`) it does the Argon2id work that
// callback will ask for (the verify, the carried password's check, the hash to write) and keeps the results.
// PasswordMatches, CheckImportedPassword, PasswordHashValue and PasswordHashAssignment then take a kept result whose
// inputs are theirs, and do the work themselves only when none is. Every decision stays in the callback, so the
// replies and their order are unchanged; only the game thread no longer waits for the work. Under legacy it does
// nothing.
void PreparePasswordWork(int queryType, const AnsiString& packet, Dbtables::TQuery* query);

// --- A-RESUME: seamless reconnect for WebSocket clients (docs/server/PROTOCOL-EXT.md). With [network] resume = off,
// or for a client that never sent `hello` (every TCP client), each is a no-op and ResumeGranted is false. ---

// A LOGIN whose password did not match: true only when a resume on this socket granted this exact account within the
// last few seconds. One-shot: the call uses the grant up, so every other login fails exactly as the original's.
bool ResumeGranted(Scktcomp::TCustomWinSocket* socket, int accountIdent);
// The socket's player entered the game: a new token goes to the client, and the one it resumed with ends.
void ResumeEnteredGame(Scktcomp::TCustomWinSocket* socket, int accountIdent, int characterId);
// The account's password changed: its tokens end.
void ResumePasswordChanged(int accountIdent);

// --- A-DBERROR: a failed database statement, logged (server/vcl/PortDbError.cpp). ---

// Called inside the database thread's catch (...) for the task being run: writes "database: <query type> failed:
// <error>" to the server log, at most one line per kDatabaseErrorLogIntervalMs (the failures in between are counted
// on the next line). Never the statement's text, which can carry a password or a player's text. Nothing a client
// receives changes.
void DatabaseStatementFailed(int queryType);
inline constexpr long long kDatabaseErrorLogIntervalMs = 10000;
// Where the lines go (default: stderr as "[verity-server] ...") and the clock that spaces them (default: steady
// clock, in ms). Also resets the spacing. The application and the tests set them.
void SetDatabaseErrorLog(std::function<void(const std::string& line)> log, std::function<long long()> nowMs = {});

// --- A-LOGTEXT: a client's text in a line-based log (server/vcl/PortLogText.cpp). Always on: a security fix. ---

// The text with each control character (0x00 to 0x1F and 0x7F) written as \xNN, two capital hex digits (a newline is
// \x0A), and every other byte as it is (the whisper's 0xFF break byte among them): one entry stays one line of the
// chat log, error.log or the console, whatever a client put in it. Text without a control character is unchanged.
std::string LogText(const std::string& text);
AnsiString LogText(const AnsiString& text);

// --- A-ACTIONDATE: [game] action_timer_counts_date, the gap since a player's last action
// (server/vcl/PortActionGap.cpp). ---

bool ActionTimerCountsDate();
void SetActionTimerCountsDate(bool on);
// What ActionGapMs gives, with the switch on, for a gap it cannot read (a clock set back): past every caller's
// sanity limit, so the action counts as just in time.
inline constexpr long long kActionGapUnknownMs = 0x7FFFFFFFFFFFFFFFLL;
// The milliseconds from `last` to `now` that the action handlers (Packets.cpp) and the action queue (Players.cpp
// Tick) compare with their limits. Off (the default): the original's `now.Time - last.Time`, the times of day alone,
// so an action on a later day at an earlier time of day gives a negative gap, and the queue waits until the clock
// passes the last action's time of day. On: the date counted, (now.Date - last.Date) days plus (now.Time -
// last.Time), and a negative gap is kActionGapUnknownMs; the callers count a gap past their sanity limit (an idle
// player, a tick never set) as just in time, as the original does.
long long ActionGapMs(const Sysutils::TTimeStamp& now, const Sysutils::TTimeStamp& last);

// --- A-ACTIVITY: [server] activity_log, a console line per connection and session event (server/vcl/PortActivity.cpp).

// Where the lines go: the console, as "[verity-server] ...", or a test. Empty (the default) is off: every call below
// returns at once and nothing is recorded. Each line starts with the time of day, "22:14:03 ", from the host's local
// clock, or from the given clock (a test's).
void SetActivityLog(std::function<void(const std::string& line)> log, std::function<std::tm()> clock = {});
bool ActivityLogOn();
// A line as it is ("logout ..., resume window expired", main.cpp), and how a connection's lines name it: "#12
// account=alice character=Bob".
void ActivityLine(const std::string& line);
std::string ActivityWho(const Scktcomp::TCustomWinSocket& socket);
// The socket layer (ScktComp.cpp): a connection accepted; a socket error on it (the first is kept: a client's reset);
// its end, once per connection, with who ended it. A logout line comes first when it had a character in the game,
// unless its resume token is held for the window (Activity::heldForResume, set by main.cpp).
void ActivityConnected(Scktcomp::TCustomWinSocket* socket);
void ActivitySocketError(Scktcomp::TCustomWinSocket* socket, int code);
void ActivityEnded(Scktcomp::TCustomWinSocket* socket);
// The packet a server-closed connection was dropped for (Packets.cpp `Server_ClientRead`, `Player_HandlePacket`): a
// packet's handling starts (nothing named yet), its family and action are read, and the handler drops the connection.
// The disconnect line then ends "closed by the server (CHARACTER NEW)", or "(a packet too short to read)" for one
// dropped before its family and action were read.
void ActivityPacketStarted(Scktcomp::TCustomWinSocket* socket);
void ActivityPacketRead(Scktcomp::TCustomWinSocket* socket, int family, int action);
void ActivityPacketDropped(Scktcomp::TCustomWinSocket* socket);
// A reply of the resume service (main.cpp): "resume ok" or "resume refused reason=...", never the token. A resumed
// connection's login and entry into the game are the resume's own steps: they print no line of their own.
void ActivityResumeReply(Scktcomp::TCustomWinSocket* socket, const std::string& frame);
// The session (verity::activity::Sent), from what the units hold for it: an event's line; the login, whose account
// the connection's later lines name; the entry into the game, whose character they name.
void ActivitySession(Scktcomp::TCustomWinSocket* socket, const std::string& event, const std::string& detail = {});
void ActivityLoggedIn(Scktcomp::TCustomWinSocket* socket, const std::string& account);
void ActivityEnteredGame(Scktcomp::TCustomWinSocket* socket, const std::string& character);

} // namespace verity::port

struct Npc;
struct Packets;
struct Player;

// The 0.3.29K client's own requests (ADAPTATIONS.md A-V03-PAIRS), in server/src/v03 and built with the units: what a
// 0.3 connection gets for the pairs the original has no handler for.
namespace verity::v03 {

// A request from a 0.3 connection, its data decoded: true when it is one of the 0.3 pairs and was dealt with (the
// original's dispatch must not see it), false for every other pair, which goes on to the original as before.
bool HandlePacket(Packets* packets, Player* player, int family, int action, const System::AnsiString& data);

// S4, PAPERDOLL SWAP: K's action for an equip that put the worn item back in the inventory [code: K
// Packetcontrols.h AC_SWAP].
inline constexpr unsigned char kActionSwap = 35;
// Before the original's equip of a weapon or shield over a worn one, from a 0.3 connection with the new item in the
// inventory: the worn one comes off as PAPERDOLL DELETE takes it off (into the inventory, its bonuses removed). Its
// id, or 0 when nothing came off (a 0.0.28 connection, a free slot, a cursed item), and the original goes on as before.
int SwapOut(Packets* packets, Player* player, int item_id);
// SWAP's extra fields after the equip reply's slot: the item that came off and the amount of it now held; "" for 0.
System::AnsiString SwapReturned(Packets* packets, Player* player, int returned_item_id);

// A-V03-TITLE: the title a character enters the game with, from its saved one. A 0.0.28 connection gets the
// original's Mysql_SanitizeString (letters and spaces, lowered); a 0.3 connection its title as saved, without ';'.
System::AnsiString EnteredTitle(Packets* packets, Player* player, const System::AnsiString& saved);

// A-V03-CREATE: CHARACTER NEW's limits for the connection: the original's (a name of at most 12, hair styles 1 to
// 20, skins 0 to 3) for a 0.0.28 connection; [v03] name_max_length, hair styles 0 (bald) to hair_styles and skins for a
// 0.3 one.
int CreateNameMaxLength(Player* player);
int CreateMinHairStyle(Player* player);
int CreateHairStyles(Player* player);
int CreateSkins(Player* player);

// A-V03-CAPTCHA, S9: a kill's experience for its player, after the original's party share. With [v03] captcha_kills
// above 0, a 0.3 player is shown a captcha after that many kills; while it is unanswered every kill gives 0. The
// original's experience otherwise, for every 0.0.28 player and with the captcha off.
int CaptchaKill(Packets* packets, Player* player, int experience);

// A-V03-NAMES: the name a new character is saved with. A 0.0.28 connection, and any name K's box could not give: the
// original's sanitized name (lower case). A 0.3 connection: the name as typed, when it is the sanitized one with at
// most 2 capitals, none next to another (K's EditCaseMode_Name).
System::AnsiString CreatedName(Player* player, const System::AnsiString& sanitized, const System::AnsiString& typed);

// A-V03-LOOKS: what a 0.0.28 client is shown of a look only 0.3 gives, on a server that serves the 0.3.29K client: a
// skin past 3 as 0, a hair style past 20 as one of 1 to 20 (bald, 0, the 0.0.28 client draws as it is). The viewer's
// own value for any other viewer, look or server.
int ShownSkin(Player* viewer, int skin);
int ShownHairStyle(Player* viewer, int style);
// Player_SerializeAvatar's text as `viewer` is shown it.
System::AnsiString ShownAvatar(Packets* packets, Player* viewer, const System::AnsiString& avatar);
// Server_BroadcastNearby of a packet that carries the subject's avatar from `avatar_at` (1-based), or of a PLAYER
// UPDATE hair change (the id, 2, 0, the style, the colour) or skin change (the id, 4, 0, the skin): each 0.0.28 viewer
// is sent its shown copy.
void BroadcastNearbyAvatar(Packets* packets, Player* subject, unsigned char action, unsigned char family,
                           const System::AnsiString& data, int avatar_at);
void BroadcastNearbyHair(Packets* packets, Player* subject, unsigned char action, unsigned char family,
                         const System::AnsiString& data);
void BroadcastNearbySkin(Packets* packets, Player* subject, unsigned char action, unsigned char family,
                         const System::AnsiString& data);

// A-V03-ADMINCMD, S8: a $-command's reply to the admin who gave it. A 0.3 connection gets CHAT ERROR (a refusal)
// or CHAT UPDATE (a result), which K shows as "Admin.cmd" in the admin's own chat; any other gets the original's
// CHAT SYSTEM.
void AdminFeedback(Packets* packets, Player* player, bool error, const System::AnsiString& text);

// A-V03-GAMEBAR, S12: GAMEBAR RESULT's optional tail after a quest's GiveExp: for a 0.3 connection that went up a
// level, the new max HP, TP and SP (2 bytes each); "" for any other.
System::AnsiString LevelUpMaxima(Packets* packets, Player* player, int level);

// A-V03-BARBER: the barber. BARBER OPEN's fields after the session for the connection: "" for a 0.0.28 one, the style
// count ([v03] hair_styles), the base price (0) and the price per level for a 0.3 one. The styles BARBER BUY takes
// (0 to 20, or to hair_styles), and the price of a haircut: the original's for a 0.0.28 connection, the level times
// [v03] barber_price_per_level for a 0.3 one, as K shows it.
System::AnsiString BarberOpenFields(Packets* packets, Player* player);
int BarberHairStyles(Player* player);
int BarberPrice(Player* player, int original_price);

// A-V03-BOSS, S6: after the original's hit on an npc (a swing or a spell, a miss and the kill included), BOSS SYN1 to
// every 0.3 player in the game on the map when the npc is a boss (its ENF boss value above 0); nothing otherwise.
void BossHit(Packets* packets, int map_id, const Npc* npc, int damage);

// A-V03-TPOTHERS: with [v03] show_others_tp on, OTHERS TP to the 0.3 players where the original tells others of the
// same player's HP; nothing with it off. TpDrained after a player's TP drain (Effectcontrol.cpp) keeps its entry in
// its map's list, as the HP drain's Map::hp_drain_others; SendTpDrains, after the drain's own packets, sends each
// list to the 0.3 players on its map and empties it. TpRecovered after a heal item's TP (the item's amount): to the
// 0.3 players nearby, as the heal item's HP (Server_BroadcastNearby).
void TpDrained(Packets* packets, Player* player, int amount);
void SendTpDrains(Packets* packets);
void TpRecovered(Packets* packets, Player* player, int amount);

} // namespace verity::v03

// A-ACTIVITY: the session events of [server] activity_log, from the units' send (server/src/activity/Activity.cpp).
namespace verity::activity {

// At the top of Packets::Client_SendEncoded, for each packet sent to a connection: returns at once with the log off.
// On, it reads the family, the action and the reply code (the data's first two bytes) and nothing else of the data:
// LOGIN RESULT (ok, or refused with its code), ACCOUNT RESULT created, CHARACTER RESULT created and deleted, and
// WELCOME RESULT enter game. The names come from the player's session, never from the packet.
void Sent(Packets* packets, Player* player, unsigned char action, unsigned char family, const System::AnsiString& data);

} // namespace verity::activity

// A-VIEWEDGE: [server] view_edge_updates (src/viewedge/ViewEdge.cpp). The original sends a step, a removal and an
// npc's kill to the players in view of where it happens; a client keeps a player or an npc it was never told left at
// the last tile it was told of, and drops it only when that tile has been out of its own view for a few cleanup
// passes [code: K Sys_players.cpp RemoveExpiredPlayers, Sys_npcs.cpp RemoveExpiredNpcs; 0.0.28 Sys_players.cpp,
// Sys_npcs.cpp]. With the setting on the server keeps what each client holds, by the client's own rules, and puts
// right what it would draw wrong; with it off each returns at once, keeps nothing and sends nothing.
namespace verity::viewedge {

// Packets::Client_SendEncoded, for every packet: what `player`'s client holds, kept by that packet as the client
// takes it (the welcome, a refresh and a warp's map update replace it; a range reply, an arrival and an npc's
// appearance add; a step and an npc's move move; a removal and a kill drop).
void Sent(Packets* packets, Player* player, unsigned char action, unsigned char family, const System::AnsiString& data);

// Packets::Walk_Execute, after the step's broadcast: the step (`walk`, the MOVE SET the original broadcast) to each
// other player on the map whose client holds the walker on a tile in its view and whom the original's broadcast
// missed; then, for the walker's own client, each player or npc it holds on a tile now in its view that is not there
// on the server is put right (a step, a removal and the range reply that adds it where it is, an npc's move, a kill).
void StepLeftView(Packets* packets, Player* walker, int direction, const System::AnsiString& walk);

// NpcController::Tick, for an npc whose move the original does not send to `viewer`: true when `viewer`'s client
// holds the npc on another tile, in its view.
bool NpcLeftView(const Player* viewer, const Npc* npc);

// After the original's broadcast of an npc's kill (the swing's ATTACK, near the attacker; the spell's, near the npc's
// tile): the same packet to each other player on the map whose client holds the npc in its view and whom that
// broadcast missed.
// `spell` picks the original's reach: Server_BroadcastNearTile for a spell, Server_BroadcastNearby for a swing.
void KillSeen(Packets* packets, Player* attacker, const Npc* npc, bool spell, unsigned char action,
              unsigned char family, const System::AnsiString& data);

// Packets::Walk_Execute, in place of the step's broadcast (Server_BroadcastNearby): false with the setting off, and
// the original's broadcast follows. On, the step (`walk`) goes to the other players in the game on the map within
// the original's reach of the walker but 14, not 15, toward the walker's lower right, where both clients drop a
// player: one there that the client does not hold is never sent a step that makes K ask for it again (PLAYERRANGE).
bool BroadcastStep(Packets* packets, Player* walker, const System::AnsiString& walk);

// ITEM GET, after the original's broadcast of the item's removal (`data`, near the picker): the same packet to each
// other player on the map within a client's item view (12) of the item's tile (x, y) that the broadcast missed.
void ItemGone(Packets* packets, Player* picker, int x, int y, const System::AnsiString& data);

// MapContainer::PurgeGroundItemsInRange, for each item it clears (a new quarter of the ground items' indexes, from
// AddGroundItem): its removal (ITEM DELETE) to each player in the game on the map within a client's item view (12)
// of its tile, before the new item that takes the index is shown.
void ItemPurged(int map_id, int index, int x, int y);

} // namespace verity::viewedge

struct MapContainer;

// A-ARENAS (src/arenas): the arenas of pub/dta001.eaf (src/arenas/ArenaFile.h: its layout and fields) in place of
// the original's built-in ones. Without the file every function gives the original's: no change at all.
namespace verity::arenas {

// FormCreate, where the original adds its arenas: 0 when the server folder has no pub/dta001.eaf, and the original's
// built-in arenas follow as before; 1 when the file's arenas were added (each active arena's spawns through
// AddArenaSpawn, in the file's order, then SetArenaBlock with its min_players), in place of the built-in ones; -1 when
// the file is refused (its format, a map the server has not loaded, a tile outside its map, a map twice): Refusal()
// names the file and the record, the application is terminated, and the start-up ends.
int AddFileArenas(MapContainer* map_control);
// The seconds between the rounds of the map's arena: the original's 60, or the file's spawn_time (Eventcontrol.cpp
// Tick, and the first countdown in AddArenaSpawn).
int RoundSeconds(int map_id);
// The last AddFileArenas's refusal, "" when none; and where the arenas came from, for the start-up log.
std::string Refusal();
std::string Describe();

} // namespace verity::arenas

struct Players;

// A-ONECHAR (src/onechar/OneCharacter.cpp): one character, once in the game. The original's WELCOME MSG enters any
// character of the connection's own list, read at its login [code: Packets.cpp OP_PLAY AC_PLAY]; a row moved to
// another account while a connection of its old account holds it in that list is in two lists at once.
namespace verity::onechar {

// Packets::Player_HandlePacket, WELCOME MSG: true when a player is in the game as this character. The enter is then
// refused as the original refuses one with a wrong session (WelcomeCode_ServerBusy).
bool InTheGame(Players* players, int characterId);

} // namespace verity::onechar

// A-SLN (src/sln/SlnList.cpp; the check-in itself is src/sln/Sln.h): [sln] enabled and bot_accounts. The SLN, the
// community server list, connects to the game port and reads the online list before any login, as EOSERV answers it
// with SLN on [code: EOSERV src/handlers/Players.cpp Players_List, registered for any state]; a character it is
// shown with icon 20 (EOSERV's ICON_SLN_BOT) is a bot and is left out of its count (the SLN's info page: "player bots
// that are counted on your online list ... must have a player admin rank of 20 to be removed from the SLN player
// count"). With [sln] off every function gives the original's answer: nothing changes.
namespace verity::sln {

// Set once at start-up (and by the tests): [sln] enabled, and the bot_accounts expression ("" marks no account).
void Configure(bool enabled, const std::string& botAccounts);
// [sln] enabled: PLAYERS REQUEST and PLAYERS LIST are answered before the login, as EOSERV answers them.
bool OnlineListBeforeLogin();
// The character is in the game from an account [sln] bot_accounts marks (always false with [sln] off).
bool IsBot(const Player* player);
// PLAYERS REQUEST before the login: Server_BuildOnlineList's list, built fresh, with a bot's icon 20.
System::AnsiString OnlineList(Packets* packets);
// PLAYERS LIST before the login: Server_BuildOnlineNames's names, built fresh, without the bots (a names list has no
// icon to mark one with).
System::AnsiString OnlineNames(Packets* packets);
// The Watchdog's LIST (Message_BuildPlayerList): the admin level shown, 20 for a bot.
int ListedAdminLevel(const Player* player);
// The Watchdog's REQUEST "S": the online and peak counts, without the bots.
int ListedOnline(Players* players);
int ListedPeak(Players* players);
// Players::UpdatePeakOnline, after the original's count: keeps the peak without the bots.
void PeakCounted(Players* players);

} // namespace verity::sln
