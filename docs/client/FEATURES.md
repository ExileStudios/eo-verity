# GameClient 0.0.28: feature ledger

"Every feature accounted for" is this table. Each row is something a player can see or do. It is mapped to the
server packets the client handles for it, the packets it sends, and the controller that runs it. The complete raw
lists are generated from the archive source, so no handler can be left out:
[FEATURES.generated.md](FEATURES.generated.md) (`build/bootstrap/bin/verity-clientdev features <archive>/GameClient/src
--out docs/client/FEATURES.generated.md`). That file currently lists 199 handler branches over 194 family/action pairs,
9 raw-frame routes, 128 send operations and 39 UI controllers. Every packet family there is assigned to a row below.

Proof columns: **N** native build under the dummy video driver against the local server, **W** wasm build in headless
Chromium, **E** walked by the e2e harness, with a screenshot in `out/e2e/`. Values: `-` not yet, `ok` proved, `n/a`,
`open`: the feature's window opens from its npc, tile or menu and closes with its own button (`tests/e2e/dialogs.mjs`,
the paperdoll of another player in `duo.mjs`), its actions not yet walked. `part`: some of the row walked, the rest
not yet (listed below the tables). `impossible`: the original cannot do it there, for the reason given below the
tables.

## Start-up and title screens

| # | feature | packets in | packets out | controller | N | W | E |
|---:|---|---|---|---|---|---|---|
| 1 | Start-up file check (missing-files error box) | | | `FileController::VerifyFiles` | - | ok | ok |
| 2 | Intro animation and skip | | | `IntroController`, `AnimationController` | - | ok | ok |
| 3 | Title screen, music, credits scroll | | | `MenuController`, `CreditsController` | - | ok | ok |
| 4 | Connect and init handshake (version, keys, ban/reject replies) | raw init frame | init request | `Client::SendInitRequest`, `Client::ReceiveData` | - | ok | ok |
| 5 | Create account form (name check, form, computer name and drive serial) | OP_ACCOUNT | OP_ACCOUNT | `MenuController` | - | ok | ok |
| 6 | Change password | OP_ACCOUNT | OP_ACCOUNT | `MenuController` | - | ok | ok |
| 7 | Login (wrong name/password, already logged in, retry) | OP_LOGIN | OP_LOGIN | `MenuController` | - | ok | ok |
| 8 | Character list, create character (gender, hair, skin), delete character | OP_CHARACTER | OP_CHARACTER | `MenuController` | - | ok | ok |
| 9 | Select character, welcome reply, map and pub file download (parts), enter game | OP_PLAY (incl. AC_SYN1-5), OP_MAP raw frames | OP_PLAY, `RequestGameData` | `MenuController`, `Client::HandleRawPacket` | - | ok | ok |
| 10 | Password letter pad (soft pad) | | | `MenuController` | - | ok | ok |

## The world

| # | feature | packets in | packets out | controller | N | W | E |
|---:|---|---|---|---|---|---|---|
| 11 | Map draw: tiles, walls, objects, masks, tops, shadows/blends, animated tiles | | | `Gfx_map*`, `MapController` | - | ok | ok |
| 12 | Walking (keyboard, click-to-walk path finder, ghost/no-wall admin walks) | OP_MOVE | OP_MOVE | `GameController`, `PathFinder` | - | ok | ok |
| 13 | Facing | OP_DIR | OP_DIR | `GameController` | - | ok | ok |
| 14 | Warps and map change (loading screen, map download) | OP_MAP, OP_RANGE, OP_REFRESH | OP_REFRESH | `MapController` | - | ok | ok |
| 15 | Other players appear, move, leave (range lists) | OP_PLAYERS, OP_PLAYER | | `Players` | - | ok | ok |
| 16 | NPCs appear, move, attack, die, talk balloons | OP_NPC, OP_M_NPC | | `Npcs` | - | ok | ok |
| 17 | Sitting on floor and chairs | OP_SIT | OP_SIT | `GameController` | - | ok | ok |
| 18 | Emotes (keys and menu) | OP_EMOTE | OP_EMOTE | `GameController` | - | ok | ok |
| 19 | Doors | OP_DOOR | OP_DOOR | `GameController` | - | ok | ok |
| 20 | Map items: drop, pick up, junk, hover labels | OP_ITEM | OP_ITEM | `MapItems` | - | ok | ok |
| 21 | Map effects, spikes, quakes, screen shake | OP_EFFECT | | `Effects`, `InterfaceController` | - | ok | ok |
| 22 | Sounds and map music (incl. sound effect packets) | OP_SOUND, OP_MUSIC | | `SfxController` | - | ok | ok |
| 23 | Day/time, server pings, connection pong | OP_SYSTEM, OP_SECURITY | OP_SYSTEM, OP_SECURITY | `Client` | - | ok | ok |
| 24 | Arena | OP_ARENA | | `PacketProcessor` | - | ok | ok |

## Combat and character

| # | feature | packets in | packets out | controller | N | W | E |
|---:|---|---|---|---|---|---|---|
| 25 | Melee and ranged attack, damage numbers, health bars, death | OP_ATTACK, OP_NPC, OP_PLAYER | OP_ATTACK | `GameController` | - | ok | ok |
| 26 | Spells: chant, cast on npc/player/self/group/direction, spell panel and grid | OP_MAGIC, OP_EFFECT | OP_MAGIC | `SpellController` | - | ok | ok |
| 27 | Skills panel, train skills | OP_SKILL | OP_SKILL | `SkillController` | - | ok | ok |
| 28 | Stats window, train stats, level up | OP_GAMEBAR, OP_SKILL | OP_SKILL | `StatController`, `StatusController` | - | ok | ok |
| 29 | Top bars: health, mana, stamina, experience | OP_GAMEBAR, OP_REST | | `GameBars` | - | ok | ok |
| 30 | Inventory grid, use, equip/unequip, drag, layout saved | OP_ITEM, OP_PAPERDOLL | OP_ITEM, OP_PAPERDOLL | `InventoryController` | - | ok | ok |
| 31 | Paperdoll (own and other players), book | OP_PAPERDOLL, OP_BOOK | OP_PAPERDOLL, OP_BOOK | `PaperdollController`, `BookController` | - | ok | ok |
| 32 | Resting | OP_REST | | `GameController` | - | ok | ok |

## Social

| # | feature | packets in | packets out | controller | N | W | E |
|---:|---|---|---|---|---|---|---|
| 33 | Chat: public, private (two tabs), global open/close, group, guild, system, admin, announce, word filter, chat log | OP_CHAT | OP_CHAT, OP_PCHAT | `ChatController` | - | ok | ok |
| 34 | Online list and find player | OP_PLAYERS | OP_PLAYERS | `PlayerlistController` | - | ok | ok |
| 35 | Friend and ignore lists | | | `SocialController` | - | ok | ok |
| 36 | Group/party: invite, join, list, leave | OP_GROUP | OP_GROUP | `GroupController` | - | ok | ok |
| 37 | Trade | OP_TRADE | OP_TRADE | `TradeController` | - | ok | ok |
| 38 | Guilds: create, join, info, members, ranks, description, bank, disband | OP_GUILD | OP_GUILD | `GuildController` | - | ok | ok |
| 39 | Report a player, help question | OP_ADMIN | OP_ADMIN | `ReportController` | - | ok | ok |
| 40 | Admin commands seen by a player (admin level) | OP_ADMIN | OP_ADMIN | `PacketProcessor` | - | ok | ok |

## NPC services and objects

| # | feature | packets in | packets out | controller | N | W | E |
|---:|---|---|---|---|---|---|---|
| 41 | Shops: buy, sell, craft | OP_SHOP | OP_SHOP | `ShopController` | - | ok | ok |
| 42 | Bank: deposit, withdraw | OP_BANK | OP_BANK | `BankController` | - | ok | ok |
| 43 | Locker: add, take, upgrade | OP_LOCKER | OP_LOCKER | `LockerController` | - | ok | ok |
| 44 | Chests | OP_CHEST | OP_CHEST | `ChestController` | - | ok | ok |
| 45 | Barber | OP_BARBER | OP_BARBER | `BarberController` | - | ok | ok |
| 46 | Skill master: learn, forget, reset | OP_SKILL | OP_SKILL | `LearnController` | - | ok | ok |
| 47 | Inn: sleep, citizenship questions, give up citizenship | OP_INN | OP_INN | `InnController` | - | ok | ok |
| 48 | Priest and law npc: weddings | OP_PRIEST, OP_LAW | OP_PRIEST, OP_LAW | `PriestController`, `LawController` | - | ok | ok |
| 49 | Quests: dialog pages and links, quest book, history | OP_QUEST | OP_QUEST | `DialogController`, `QuestController` | - | ok | ok |
| 50 | Message boards: list, read, post, delete | OP_MSGBOARD | OP_MSGBOARD | `MsgBoardController` | - | ok | ok |
| 51 | Jukebox | OP_MUSIC | OP_MUSIC | `JukeboxController` | - | ok | ok |
| 52 | Musician (instrument notes) | OP_MUSIC | OP_MUSIC | `MusicianController` | - | ok | ok |

## Interface and client settings

| # | feature | packets in | packets out | controller | N | W | E |
|---:|---|---|---|---|---|---|---|
| 54 | Panel buttons, status line, corner button, game menus | | | `InterfaceController` | - | ok | ok |
| 55 | Message boxes, large message box, input box, amount box, player menu | | | `GameController` | - | ok | ok |
| 56 | Help panel and help pages (`help/*.ehf`) | | | `HelpController` | - | ok | ok |
| 57 | News panel | OP_PLAY | | `NewslistController` | - | ok | ok |
| 58 | Settings panel (ten switches: sound, music, requests, private messages, ...) | | OP_CHAT, OP_PCHAT | `SettingsController` | - | ok | ok |
| 59 | Memo window (stats/inventory/locker listings, notices) | | | `MemoController` | - | ok | ok |
| 60 | Text edits: caret, focus, clipboard paste, scan-code text entry | | | `Edits`, `KeyBoard` | - | ok | ok |
| 61 | Mouse cursor shapes and tile cursor | | | `Mouser` | - | ok | ok |
| 62 | Print Screen screenshot | | | `InterfaceGraphics::SaveScreenshot` | ok | impossible | impossible |
| 63 | Frame-rate display, windowed vs full-screen modes from setup.ini | | | `TMainForm` | - | ok | ok |

W and E are `ok` where the browser e2e reached the feature against the local server, shown by its screenshots and by
the packets each way (`tests/e2e/lib/packets.mjs` writes NAME-packets.json; `tests/e2e/coverage.mjs` checks them against
the generated lists). The flows are `flows/new-player.steps` (rows 4, 5, 7, 8, 9), `flows/in-game-basics.steps` (12,
33) and `flows/feature-tour.steps` (13, 16, 17, 18, 23, 33, 34, 35, 54). `duo.mjs` plays two players at once
(`flows/duo-a.steps`, `flows/duo-b.steps`): each sees the other arrive, turn, step, play an emote and leave (15),
private messages go both ways (33), and one opens the other's paperdoll from the player menu (31, 55).
`flows/admin-tour.steps` (after `flows/enter-game.steps`, a character seeded with `flows/items.seed.json`) drops an item
and picks it up again (20), uses a potion and equips gloves with a double click (30), quakes the map with `$q` (21),
plays a map's music with `$v` (22) and warps to map 5 with `$y`, which downloads and draws the new map (14). Those admin
commands are typed as chat.
`flows/interface-tour.steps` (after `flows/enter-game.steps`) shows the news panel the game opens on (57), the help
panel, one of its pages from `help/*.ehf` (56) and the report window it opens, which closes with its own button; it
flips the private messages switch both ways (`OP_PCHAT AC_SET`, then `AC_DELETE`) and the shadows switch (58), and
clicks each top bar for its numbers (29). Sitting on the floor in `flows/feature-tour.steps` (F11) is row 32's own rest
(`OP_REST` `AC_REQUEST`, `AC_RESULT`, `AC_CLOSE`); another player's is in `flows/presence-a.steps` below.
`flows/doors.steps` (a character seeded by `flows/doors.seed.json` below a door on map 5) walks into the closed door
(`OP_DOOR AC_OPEN` both ways), then through it into the house (19). A locked door's `AC_CLOSE` cannot happen on this
server and data: the client and the server check the same key, and no door tile of any map has a key (the door-key
records of map 19 lie on no door, and map 273's locked warps are not doors to the client).
`flows/musician.steps` (seeded by `flows/musician.seed.json` with a harp held and the Bard spell) opens the musician
window with F1, plays two notes (`OP_MUSIC AC_DO`) and closes it (52; another player's notes below).
`flows/menu-tour.steps` (with `--setup Skipintro=off --setup Skipsoftpad=off`; the shipped setup.ini, which the other
flows keep, skips both) shows the intro's logo and the title screen (2), scrolls the credits (3; the title music, which
the shipped setup.ini turns off, in `flows/music.steps` with `--setup Music=on`), logs in with the soft pad, the account
name typed and the password picked letter by letter with the arrows and Enter (10), and changes the password and back
(`OP_ACCOUNT AC_UPDATE`, then `AC_RESULT`) on the character screen (6). The admin tour opens the memo window with `$p`
and `$i` (`OP_ADMIN AC_PRIVATE`, `AC_LIST`) and closes it; with `flows/items.seed.json`'s locker and bank gold the `$i`
listing shows both (59; the notice, `OP_SYSTEM AC_CONFIRM`, cannot happen: no path of this server sends it). Every form
and the chat type through the boxes with the caret, Tab and a click moving the focus (60; the boxes have no selection),
and `flows/paste.steps` pastes with a real Ctrl+V (the `paste:` step), once with the clipboard refused
(`paste-refused:`), which types on as usual. The shots show the tile cursor's plain frame and, over the dropped item,
its item frame (61; its figure frame and the walk marker in `flows/presence-a.steps`). `missing-file.mjs` serves the
page without one sound file: the game shows its file protection error naming it, then ends (1).
`duo.mjs` with `flows/presence-a.steps` and `flows/presence-b.steps` (seeded by `flows/presence.seed.json`: b beside a,
the harp held, the Bard spell): a's tile cursor over b shows its figure frame, b rests and stands (a gets
`OP_REST AC_SET`, then `AC_DELETE`; 32), b plays two notes (a gets `OP_MUSIC AC_PLAY` twice; 52), and a's click on
free floor walks there with the path marker on the target tile (61).
`flows/rows-tour.steps` (heroine seeded by `flows/rows.seed.json`) refreshes the map with F12 (14: `OP_REFRESH`
both ways), rests the pointer on a dropped item for its label, junks the dagger by dragging it onto the Junk button
(20: `OP_ITEM AC_JUNK`), takes the gloves off from the paperdoll with a right click (30: `OP_PAPERDOLL AC_DELETE`),
moves the potions to another cell and finds them there after logging out and in again (30), and clicks the eight
settings switches the interface tour leaves, with setup.ini printed before and after (58).
`flows/range.steps` (`flows/range.seed.json`: map 5, fifteen tiles above a standing npc she has never seen) walks
down until it reaches the edge of her view; the walk reply names it, and the client asks for it (14: `OP_RANGE
AC_REQUEST`, then `AC_RESULT`).
`flows/spikes.steps` (`flows/spikes.seed.json`: map 235 below a spike tile, 5 hit points) gets the map's trap
reveal (`OP_EFFECT AC_PUBLIC`), steps onto the spikes and is hurt each tick until she dies and wakes on the start
map (21: `AC_HIT`), then gets the minute's recovery (29: `OP_GAMEBAR AC_SET`). `flows/drain-hp.steps` (map 231) and
`flows/drain-tp.steps` (map 237) stand on the two draining maps (21: `AC_TARGET`, and the mana kind of `AC_HIT`).
`duo.mjs` with `flows/effects-a.steps` and `flows/effects-b.steps` (`flows/effects.seed.json`): b drinks a Potion
of Love and a healing potion and steps on the spikes; a sees the effect (21: `OP_EFFECT AC_SET`), the heal (29:
`OP_GAMEBAR AC_UPDATE`) and the hurt (21: `OP_EFFECT AC_CAST`). `OP_EFFECT AC_UPDATE` comes only from a wedding's
rings (row 48).
`flows/quest-sound.steps` and `flows/quest-sound-2.steps` (`flows/quest-sound.seed.json`,
`flows/quest-sound-2.seed.json`) take Danny's treasure hunt (quest 33) to its first clue, which plays the quest's
sound (22: `OP_SOUND AC_SET`). `flows/wise-man.steps` (`flows/wise-man.seed.json`: map 6 below the Wise Man,
quest 4) picks Give 10 Karma (29: `OP_GAMEBAR AC_RESULT`) and Make me Priest (29: `OP_GAMEBAR AC_LIST`) from his
menus.
`duo.mjs` with `flows/groupkill-a.steps` and `flows/groupkill-b.steps` (`flows/groupkill.seed.json`: both by the
snakes on map 1, b one point short of level 1): a invites b to a group, then kills a snake, and the shared
experience takes b to level 1 (29: `OP_GAMEBAR AC_GROUP`).
`flows/combat-tour.steps` (after `flows/enter-game.steps`, heroine seeded with `flows/combat.seed.json`: admin level,
stat and skill points, the spell Heal Self) trains strength from the status panel (28: `OP_SKILL AC_ADD`, then
`AC_SET`), casts Heal Self with F1 (26: the chant `OP_MAGIC AC_REQUEST`, the cast and the heal
`AC_SELF`), trains the spell from the spell panel's training button (27: `OP_SKILL AC_ADD`, then `AC_CONFIRM`; the
skills panel opens, and 0.0.28 never fills its grid: only the spell grid gets the known skills), reports a player and
asks a help question from the help window (39: `OP_ADMIN AC_PUBLIC` and `AC_PRIVATE`; every admin online, her too, gets
`AC_RESULT`), and gets the admin replies (40): `$p` the stats (`OP_ADMIN AC_PRIVATE`) and `$i` the inventory
(`AC_LIST`) in the memo window, `$x` hides her and shows her again (`AC_DELETE`, `AC_UPDATE`).
`flows/hunt.steps` (heroine seeded by `flows/hunt.seed.json` by the snakes on map 1, 3 experience short of level 1,
with a dagger, the constitution to outlast the snakes and the spell Small Fire) fights with Ctrl until a snake dies
(25: `OP_ATTACK`, the damage of each hit `OP_NPC AC_RESULT`; `attack:` in `lib/hunt.mjs` follows the npc as it walks),
and the kill's experience is a level up (28: `OP_NPC AC_CONFIRM` with the new level and points); fights on until a kill
leaves a drop and picks it up from the tile (`OP_ITEM AC_PICKUP` both ways); then casts Small Fire on a snake (26: F1,
a click on the npc, `OP_MAGIC AC_REQUEST` and `AC_TARGET`, the hit `OP_M_NPC`). The duo `flows/spell-a.steps` and
`flows/spell-b.steps` (`flows/spell.seed.json`: b hurt, a with Small Heal) has a heal b (26: `OP_MAGIC AC_REQUEST` and
`AC_TARGET` out, `AC_TARGET` to both, `AC_RESULT` to a); a casts on b once b's greeting (`OP_CHAT`) shows b in view.
No spell of 0.0.28's data aims at a direction (target kinds 0 one target, 1 self, 3 group), so every kind is walked.
The duo `flows/pk-a.steps` and `flows/pk-b.steps` (`flows/pk.seed.json`: map 277, a player-killing map; a with a bow
and arrows in the shield slot, b three tiles below her and hurt) has a shoot b from three tiles away (25: a's
`OP_ATTACK`, `OP_PLAYER AC_RESULT` to both; a bow reaches 6 tiles, and only with arrows) until b dies and wakes on the
start map (`OP_MAP AC_REQUEST`, the respawn's warp).
`duo.mjs --server-reuse --seed flows/social.seed.json` with `flows/social-a.steps` (heroine, after
`flows/enter-game.steps`) and `flows/social-b.steps` (hero, after `flows/enter-game-2.steps`), the two seeded side by
side on the start map with an item each and heroine with the group spell Aura: a invites b from the player menu and b
accepts (36: `OP_GROUP AC_REQUEST`, `AC_CONFIRM`, `AC_NEW` to both), a casts Aura on the group (26: `OP_MAGIC
AC_GROUP`, seen by both), the group panel asks for the list (`AC_GET`) and a takes b out (`AC_DELETE`), a swings
with Ctrl and b sees it (25: `OP_ATTACK AC_DO`, the other player's `OP_ATTACK`), then b asks a to trade, both offer
their item and agree, and the trade is done (37: `OP_TRADE AC_REQUEST`, `AC_CONFIRM`, `AC_OPEN`, `AC_ADD`,
`AC_RESULT`, `AC_UPDATE`, `AC_HIT`, `AC_DO`). A second duo, `flows/social2-a.steps` and `flows/social2-b.steps`
(the same seed), has b ask to join a's
group and a accept (36: `OP_GROUP AC_REQUEST` and `AC_CONFIRM` of kind 0, `AC_NEW`), then a asks b to trade: a takes
her offer back with a right click and offers it again (37: `OP_TRADE AC_DELETE`, `AC_RESULT`), b agrees and takes the
agreement back with Cancel (`AC_UPDATE`, `AC_HIT`; a gets `AC_UPDATE` for each), and a's Cancel closes the trade
(`AC_CLOSE` both ways). The player menu's group invite and trade request share one cooldown (300 ticks of the 120 ms
timer), so in the first duo b asks for the trade, and a trade's OK is refused for 20 ticks after the offer changes; the
flows wait for both as the original makes a player wait.
`dialogs.mjs` opens and closes the window of every npc service (shop, inn, bank, barber, guild, priest, law, skill
master, quest), of a chest, a locker, a board and the jukebox, and the player's own paperdoll; a right click on an npc
asks for no paperdoll, as in the original (rows 31, 38, 41 to 51, 55). The tour reaches 15 of the 194 handled
family/action pairs and 15 of the 115 sent ones: a lone new character in the first room. The other rows need a second
player, items, NPC services or admin commands on the server side.

The npc services are walked one flow each, every character seeded where the flow needs it, with what it needs
(`flows/NAME.seed.json`; a list a seed sets is the whole list, `lib/seed.mjs`), each step's packets checked both ways.
`flows/shop.steps` buys, sells and crafts (41: `OP_SHOP AC_BUY`, `AC_SELL`, `AC_NEW`); `flows/bank.steps` deposits and
withdraws (42: `OP_BANK AC_ADD`, `AC_GET`, `AC_RESULT`) and buys a larger locker (43: `OP_LOCKER AC_BUY`);
`flows/locker.steps` puts an item in and takes it out (43: `AC_ADD`, `AC_GET`). `flows/chest-locked.steps` clicks a
chest that needs a key she does not carry: the client checks the key itself, asks nothing and says the chest is locked;
`flows/chest-key.steps` opens it with the key (44: `OP_CHEST AC_OPEN`), and the duo `flows/chest-a.steps` and
`flows/chest-b.steps` puts potions in until the chest is full and takes one out, b beside it seeing each change (44:
`AC_ADD`, `AC_RESULT`, `AC_UPDATE`, `AC_HIT`, `AC_GET`, `AC_PICKUP`). `flows/barber.steps` changes her hair (45:
`OP_BARBER AC_BUY`, `AC_UPDATE`). `flows/learn.steps` learns a skill, forgets it and resets her character (46: `OP_SKILL
AC_GET`, `AC_DELETE`, `AC_JUNK`); after the learning the Forget box takes no letters until a box has closed, an original
quirk (docs/QUIRKS.md) the flow works round as a player has to. `flows/inn.steps` signs up for citizenship, answering
its three questions, gives it up, signs up again and sleeps (47: `OP_INN AC_RESULT`, `AC_DELETE`, `AC_REQUEST`,
`AC_CONFIRM`). The duo `flows/law-a.steps` and `flows/law-b.steps` asks the law npc for a marriage approval while
married (refused), divorces b, who is told, and is then given the approval (48: `OP_LAW AC_REQUEST`, `AC_RESULT`);
the duo `flows/wedding-a.steps` and `flows/wedding-b.steps` marries them at the priest: a's request, b's consent, both
vows and the rings with their effect (48: `OP_PRIEST AC_OPEN`, `AC_REQUEST`, `AC_CONFIRM`, `AC_RESULT`, `AC_DO`;
`OP_ITEM AC_GIVE`; 21: `OP_EFFECT AC_SET`, `AC_UPDATE`). The server gives each partner 10 of its one-second ticks to
answer the vow, so the wedding needs a machine that keeps the server's clock and the page on time. The duo
`flows/guild-a.steps` and `flows/guild-b.steps` (`flows/guild.seed.json`: a leads a guild, b is in none) has b ask to
join through a, who accepts (38: `OP_GUILD AC_SET`, `AC_DO`, `AC_UPDATE`, `AC_RESULT`); a looks the guild up and lists
its members (`AC_PUBLIC`, `AC_PRIVATE`), gives b a rank (`AC_RANK`, `AC_CONFIRM`), changes the description and the rank
names (`AC_GET`, `AC_UPDATE`), deposits gold (`AC_SELL`, `AC_BUY`), and, after b has left (`AC_DELETE`), removes him
(`AC_REMOVE`, refused as not a member, which the client words as a leader's refusal: docs/QUIRKS.md) and disbands the
guild (`AC_JUNK`). The server takes one guild request of these
kinds in more than 5 s, server-wide, and the flows wait for it as a player would. Creating a guild is impossible here:
it needs 10 players on the map, beyond the two-player harness.
`flows/questbook.steps` opens the quest book and its history (49: `OP_QUEST AC_LIST` of both kinds). `flows/board.steps`
writes a post, finds it in the list, reads it and deletes it (50: `OP_MSGBOARD AC_NEW`, `AC_GET`, `AC_SET`,
`AC_DELETE`). `flows/jukebox.steps` buys a song, which plays to the map, and finds the jukebox busy while it plays (51:
`OP_MUSIC AC_PLAY`, `AC_UPDATE`, `AC_DO`). These flows answer every kind of box on the way, the message box, the large
box, the input box and the amount box, and the player menu opens the other player's paperdoll and book (55; 31: `OP_BOOK
AC_REQUEST`, `AC_RESULT` in `flows/effects-a.steps`). `flows/map-draw.steps` warps through maps 5, 4 and 47 and records
every frame of the map view (`lib/mapdraw.mjs`, compared cold and warm by `mapdraw-compare.mjs`); its frames and every
flow's screenshots show the tiles, walls, objects, masks, tops, shadows and animated tiles drawn (11). The duo
`flows/walks-a.steps` and `flows/walks-b.steps` (admin level 4) keeps walking into the other player until the game walks
through him (12: `OP_MOVE AC_HIT`, the ghost walk), then turns on walking through walls with the chat command `#nowall`
and walks into a wall (`AC_CAST`, the admin walk). The duo `flows/arena-a.steps` and `flows/arena-b.steps`
(`flows/arena.seed.json`, map 137) walks both onto the spawn tiles of the two-player arena; the server sends them in on
the minute (24: `OP_ARENA AC_DO`), and a's hit on b ends the fight (`AC_CONFIRM`). The arena's `AC_HIT` comes only
in a fight of three or more, beyond the two-player harness. `flows/fullscreen.steps` (with `--setup Fullscreen=on`)
runs the game full screen (63). The frame-rate display of row 63 is impossible: no path of 0.0.28 turns it on.
`flows/screenshot.steps` saves the frame with Scroll Lock and with Print Screen as screen/ENDL002.BMP and ENDL003.BMP
(62; LegacyTest checks the BMP itself). On the web the files land in the page's own file system, which the player cannot
open: impossible there without a new download adaptation (none added). `revisit.mjs` visits twice from one browser
profile: the second visit reaches a server on a new port and downloads none of its files (the two ADAPTATIONS rows it
names).

The rows are a first grouping from the handlers and controllers; as each one is walked, its exact branch list (from
the generated file) is attached and any branch not covered by a row is added as a new row.

The generated send list reads the literal family and action of each `SendPacket` call in `PacketOperator`. On the
wire the e2e also saw three sends that list misses:
- `OP_SECURITY AC_CONFIRM`, the init reply (`Client::HandleRawPacket`, outside `PacketOperator`);
- `OP_PLAY AC_UPDATE` and `OP_PLAY AC_PLAY` from `PacketOperator::RequestGameData` (row 9): it asks for the map and
  data file parts with `AC_UPDATE`, then enters the game with `AC_PLAY`, both through variables;
- `OP_GROUP AC_GET` from the group panel button (`Sys_mouse.cpp`, outside `PacketOperator`).

Families the client declares but neither handles nor sends in 0.0.28: `OP_BOSS` (52), `OP_CAPTCHA` (249),
`OP_NPCRANGE` (28), `OP_PLAYERRANGE` (27). `OP_PCHAT` (17) is sent but never handled. These are recorded so a later
check can confirm the port still ignores them the same way.
