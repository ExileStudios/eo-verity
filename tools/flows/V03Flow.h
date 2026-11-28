// verity-flow v03: the 0.3.29K client's own requests in the game, on a live server (ADAPTATIONS.md A-V03-PAIRS,
// A-V03-SWAP, A-V03-ITEMS, A-V03-BOSS, VERSIONS_PLAN.md 2).
//
//   verity-flow v03 --exe <verity-server> --dbtool <verity-dbtool> --root <server folder>
//
// A WebSocket client (Walk.h) that gives 0.3.29 at init enters the game on a server with
// [game] clients = 0.0.28, 0.3.29, as the walk flow's player does, then sends the in-game pairs the original has no
// handler for and drops the connection on:
//   1. ITEM PUBLIC naming an item that is not a title certificate;
//   2. ADMIN GET of a kind K never sends (3);
//   3. CAPTCHA RESULT and CAPTCHA REQUEST.
// Each is taken without a reply, and the connection stays: the server's refresh (what F12 sends) still answers. The
// recovery and signup pairs, which come before the game, are packet tests (tests/server/packets/v03_pairs.json).
//
// Then PAPERDOLL SWAP (S4): a character that wears a weapon and holds another (two weapons of the server's item file
// with no requirements) equips the held one. A 0.3 player gets PAPERDOLL SWAP: the new weapon on, the old one back in
// the inventory, and equipping the old one swaps them back. A 0.0.28 player gets no reply, as from the original,
// which refuses an equip over a worn weapon.
//
// Then the 0.3 item types (S5), on a copy of the server folder whose item file has four items without requirements
// retyped: a transformation (5, skin 2), a skill book (7, spell 1), a title certificate (28) and a hair tool (29,
// style 5); the 0.0.28 files have none. A 0.3 player uses each and gets ITEM RESULT with the change (the hair tool also
// a PLAYER UPDATE to themselves, and a shaver, a hair tool of spec 0, makes them bald); an empty title and one with a
// ';' are refused and the certificate kept, then one with a quote and a backslash is taken and saved as typed. An item
// of a type the original does not use (0) is kept with no reply: junking one of two afterwards leaves one. The
// original takes it and then drops the connection (its ITEM DO has no return for such a type), as a 0.0.28 player
// still sees.
//
// Then the boss bar (S6), on a copy of the server folder whose npc file makes the snake a boss: a 0.3 player swings at
// snakes until one dies, with a 0.3 and a 0.0.28 player standing on the same map. Each hit (a miss included) gives the
// attacker and the other 0.3 player BOSS SYN1 with the npc's index and id, the hit's damage and health as the
// original's NPC reply gives them, state 0, and the kill state 1 with no health left; the 0.0.28 player gets no BOSS
// packet.
//
// Then the character-create limits (A-V03-CREATE), on a mixed server with [v03] skins = 6, hair_styles = 30 and
// name_max_length = 14: a 0.3 player creates a character with skin 5, style 30 and a 14-letter name, and a bald one
// (style 0); skin 6, style 31 and a 15-letter name drop the connection, as the original drops a create outside its
// ranges. A 0.0.28 player on the same server keeps the original's limits: skin 3, style 20 and 12 letters are taken,
// skin 4, style 21, style 0 and 13 letters drop it.
//
// Then the barber (A-V03-BARBER), on a copy of the server folder whose npc file makes the snake a barber (npc type
// 10): a level-3 0.3 player's BARBER OPEN carries the style count (20), the base price (0) and the price per level
// (20), and a haircut leaves 5000 - 3 x 20 gold; a 0.0.28 player's open is the session alone, as from the original,
// and the same haircut leaves 5000 - 3 x 200.
//
// Then the names (A-V03-NAMES), on a mixed server: a 0.3 player creates JoHnsmith, listed so; johnsmith is then
// taken; JOhnny and AbCdEf (capitals K's box would not give) are saved in lower case, and a 0.0.28 player's MaRy as
// mary, as by the original. A 0.0.28 player whispers a 0.3 player saved as WalKerkay by typing walkerkay: it arrives,
// and the answer comes from WalKerkay.
//
// Then the looks a 0.0.28 client cannot draw (A-V03-LOOKS), on the barber copy with [v03] hair_styles = 30: a 0.3
// player with skin 5 and hair style 25 enters beside a 0.0.28 and a 0.3 player. The 0.0.28 player sees it arrive, and
// in its refresh, with skin 0 and style 5; after a haircut to style 23 its PLAYER UPDATE says 3. The 0.3 player sees
// 5, 25 and 23. The 0.0.28 client logging in to the same account lists the character with skin 0 and style 3.
//
// Then the captcha (A-V03-CAPTCHA), on the boss copy with [v03] captcha_kills = 1 and captcha_reward_exp = 77: a 0.3
// player's first kill opens a captcha (CAPTCHA OPEN with the reward and five letters A-Z), the next kill gives no
// experience; a new picture's request and a wrong answer each get CAPTCHA UPDATE with new letters, and the right
// ones, typed in lower case under K's id 2, get CAPTCHA CLOSE with the experience plus 77.
//
// Then the lookups (S7): a 0.3 player's #item for an item an npc drops, and #npc for the snake, get ADMIN CONFIRM:
// the drops with their rates as the server's drop file gives them (out of 64000, shown in hundredths of a percent),
// the craft, seller and quest lists and the gather and chest counts, read to the last byte; #item for an item a quest
// file gives lists that quest by name, and for an item a shop sells and one a shop crafts the shop file's shops by
// name (a shop sells what it has a buy price for); the snake's spawn maps and spots are at least 1.
//
// Then the admin commands' replies (A-V03-ADMINCMD, S8): two level-0 game masters, a 0.3 and a 0.0.28 one, each jail
// the other ($j), which the original refuses for a player under level 5, and toggle the world chat ($g). The 0.3 one
// gets the refusal as CHAT ERROR and the toggle as CHAT UPDATE; the 0.0.28 one gets both as CHAT SYSTEM, as from the
// original. The texts are the original's.
//
// Then a quest's level-up (A-V03-GAMEBAR, S12), on a copy of the server folder whose quest 1 gives 5000 experience at
// the player's next event: a level-0 player in it junks a gold piece. A 0.3 player's GAMEBAR RESULT carries the new
// level and then its max HP, TP and SP (17 bytes, which K reads); a 0.0.28 player's is the original's 11.
//
// Then a discover spell (S13), on a copy of the server folder whose spell file makes Small Thunder (spell 5) skill
// type 3, K's discover spell (Sys_mouse.cpp shows the npc's weakness itself); Small Fire (spell 4) keeps type 1. A 0.3
// player who knows both casts each at a snake in view, as the client casts: MAGIC REQUEST, then MAGIC TARGET after the
// cast time. The discover spell gets no reply and hurts nothing; Small Fire cast next at the same snake gets the
// original's hit (or kill) reply, so the cast reached the spell's type.
//
// Then the view range (S14): K draws a player at dx + dy <= 12 (14 to the lower right; Sys_players.cpp
// IsInViewRange). A 0.3 player at 12,9 on a server whose server.ini takes 20 connections from one address sees a
// player who enters at 12,21 (12 tiles away) arrive and lists it in its refresh; one who enters at 12,22 (13 away)
// neither arrives nor is listed. The server's range (Server_InViewRange) is the original's, which already is K's.
//
// Then the private server's switches, each off on its own server: with [v03] item_lookup = off a 0.3 player's #item
// gets no reply; with hotswap = off its equip over a worn weapon gets none, as a 0.0.28 player's, and the old weapon
// stays on; with boss_bars = off, on the boss copy, its hits on a boss give no BOSS packet. Each connection stays.
//
// The copies are made beside the server folder (<root>-v03items and the like, without its databases) and removed
// afterwards. Each run uses a new SQLite database (verity-dbtool init); listeners on 127.0.0.1 only, on proved-free
// high ports, the server at below-normal priority (Server.h). One PASS or FAIL line per check, "v03 flow: OK" last;
// exit 0 when every check passes.
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace verity::flows::v03 {

int V03Flow(const std::vector<std::string>& args);

// A copy of the server folder beside it (<root>-v03items, without its databases) whose item file gives static items
// (type 0) without requirements the 0.3 types: each of `types` is (type, spec value), the record's third field byte
// and its 3-byte number at 32 (Itemvalues.cpp Load). The item id given each type (the first of it), each (type, spec
// value), and each of `types` in order. The fuzzer's characters hold them too.
struct Retyped {
    std::filesystem::path root;
    std::map<long long, long long> byType;
    std::map<std::pair<long long, long long>, long long> bySpec;
    std::vector<long long> ids;
};
Retyped RetypedRoot(const std::filesystem::path& root, const std::vector<std::pair<long long, long long>>& types);

} // namespace verity::flows::v03
