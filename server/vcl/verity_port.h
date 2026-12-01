// Port settings the adapted units read (ADAPTATIONS.md A-IMPORTPW, A-LICENCE, A-PWHASH, A-RESUME, A-STEPSYNC,
// A-VERSIONS). Set once by the application from config/verity.ini.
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

// --- A-VERSIONS: [game] clients (docs/VERSIONS_PLAN.md 3.1). With the default, 0.0.28 alone, a 0.0 client goes
// through the original's version check exactly as before. ---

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

// The 0.3.29K client's own requests (ADAPTATIONS.md A-V03-PAIRS, docs/VERSIONS_PLAN.md 2), in server/src/v03 and built
// with the units: what a 0.3 connection gets for the pairs the original has no handler for.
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
