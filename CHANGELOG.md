# Changelog

EO Verity's version is the `VERSION` file at the top of the repository. The server prints it at start-up and for
`--version`, `verity-dbtool --version` prints it, the page writes it to the browser's console, and the release
packages carry it in their names. Versions follow [Semantic Versioning](https://semver.org/): a new major version
when an operator has to change something to upgrade (a configuration key, the database, the site's files).

## 1.3.2

Synchro, a new interface theme for the 0.3.29K web client in three variants; a web client that no longer freezes and
then catches up; steadier native 0.3.29K clients; and opt-in fixes for more of the original's quirks. The 0.3.29K
client now shows its version as 0.3.29V. Upgrading from 1.3.1 needs no changes to your files.

- Changed: the 0.3.29K client now shows its version as 0.3.29V (the main menu's corner, the version chat line
  and the start error's title), and keeps that label from now on. It still reports 0.3.29 to the server, so
  every server that took it before still does.
- Fixed: the web client no longer freezes and then catches up all at once. Two causes, both the web port's:
  in a hidden page (a minimised or covered window, another tab), each pass of the game's loop could wait for the
  browser's next timer, which runs once a minute after five minutes hidden, so the server's messages piled up
  unread and the server closed the session for want of its keep-alive's answer; and a request for graphics that
  never answered (a dead connection, or every connection to the site busy with the prefetch) held the whole game
  until the browser gave up. Server messages now wake the game in a hidden page, every asset request is given up
  and asked again after 8 s without progress, the game waits on assets at most 10 s at a time while connected,
  and the background downloads leave connections free for the game's own.
- Added: the web client shows "Network unstable, waiting for the server..." over the page while the server stays
  silent or the graphics stop coming, and clears it once traffic flows again; the game's "Reconnecting" box takes
  over when the connection drops. Each episode, and each stall of the game's loop over a second, is kept in the
  browser (`verityStalls()` in the console) for a bug report.
- Fixed: with modern drawing, the 0.3.29K client's amount box blinked its number while anyone walked in view:
  the box asking how much gold to offer in a trade, or how many to drop, junk, deposit, buy or sell, looked
  empty on most frames. The frames modern drawing adds between the game's own now draw the box's number, the
  input box's text and the captcha's, as the game's frames do. Classic drawing and the 0.0.28 client were
  never affected.
- Fixed: the native 0.3.29K clients no longer risk closing when a speech balloon is drawn, such as an npc
  talking. After drawing one, the original frees memory it never allocated. The original's own runtime and the
  browser let that pass, but the 64-bit Linux client closed the first time an npc spoke. The 0.0.28 client
  already had this fix.
- Fixed: the 64-bit 0.3.29K desktop clients save hotkeys, macros and the inventory layout per character again, as
  the original did, instead of sharing one set between every character and server. Your existing setup carries
  over to each character the first time it loads. The browser client and the 0.0.28 client were not affected.
- Fixed: a site option, `fixes.mapNameFull`, shows a map's name of 17 to 24 characters whole. A map file has 24
  bytes for the name, but the original clients show at most 16 characters (0.0.28) or 23 (0.3.29K), so a
  24-character name from today's map editors showed cut in "You entered" and the 0.0.28 location. Off as
  shipped, on in the extended preset. Both clients.
- Fixed: a site option, `fixes.actionTimerCountsDate`, lets a player whose page stayed open overnight walk the
  next day. The client spaces its own actions by the time of day alone, and a last step before 8:50 PM made
  every arrow key and click do nothing the next day until the clock passed that time, while chat still worked.
  Reloading the page cleared it. Off as shipped, on in the extended preset. Both clients. The server's
  `[game] action_timer_counts_date` fixes the server's side of the same quirk.
- Added: `[game] action_timer_counts_date = on` lets a player who stayed in the game overnight walk. The server
  spaces a player's actions by the time since the last one, and the original counts only the time of day: an
  action the next day at an earlier time of day than the last reads as sooner than it, so every step, swing,
  spell, turn and sit waits in the player's queue (the client shows the steps, and the server puts the player
  back) until the clock passes the last action's time of day, when the queued ones all run at once. A step just
  after midnight, after one just before it, does the same. With the switch on the date counts; on one day the
  spacing is the original's. Off by default, as the original; on in `presets/0.3.29k-extended`
  (docs/server/CONFIG.md, `[game]`).
- Added: `[game] drop_stale_trades = on` keeps a player in the game when a trade agree, add or remove reaches the
  server after the trade is over, for example an agree clicked just as the partner closes the window: the original
  server drops the player's connection, and with the switch on it ignores the packet and closes the player's trade
  window. A close from a former trade partner no longer ends the trade its partner has with someone else since. Off
  by default, as the original; on in `presets/0.3.29k-extended` (docs/server/CONFIG.md, `[game]`).
- Added: `[game] guild_create_all_members = on` makes every player who agreed to a new guild a member when the
  founder makes it. The original takes in only one of them and leaves the others without a guild, to be
  recruited one by one. Players who left the game before it is made, or are in a guild by then, are left out.
  The cost and the other rules are the original's. Off by default, as the original; on in
  `presets/0.3.29k-extended` (docs/server/CONFIG.md, `[game]`).
- Added: four `[game]` keys to thin the npcs' ambient lines ("Krr!", "How may i help you?"), which on a busy
  map can fill the chat: on the 0.0.28 world's crow map about 53 "Krr!" a minute. `npc_talk_scale` multiplies
  every npc's talk rate (in percent), `npc_talk_map_gap_ms` sets the least time between two lines on one map,
  `npc_talk_same_npc_gap_ms` the same for one kind of npc, so a flock does not repeat its line, and
  `npc_talk_rate_override` sets single npcs' rates (`1:2, 145:20`). The defaults are the original's, as in
  every preset (docs/server/CONFIG.md, `[game]`).
- Added: a Theme setting in the 0.3.29K web client's gear menu, beside Drawing, for the game's own interface
  themes, as the original's configuration tool allowed: Default, Ever Endless from the 0.3.29K release, and the
  new Synchro in three variants, with every menu, panel, bar, button, scroll bar, icon, emote and title screen
  drawn new. Synchro: Original is a near-black ground with single thin amber frames, hazard bands and a hex field
  on the title; Synchro: Modern is frameless charcoal panels with faint white lines and gold accents; Synchro:
  Mono is Modern in greys. The menus' character art keeps every line and shade, reshaded in each variant's
  colours. Each keeps the original's layout, so every button and box still lines up. A change takes effect after
  a reload, and your choice is kept in your browser. Operators: the asset step draws the three
  Synchro themes on every 0.3.29K run; `verity-assets --version 0.3.29k --themes-only` adds them to an existing
  assets folder.

## 1.3.1

Smoother and steadier play in the browser on phones and PCs, fixes for server crashes found by auditing every place
a client can name a map, and opt-in fixes for some of the original's quirks. Upgrading from 1.3.0 needs no changes
to your files.

### Client

- Fixed (web): on a phone, the user name and password could not be typed in after a lost connection. A tap on the
  Password box opens the phone's keyboard, and the page lifts the game above it; the tap's click went to the game a
  moment later at the finger's old place on the screen, which by then was below the form, so Password never took
  the typing and the password went into the account name. A touch's clicks now land on the game spot the finger was
  on, wherever the game has moved. Also: turning the phone with the keyboard up no longer puts the keyboard away,
  and a form that shows takes the keyboard afresh and empty. Both clients.
- Fixed (0.3.29K, web): on a phone on its side with the browser's address bar shown (about 280 CSS px tall), the
  touch controls' whole right side was missing (Attack, Sit, Chat, Hotkeys, Emote, Refresh, More): its four rows of
  buttons did not fit beside the corner bar, and all of them were left out. The corner bar now moves to the top left
  there, above the pad, when that gives the buttons room, and the pad and the buttons may use the whole height of
  their side. A page of buttons that still does not fit is shown in parts with a Next button, Attack, Sit and Chat
  in the first and Back in each: 0.3.29K's More page on such a short screen. Before, opening it there or at 800 x
  330, or the Emote page on a 280 px screen in either client, left no buttons at all, not even Back. A narrow upright
  phone (360 px wide), which had no controls at all, now gets the pad and two columns of buttons. Both clients.
- Fixed (web): the game no longer freezes for a moment when something new comes into view: a player who warps in
  or walks up with gear not seen before (about a second each at a 43 ms round trip), an npc of a new kind, a spell's
  effect, or a bank locker, shop, chest or trade window full of unseen items. Each of their pictures was downloaded
  the first time it was drawn, one round trip at a time, while the game waited. Once the game runs, the page now
  fetches the graphics libraries no map holds whole, in the background at low priority (characters first, then
  items, npcs, effects and the in-game windows; about 6.2 MB for 0.3.29K, once, before the sounds), keeps them for
  later visits, and draws from memory. Maps still come with the map. Both clients.
- Fixed (0.3.29K, web): after a warp to another map, the new map's ground, walls and objects came one picture at a
  time while walking, each a round trip the game waited on. The page now gets them before the map is shown, as the
  0.0.28 client does.
- Fixed (web): smaller hitches while playing: the item slot of the shop, trade, chest and locker windows came over
  the network the first time one opened; a refresh of what is in view fetched the first map's tiles again (about
  half a second); and the warp sound, read again on every warp, waited behind the page's own storage writes (up to
  a third of a second). Both clients.
- Fixed (web): when the server changes the map a player is on (an admin's `$r map`), its new ground, walls and
  objects came one picture at a time while the player walked on, each a round trip (seconds in all at a 43 ms round
  trip). The page now gets them before the changed map is drawn, as after a warp. Both clients.
- Fixed (web): a sound's first play in a visit no longer waits for the page's storage: the sounds fetched in the
  background are kept in memory once got (from storage on a later visit), up to 16 MB. 0.3.29K's sounds now come in
  its own order (the menu's, the warp, the attacks, the steps first; before, its folders were taken alphabetically).
  Both clients.
- Fixed (web): a later visit fetched menu pictures again before the game started (one waited about a second): the
  menu picks its background and artwork at random each visit. The menu's pictures (about 2.3 MB for 0.3.29K) are now
  fetched once in the background after the game starts and kept, so a later visit's start downloads nothing.
  Both clients.
- Fixed (0.3.29K, Modern drawing): the full-map overlay (Tab) moved in steps while walking, as the view glided
  under it; it now glides with the view. Classic draws it exactly as before.
- Changed (0.3.29K, Modern drawing): the corner radar's contents slide with the walk instead of jumping a tile at
  each step; the radar's place, the own player's marks and the coordinates stay put. Classic draws it exactly as
  before.
- Fixed (web, Modern drawing): walking still jittered now and then: the view, the radar and the overlay stood still
  for a frame and then jumped, most often while a key was held (its repeats wake the page mid-frame). Each frame is
  now drawn for the time of the display refresh it follows, however late in that refresh the game draws it, so
  every frame moves the walk on by the time between refreshes, also on a busy PC; a frame drawn so late that the
  game has already made its next step is drawn on the way to that step, not at it. The full-map overlay now keeps
  its share of the view's movement on every frame (it moved at half speed for the first 120 ms of each step), and
  the radar and the overlay keep to the step's slant instead of wobbling a pixel off it. Both clients' Modern;
  Classic is unchanged.
- Fixed (0.3.29K, Modern drawing): the minimaps still shook while walking. On the full-map overlay (Tab) your own
  mark jumped a tile ahead at the start of every step and slid back, four times a second; it now stays in the
  middle, and other players' and npcs' marks glide from tile to tile on both minimaps instead of jumping ahead of
  the map. The corner radar's frame no longer jumps and slides back with its contents at each step. Classic draws
  both exactly as before.
- Fixed (web, Modern drawing, Firefox): now and then the walk stood still for a frame and then moved twice as far.
  Firefox reads its clock to the millisecond, which put up to 2 ms of noise on each frame's time; the frames now
  keep to the display's own steady refresh times. Both clients.
- Fixed (web, Modern drawing, Firefox with resistFingerprinting): walking jittered all the time, the view, the
  walkers and both minimaps: the walk stood still for a frame and then moved twice as far, several times a second.
  That privacy setting rounds the page's clock to 16.67 ms, so many refreshes seemed to come at once and then none;
  the game now times its frames by the display's even cadence, which it measures, when the clock is that coarse.
  Both clients; Classic is unchanged.
- Fixed (web, Modern drawing): walking in a straight line, the map still shook a little from side to side. Each
  frame placed the map across and down each rounded on its own, so across ran a pixel ahead of or behind twice down
  in about half the frames (two screen pixels at twice the size), and the walk zig-zagged around its line. The
  map, every walker and both minimaps now move together in the step's smallest straight move on whole pixels, 2
  across and 1 down, so they keep exactly to the walk's line on every frame. Every browser and screen scale; both
  clients' Modern; Classic is unchanged.
- Fixed (0.3.29K, browser): the window menu offered Size (Scale 1x-4x), which drew a larger game form under the
  page's own fitting and zoom. The browser keeps the scale at 1, also for a settings file that saved another, and
  its window menu has Widget, Minimap and Game only. The desktop clients keep Size.
- Added (web): an open page notices when the site has been deployed again and shows a small note at the top, "A new
  version of EO Verity is available. Reload when you're ready.", with a Reload button. It never reloads by itself,
  and once dismissed it stays away until the next deploy. The page checks every 5 minutes and when its tab is shown
  again, with two small requests per check (none while the tab is hidden). Both clients; the desktop clients are
  unchanged. Serve `verity-version.json` and `assets/verity/manifest-id.json` without caching (docs/OPERATING.md).
- Fixed (web): after a server restart, a page open from before a site deploy left the game. Its resume was
  accepted, then the page saw the site's new build id and closed the connection, and the player had to log in
  again. A page now resumes whatever build the site serves; it keeps running the build it loaded until the player
  reloads. Pages opened before this release still do the old check: restart the server before switching the
  site's files to the new release, not after.
- Added: a site option, `fixes.systemTabWrap`, that wraps a long line in the chat's system tab as the other tabs
  do. The original client draws a system line on one line whatever its length, so a long one (the server stats an
  admin asks for, among others) ran under the scrollbar and off the panel. With the option on it is split over up to
  six lines, the later ones without the icon, as the local and global tabs split theirs; the chat log still gets it
  whole. Off as shipped (the original's behaviour) and on in the extended preset (`presets/0.3.29k-extended`):
  to have it, add `"systemTabWrap": true` to the `fixes` section of your site's `verity-site.json`
  (docs/OPERATING.md, "Site configuration"). Both clients.
- Fixed: a site option, `fixes.warpClosesQuestDialog`, closes a quest dialog when a warp is accepted. A player
  who read a dialog beside a warp for 12 seconds was moved by the server's idle warp, and the next click on a
  link dropped the connection. Off as shipped, on in the extended preset. Both clients.
- Fixed (0.3.29K): a chat message long enough to wrap to six lines (a long server announcement, for one) wrote past
  the end of the client's line buffer, which could crash the page or show the wrong text. All six lines now show, as
  in the 0.0.28 client. The news panel and the help window had the same fault with texts of eleven lines or more,
  and now show up to thirteen.
- Fixed (web): the settings a player changes in game were lost at the next page load: music turned off came back on.
  The browser now keeps them, in the place of the downloadable client's own `setup.ini`: the settings panel's sound,
  music, keyboard, language, private messages, balloons, shadows, word filter, chat log and requests, and in
  0.3.29K the window menu's Widget, Minimap and Game items. The game starts with them, so music the player turned off
  never starts. A setting the player has not changed follows the site's `setup.ini` as before; nothing else is kept
  (no account name or password). Both clients.

### Server

- Added: the server can list itself on the Server Link Network (https://apollo-games.com/SLN/sln.php/), the
  community list of Endless Online servers, as EOSERV and REOSERV do. With `[sln] enabled = on` it checks in at
  start-up and every 10 minutes (over https, on a thread of its own: a slow SLN never holds the game) as EO Verity
  with its version, name, host, site, client link and zone, logs each reply, and answers the online list the SLN reads
  from the game port before any login. `[sln] bot_accounts` marks accounts played by programs (a pattern such as
  `vb[0-9]+`): the SLN sees their characters with its bot marker and leaves them out of its count, and the Watchdog's
  counts leave them out too; players in the game still see them. Off by default: a server without `[sln]` sends
  nothing and answers as before (docs/server/CONFIG.md, `[sln]`; docs/OPERATING.md, "List the server on the SLN").
- Added: `[game] count_levelup_kills = on` counts the kill that levels a player up toward a quest's kill step. The
  original server never counted that one kill (it stopped after the level-up message, before the quests), so a
  player one kill from both a level and a quest step needed one kill more. With the switch on it counts as every
  other kill does, for a swing and a spell; nothing else a client receives changes. Off by default, as the
  original; on in `presets/0.3.29k-extended` (docs/server/CONFIG.md, `[game]`).
- Added: `[game] restore_hp_on_respawn = on` gives a player who dies full hp when they respawn. The original
  respawns them with 0 hp, which is saved as 0 and lasts until the minute's recovery. Off by default and in every
  preset (docs/server/CONFIG.md, `[game]`).
- Added: `[game] ignore_warp_levels = on` lets players of any level through every warp on every map, without editing
  a map. The server clears the warp levels as it loads the maps (the files in `maps/` are not changed) and serves the
  changed maps under a new id, so every client, the stock 0.0.28 and 0.3.29K clients and the web page alike,
  downloads each changed map once and lets the player through too. No site rebuild is needed. Off by default: each
  warp keeps its level, as the original (docs/server/CONFIG.md, `[game]`).
- Added: arenas from a pub file. A server folder with `pub/dta001.eaf`, the arena file (EAF) that Apollo's Data
  Studio writes, gets that file's arenas in place of the five built in: each arena's map, its spawn tiles (where a
  player waits, where they land), whether it is on, the time between rounds (the original's are 60; 0 also means
  60) and the number of fighters still inside that holds the next round (the original's 4, or 2 for its rooms).
  spawn_time counts the original server's seconds, which are 1.5625 real seconds each at the default speed
  (`tick_ms` 15.625): 60 is the original's roughly 94 real seconds between rounds.
  Without the file nothing changes, and a file of the original's own five arenas behaves exactly as no file. A file
  the server cannot use (a bad header, cut short, a map it does not have, a tile outside its map) stops the start-up
  with the file and the arena named (docs/server/ADAPTATIONS.md A-ARENAS).
- Fixed: the server could crash when a player read a Scroll of Recall (a scroll with no map of its own, which takes
  its reader home to its inn) while their home was not one of the server's inns, as with characters imported with a
  home the world's `pub/din001.eid` does not have. The original read the map of an inn that is not there. Such a
  reader now goes to the rescue spot (server.ini's `RescueMap`, `RescueX`, `RescueY`), where the original sends a
  player whose home has no inn when they die or log in somewhere impossible. A home among the inns is taken to its
  inn's spawn as before. Also fixed, from the same audit: a warp to a map the server does not have (map 0, or past
  `MaxMaps`, such as a warp tile, an inn or a quest naming one) could crash the server; it is now ignored, as a warp
  to a map that is not loaded already was. An innkeeper whose inn is one past the inn file read past it; its night
  is now refused (docs/server/ADAPTATIONS.md A-SCROLLHOME, A-WARPGUARD, A-INNSLEEP).
- Fixed: any connection could crash the server with a map it named, as the original read that map with no check.
  The welcome's map file request for a map the server does not have (map 0, or past `MaxMaps`) now gets no file, as
  a pub file request for an entry that is not there gets none, and before a login it drops the connection, as the
  welcome's other requests do. A Warp Accept or Warp Take with no warp sent, or a Take of a warp already accepted,
  is now ignored; a new player's warp started out as whatever memory held. Between a warp's Take and its Accept a
  player has no map: an item dropped then is refused, and a light guide's `$w` to them too, and an arena fighter
  who leaves then no longer reads a map. Also fixed, from the same audit: an admin command naming a player (`$w`,
  `$j` and the rest) could find a connection still at the login by an empty name, and `$r map` on the last map read
  past the map list (docs/server/ADAPTATIONS.md A-WELCOMEMAP, A-WARPACCEPT, A-NOMAP, A-ADMINTARGET, A-RELOADMAP).
- Fixed: a server folder without the npc drops, npc talk, inns, skill masters or shops pub file read a byte past
  a buffer at start-up. The file still reads as empty, as before. Values the original never set (the last pings,
  the doors' clock, an npc's attack and HP percent, a connection's tile before it logs in, a quest's version
  when its file has no version line, and `GroupMax`, `GroupBalance`, `SqlSmart` and `DbShutdown` when server.ini
  has none) are now set to the 0 they always had. The quest counts' read of the cache folder, at start-up and
  each night with maxkills on, now closes the folder: each read kept a file descriptor and 32 KB. Nothing a
  player sees changes (docs/server/ADAPTATIONS.md A-NUL, A-UNINIT-4 to A-UNINIT-9, A-DIRCLOSE).
- Fixed (`activity_log`): a resume that was accepted and whose connection ended before it entered the game printed
  only its `disconnect` line. It now ends `held for resume`, as the token stays good for another resume while its
  window lasts, and the window's end prints the logout. After a restart the new process also prints the window's
  end (`logout account=... character=..., resume window expired`) of each player the last one left held who did
  not come back.
- Fixed (`password_hash = argon2id`): each login stalled the game for every player while its password was checked.
  An Argon2id check takes about 20 ms of CPU (the default 19 MiB, 2 passes), and it ran on the game thread, so on a
  busy server with logins all the time other players' replies came 50-200 ms late. The check, the hash of a new
  account or a new password, and the rehash of `upgrade_on_login` now run on the database thread, before the
  result reaches the game. Replies and their order are unchanged, and so is the login queue: while more than 20
  queries wait, logins are answered Busy, as before. `password_hash = legacy` is unchanged.
- New `[server] view_edge_updates` (off by default; on in `presets/0.3.29k-extended`): fixes players and npcs left
  standing at the edge of the view until F12. The original never sends the step that takes a player or an npc out
  of a player's view, so the 0.3.29K client, whose view reaches as far as the server sends, kept drawing it on its
  last tile; an npc killed by someone out of view stayed up the same way. Both clients also kept one where it was
  when you stepped away and straight back while it moved, warped or logged out, or when it moved while your own step
  was on its way to the server. With `on` the server keeps track of what each client is drawing and puts right
  anything in view that is not where the server has it, after each of your steps and as others move. It also stops a
  player 15 steps to your lower right being asked for again at each step, and removes items you can see
  that someone picked up from their far side, or that the server cleared to reuse their number (which also
  hid the new item with that number). A 0.0.28 player standing still gets the same steps as before, except
  one that ends 15 steps to its lower right. To use it on a server set up from the extended preset before 1.3.1,
  add `view_edge_updates = on` to the `[server]` section of `config/verity.ini`.
- Fixed: a player whose new character's name was refused ("already exists", or "not approved" by the word filter)
  was disconnected on the next try in the same character window, whatever name or looks it had. The server held the
  name a create asked for and let it go only once a character was made, so the next create was dropped, and both
  clients offer that next try. A refused name is now let go, and the player can try another. Both clients.
- Added (`activity_log`): a refused character create prints `create refused` with its reason (`exists`, `full`
  or `not approved`) and the name asked for, and a connection the server drops names the packet it was handling,
  `closed by the server (CHARACTER NEW)`. Before, a player dropped at the character screen left only `closed by
  the server`.

### Migration (world tool)

- Added: `verity-worldtool import` now carries the source's arenas, instead of dropping them as `arenas_not_carried`.
  EOSERV's and etheos's `arenas.ini` and REOSERV's `Arenas.ron` (with `Arenas.local.ron` over it) become the new
  world's `pub/dta001.eaf`: each arena's map, on or off, the time between rounds, its block and its spawn tiles.
  EOSERV's `time` and REOSERV's `rate` are real seconds, and spawn_time counts the original server's seconds (1.5625
  real seconds each at the default `tick_ms`), so the import converts them to the nearest whole one: an EOSERV
  `time` of 60 becomes 38 (59.38 real seconds), and 94 becomes 60, the original's own. It uses the `tick_ms` in
  `--base`'s `config/verity.ini`, and the report shows each rounding. A REOSERV world with no `Arenas.ron` but a
  Data Studio arena file (`data/pub/serv_arenas.epf` or `dta001.eaf`) has that file carried as it is. When the
  arenas are the original's five built-in ones, no file is written; an EOSERV world with no arenas gets an empty
  file, so the new world has none either. What cannot be carried is a loss to accept: `arena_timing_changed` (the
  source sends its "arena full" notice every round, and starts its first round later; and the converted time),
  `arena_entry_changed` (REOSERV's rules for who is let in, and the original's rule for a block-2 arena with one
  fighter inside), `arena_spawn_not_carried` (a spawn tile off its map, or past 252 spawns), `arenas_not_carried`
  (now only an arena whose map the new world lacks), and `value_clamped` (a time past 252 of the original's
  seconds, about 394 real seconds, or a block past 252). If your accept-loss file listed `arenas_not_carried` for
  these files, list the new codes instead (docs/server/EOSERV_IMPORT.md, sections 5 and 13).

### verity-dbtool

- Fixed: `verify` reported rows as different when the dump did not list a table's rows in primary-key order (an
  operator's mysqldump showed 65518 rows that "differ" and had none). Rows are now matched by primary key, and a
  difference names the row by its key (`endl_accounts row ident 7 differs`); a table without a primary key
  (`endl_server`) is compared as a set of rows, in any order.

### Asset tools

- Fixed: `verity-assets` copied the client folder's dotfiles (its `.gitkeep` placeholders) and listed them in the
  manifest, so a web server that refuses dotfiles stopped the page at "Loading game data: 4%" (`config/.gitkeep:
  HTTP 403`). Files and folders whose names start with a dot are now skipped, and never listed even when an older
  run left them in the assets folder: run `verity-assets` again to rewrite a site's manifest. docs/OPERATING.md
  now says the web server must serve every file the manifest lists.
- Added: `verity-assets` writes `verity/manifest-id.json` beside the manifest (its digest), which an open page reads
  to learn that the site's data changed. Run `verity-assets` again (`--manifest-only` will do) to add it to a site.

### Developer tools

- Fixed: `verity-test --only client -- --web` stopped in CMake ("Files to be generated by multiple different
  commands: .../verity-build.js"). A web build of both clients now puts 0.3.29K's page in its own `0.3.29k` folder.

### Docs

- Fixed: the download and unpack commands in docs/server/LXC.md, docs/server/DOCKER.md and the macOS client's
  QUICKSTART.md said `VERSION` in place of the version, so they could not be pasted as they were. They now name
  their files with `$VERSION`. The LXC download blocks (Proxmox VE and Incus) look up the newest release on GitHub
  in their first line, with a comment that shows how to pin one, and the Incus steps also download the two files; a
  block that only unpacks a package you have starts with the pinned version. The release files keep their versioned
  names.

## 1.3.0

Move a server from EOSERV, etheos or REOSERV to EO Verity with its players and their passwords, play on a desktop
client, and run the server on macOS or in an LXC container. Upgrading from 1.2.x needs no changes to your files: a
server that never imports plays exactly as before.

### Highlights

- **Migration**: `verity-worldtool` converts an EOSERV, etheos or REOSERV world; `verity-dbtool import-eoserv` carries
  accounts, characters, guilds and bans, and players keep their passwords. docs/MIGRATING_FROM_EOSERV.md is the
  step-by-step guide.
- **Desktop clients** for Windows, Linux and macOS, each with the 0.0.28 and 0.3.29K programs.
- **macOS packages** for Apple Silicon (server, tools and desktop client), signed and notarized.
- **LXC container template** for Proxmox VE 9 and Incus.
- **Docker Compose** stack on MariaDB, from source or from a release's programs.
- **Port 8078**: a private server can run on the original's port.

### Upgrading from 1.2.x

- Replace the server's programs and the site's files. Your settings, database and site configuration stay as they
  are.
- `verity-dbtool` now ends each command's output with a line `exit N`. `--version` still prints only the version.
  A script that reads the dbtool's output should expect that last line.
- To import players from another server, follow docs/MIGRATING_FROM_EOSERV.md: their carried passwords are read only
  with `password_hash = argon2id`.

### Migration guide

- New docs/MIGRATING_FROM_EOSERV.md, in every server and tools package: stop and back up the source, convert the
  world, set up the database, check, import and verify it, ban on purpose, start, put the world on the site, and tell
  the players.
- A world-only move is possible: players then make new accounts.
- "Adding a second server" merges another server's players into the same database (`--merge` below).
- A section for AI agents: what they may do on their own, and what they must leave to the operator.
- The full design, every mapping and every report code: docs/server/EOSERV_IMPORT.md.

### Migration (world tool)

- New `verity-worldtool`, in every server and tools package. `import` converts an EOSERV, etheos or REOSERV world
  into a new 0.0.28 GameServer folder: pubs (re-split into the client's parts), maps, shops, skill masters, drops,
  homes, news and quests. It writes `import/world-map.json` for the database import.
- Quests are translated into the original's quest language where its engine can run them: exact, approximate, or
  left out. Approximate and untranslated quests are copied to `quests-source/`, each with its reason in the report.
- Drops keep their odds under the original's single roll; where that cannot be exact, the report says so
  (`drop_odds_changed`).
- An etheos speech chance on an exact half percent rounds up (12.5% becomes 13%), as etheos rolls it.
- `--check` and `--dry-run` write nothing outside a scratch folder. A real run with losses stops with exit 3 unless
  you pass `--accept-loss`, or an `--accept-loss-file` that lists exactly the losses you accept.
- The report (`--report json`, `--report-file`) marks each accepted loss and never holds the source's salt. The report
  file and `import/server.ini.proposed` are readable only by you, on Windows too.
- `--write-config` writes the proposed server.ini keys except `port`; `--write-port` adds it.
- `verify --server DIR` checks a server folder as the original reads it; `verify --site` checks that the site's pubs
  and maps equal the server's.
- `verity-assets --overlay DIR` builds the site with the converted world (`client-overlay/`).
- Every `import` and `verify` ends with the line `exit N`.

### Migration (database)

- New `verity-dbtool setup`: an SQLite database (`--sqlite`), or a MariaDB database with a user that may only read
  and write rows (`--mysql`). It refuses MySQL 8, which lacks functions the original's login uses. Running it twice
  changes nothing.
- New `verity-dbtool import-eoserv`: accounts, characters, guilds and bans from an EOSERV, etheos or REOSERV database
  (its SQLite file or a mysqldump) into SQLite or MariaDB. It backs up the target first; the same import twice
  changes nothing. `--check` and `--dry-run` write nothing. On MariaDB, `--resume` finishes an interrupted load.
- Passwords carry over, and players log in with their old ones. EOSERV and etheos SHA-256 values are kept only
  wrapped in Argon2id; etheos bcrypt and REOSERV Argon2id values are kept as they are. Each is checked once, at the
  player's first login, then replaced by EO Verity's own hash (docs/server/ADAPTATIONS.md, A-IMPORTPW). After that,
  passwords follow the original's rule: not case-sensitive, some characters ignored. The guide has the notice to
  pass on.
- Quest progress carries through `world-map.json`: active quests at their translated state with their kill count,
  finished quests as finished. Progress the world map cannot place is named in the report.
- An EOSERV server with `SeoseCompat = yes` is reported, not carried: every account then needs a new password.
- New `verity-dbtool verify-import`: maps the source again and compares it with the target field by field, writing
  nothing. Exit 0 when they match, 1 for a difference.
- New `import-eoserv --merge`: adds a second server after the target's rows. A name the target already has (an
  account, a character, a guild's tag or name) is refused as `duplicate_name`, with exit 4 and nothing written.
  `verify-import --merge` checks only the rows the merge added.
- A dump with no character-set header, or in a character set the import does not read, is refused with exit 2 before
  anything is written. The guide gives the mysqldump command to make it again.
- An SQLite source and a mysqldump of the same rows import the same.
- The report marks each accepted loss. It never holds a password, a hash, a salt or an e-mail address, and it is
  readable only by you, on Windows too.
- New `verity-dbtool ban-account` and `unban-account`: the original's permanent account ban, for the bans the import
  cannot carry (hardware-id and timed bans). Both refuse while a character is online.
- New `verity-dbtool set-password`, for an account that needs a new one. It reads the password only from standard
  input or `VERITY_SET_PASSWORD_FILE`.
- `import-eoserv` and `verify-import` read an etheos database on SQL Server from a folder of CSV files
  (`--from csv:DIR`), exported with PowerShell 7 as the guide shows.
- `import-eoserv --boards-to FILE` carries a REOSERV server's message boards into the original's `pub/dbb001.ebf`.
  Staff-only admin board posts are not carried. The file is never written over existing posts or into a running
  server's folder.

### verity-dbtool

- Every command ends with the line `exit N`: on success, on failure and on a usage error. With `import-eoserv
  --report json` the line ends standard error, and standard output holds only the report.
- A secret file that ends in a carriage return (a Windows line ending) is warned of, never printed: MariaDB would
  read the password with it.

### Server

- A private server's game can run on port 8078, the original's port. The operator build, the desktop clients and
  `verity-assets` refuse only the official Endless Online servers (endless-online.com and every name under it), on
  any port.
- The server reads the import's carried passwords only under `password_hash = argon2id`. A database without the
  import tables starts as before.

### Docker

- New `server/docker/compose.yml`: the server on MariaDB 11.4, with `setup` run once to make the database and its
  least-privilege user. The passwords are files in `docker/secrets/`, and the game's ports are published on 127.0.0.1
  only (docs/server/DOCKER.md, "MariaDB with Compose").
- New `Dockerfile.release` and `compose.release.yml`: the same stack from a release's Linux programs, nothing
  compiled. The Linux server package holds them in `docker/`, and its QUICKSTART gives the commands.

### Release packages

- Desktop clients for Windows and Linux (32-bit x86, as the originals): `client-windows-x86.zip` and
  `client-linux-x86.tar.gz`, each with the 0.0.28 and 0.3.29K programs. The Windows client needs nothing installed;
  the Linux client needs the 32-bit libraries its QUICKSTART lists.
- A desktop client for macOS on Apple Silicon, `client-macos-arm64.tar.gz`: both programs, 64-bit, for macOS 13.3 or
  later, signed with a Developer ID and notarized by Apple. It needs nothing installed; its QUICKSTART says what
  macOS asks on the first run.
- macOS server and tools packages for Apple Silicon (`server-macos-arm64.tar.gz`, `tools-macos-arm64.tar.gz`), signed
  with a Developer ID and notarized by Apple.
- An LXC container template, `lxc-amd64.tar.xz`, for Proxmox VE 9 or newer and Incus (Incus also takes the small
  `lxc-incus-metadata.tar.xz`). It is Debian 13 with the Linux package's programs and a systemd unit that starts the
  server. Like the Docker image it holds no game data: copy or mount your GameServer folder into `/srv/eo`
  (docs/server/LXC.md).
- Every server package and the tools packages hold `verity-worldtool` and the migration guide.
- Building the packages downloads no licence text from another site: the fonts' LGPL text is part of the source,
  every file the fonts folder copies from another project is checked against its pinned hash, and the macOS tools
  package takes the music bank's licence from the verified Windows package.

### Desktop client: 64-bit

- Both game versions build and run as 64-bit programs, which the macOS client is. The Win32 handles the game keeps in
  an `int` are small table numbers, so none is cut short on a 64-bit system: the libraries' handles, the groundwork
  by Sorokya (@sorokya), then 0.3.29K's menus, clipboard and drawing contexts.
- 0.3.29K's five places that keep a real address in an `int` or count on a 32-bit `long` are adapted
  (docs/client/ADAPTATIONS.md, A036 to A040), and its `clock()` stays BCB5's 32-bit count. The Windows and Linux
  clients, still 32-bit, compile the original's code to the same types.

### Branding

- The README banner, the social preview and the release header carry a Play / Host strip.

### Tests and developer tools

- The world tool's tests run on a made-up world, with seeded mutation runs over pubs, INI files, quests and REOSERV's
  JSON pubs.
- The database import's tests use EOSERV's, etheos's and REOSERV's own schema scripts. A live flow imports a source,
  then logs its account in on a running server, on SQLite and on MariaDB.
- Every translated fixture quest is loaded in the original's quest engine, with the states the world map gives it.
- New tests/migration/: a scripted run follows the guide's own commands in a sandbox, then checks the sources are
  unchanged, the expected losses, the verify, a login with a carried password, the characters, their quest progress
  and each command's `exit N` line.
- The macOS build and its tests run in CI, with the client's unit tests for both game trees, 64-bit, and the LXC
  template is booted and checked in CI on Proxmox VE, Incus and LXC. `client/docker/linux-client.sh clang test
  x86_64` runs the client's tests on 64-bit Linux.
- `verity-doctor` prints the exact install command for each missing tool on your system.
- `verity-check` formats and tidies the asset tools' source (client/tools/assets) too.

## 1.2.1

A small fix release. Upgrading needs no changes to your files.

### Client

- Fixed: on a lagging machine, a letter typed in a text box could appear twice ("Secret12" became "SSeccret122",
  and the login was refused). While a text box has the focus, each key is now typed exactly once. Walking and every
  key outside a text box keep their timing (docs/client/SEMANTICS.md #13).

### Tests

- The 0.3.29K live test opens only a barber in reach and retries once, so a busy machine can't fail it.

## 1.2.0

An extended v29 preset with our own client fixes, other players' TP shown in 0.3.29K, and an operator activity
log. Everything new is off by default: a 1.1.0 install upgraded with its own settings plays exactly as before.

### Presets

- New `presets/0.3.29k-extended`: v29 with every client fix below on, `show_others_tp` and `activity_log` on.
  `presets/0.0.28` and `presets/0.3.29k` are unchanged.

### Client (0.3.29K)

Each fix is its own switch under `fixes` in `verity-site.json` (docs/OPERATING.md, "Site configuration"). Off runs
the original's code path. Details are in docs/client/ADAPTATIONS.md, A030-A035.

- `npcBalloonQueue`: an NPC speaking while its speech balloon shows no longer crashes the client.
- `spellPopupGuard`: a discover spell on an NPC missing from the NPC file no longer crashes the client.
- `discoverSpellTarget`: discover spells take a target and show the NPC's weakness.
- `fkeySpellFallback`: F1-F8 with an empty hotkey cast the spell in that spell-panel column (Shift: second row).
- `spellIconUntilCast`: the armed-spell icon stays on the map until the spell is cast or dropped.
- Other players' TP drain and recovery are shown, like their HP, when the server sends them.

The first four come from our 0.3.29L and 0.3.29M builds of the original client. The client still reports 0.3.29.

### Server

- `[v03] show_others_tp` (off by default): tells 0.3.29K players about other players' TP drain and recovery, at the
  points where the original tells them about HP. It uses a new packet that a stock 0.3.29K client ignores
  (docs/server/PROTOCOL-EXT.md).
- `[server] activity_log` (off by default): one time-stamped console line per event: connect, disconnect (and who
  closed it), login (or refused, with the reason), account and character created or deleted, enter game, logout,
  and resume. It never logs passwords, hashes, tokens, chat or packet contents.
- The console's `status` reply is now documented: `sql` counts queries waiting for the database thread, and `n/a`
  means less than 1 KB (both as in the original).

### Seamless reconnect

- Quitting through the game's own menu now ends the session at once. Only a dropped connection, a closed tab or a
  page left is held for reconnecting.

### Packages and tools

- The Windows server packages build reproducibly: the same commit gives byte-identical executables and PDBs.
- `verity-test` checks the compilers and build folders first, and says exactly how to fix a missing tool or a
  broken build cache (`--fresh`).
- A release test checks that every file a preset's README lists actually ships.

### Tests

- 278 server tests, including real-socket tests of the activity log and reconnect.
- The undefined-behaviour sanitizer build now links and passes (one check that only covered our own classes is off;
  docs/server/BUILD.md).
- The timer test proves the exact 15.625 ms tick on a simulated clock, so a busy machine can't fail it.

## 1.1.0

Adds the **0.3.29K client** alongside 0.0.28, and brings the server up to v29 as closely as the patch notes and the
official client allow. 0.0.28 stays the default: a 1.0.x install upgraded with its own settings runs as before
(`tests/e2e/compat-1.0.0.mjs` checks this against the 1.0.0 packages). To serve 0.3.29K, see docs/OPERATING.md,
"Choosing a game version". Every 1.0.1 fix is included.

### Server

- `[game] clients` chooses which client the server speaks to: `0.0.28` (the default), `0.3.29`, or both.
- A 0.3.29 client on a 0.0.28-only server now gets its own "Incompatible server protocol" message.
- New `[v03]` settings section for 0.3.29K play, every key explained in docs/server/CONFIG.md:
  `account_reply_timeout_s`, `skins`, `hair_styles`, `name_max_length`, `barber_price_per_level`, `captcha_kills`,
  `captcha_reward_exp`, `boss_bars`, `item_lookup`, `hotswap`. A bad value stops the server at start-up.
- 0.3.29K features the original server lacked:
  - the login screen's account recovery button, `#item` and `#npc` lookups, title certificates;
  - account creation without the two-minute stall;
  - swapping a weapon or shield over a worn one;
  - the new item types: transformation, skill book, title certificate, hair tool;
  - boss health bars, and an optional anti-bot captcha (off by default);
  - 0.3.29K's character creation limits, name capitals, titles, barber prices and admin command replies.
- `verity-dbtool export` leaves resume tokens out of backups, and `import` accepts dumps that have them.
- Failed database statements are written to the server log (never the statement's text).

### Client

- The 0.3.29K client in the browser, built from its own copy of the archived source (docs/client/ADAPTATIONS.md).
  `client.version` in `verity-site.json` picks which client a page loads.
- 0.3.29K on phones: its window menu, hotkey bar and Alt windows are usable by touch.
- Fixed: NPCs didn't appear in 0.3.29K (A028), Alt+P read an unset field (A029), and a 0.3.29K reconnect ended on
  "Server busy".
- 0.0.28 and 0.3.29K pages on one site keep separate friend lists, ignore lists and settings.

### Tools

- `verity-assets --version 0.3.29k` prepares 0.3.29K game data from your own copies, without running any of their
  programs.

### Packages

- `presets/0.0.28` and `presets/0.3.29k`: each version's settings, ready to drop in.
- The web package adds `site-0.3.29k/`, the 0.3.29K page.

### Tests

- The protocol fuzzer covers 0.3.29K connections.
- End-to-end runs for 0.3.29K on desktop and phone layouts, and an upgrade check from 1.0.0.
- `verity-doctor` checks your setup and `verity-test` runs the whole suite. AGENTS.md guides contributors and
  AI coding agents.

## 1.0.1

A security and reliability update. Upgrading needs no changes to your files.

### Security

- Player text is now escaped before it reaches the database. In 1.0.0 a guild leader could make a kick or rank
  change hit every member of a rank, and the computer id in an HGM ban could rewrite the ban's command.
- `verity.example.ini` stores passwords as argon2id (`[security] password_hash = argon2id`). Old accounts are
  rehashed at their next login. A `verity.ini` without the key keeps 1.0.0's behaviour.

### Server

- HGM bans (`$>`) are now saved; in 1.0.0 the command was malformed and saved nothing.
- Permanent bans no longer lapse 750 seconds after each server start.
- The server creates its `logs/` folder, and `verity-dbtool` creates the database folder, instead of failing.

### Client (phones)

- Fixed: a letter could repeat while typing ("tester" became "teeeeeeeeester") when the page stalled briefly.
- Fixed: a tap or drag during a stall could turn into a long-press (right click).

### Tests

- The live server tests wait for real replies instead of fixed pauses, so they pass on a busy machine.

## 1.0.0

The first release: the original Endless Online server and client (0.0.28), rebuilt on modern compilers, with
the client playable in the browser. The game, its rules and its screens are the original's; every difference is
listed with its reason in `docs/server/ADAPTATIONS.md` and `docs/client/ADAPTATIONS.md`.

### Server

- `verity-server` for Windows x64 and Linux x64, and a Docker image. It reads the original GameServer folder
  (`config/server.ini`, `maps/`, `pub/`, `quests/`) as it is.
- Players connect over the original TCP port and over a WebSocket port for the browser (8079 by default), with
  `wss://` from the server's own certificate or behind a reverse proxy (nginx, Caddy) that forwards to it.
- SQLite by default, or MariaDB/MySQL. Passwords can be stored as salted hashes.
- A player whose connection drops comes back to the game without logging in again, within a configurable window.
- Settings in `config/verity.ini`, each with a default and an environment override (`VERITY_<SECTION>_<KEY>`); the
  MySQL password can come from `VERITY_DB_PASSWORD` only. See `verity.example.ini`.
- `verity-dbtool`: creates a new database, imports and exports `mysqldump` files of `endless_db`, verifies an import
  row for row, and upgrades account passwords to hashes with a backup and a restore.

### Client

- The 0.0.28 client in the browser (WebAssembly). No install: players open the site's address.
- Game data downloads as the game needs it, from your own copy of the 0.0.28 data, and is kept in the browser, so a
  second visit starts without downloading again.
- The picture is the original 640 x 480, scaled to the window and kept sharp. Smooth walking and scrolling are the
  default; the original's drawing rate is one setting away, and the site decides whether players may choose.
- Phones and tablets: touch controls in the game's own style, and the layout follows the screen.
- The operator release (`web` package) connects to the host and port named in the site's `config/setup.ini`, over
  `wss://` when the page is https. The page's own settings are in `verity-site.json`.
- Runs in Chrome and Edge 137+ and Firefox 153+ (tested), and Safari 27+ (iOS 27; it has what the game needs, not
  tested). An older browser says it cannot run the game and names these, instead of stopping on the loading screen.
- A crash is reported on the page and, when the site accepts it, to the site (`POST crash-log`).

### Asset tools

- The `tools` packages, one for Windows and one for Linux, turn an operator's own copy of the 0.0.28 client into the
  site's `assets/` folder (on Windows with the Visual C++ Redistributable, as for the server):
  `verity-assets --from <client> --out <site>/assets --site-server HOST:PORT`.
- The page draws its text with the original's two faces, MS Sans Serif and Arial, made from freely licensed fonts
  (Wine's MS Sans Serif replacement, LGPL 2.1+; Liberation Sans, SIL OFL 1.1) with their licences, a dated notice
  of what was changed, and the Wine face's source beside them. Line heights, baselines and character widths are the
  original's (but for a few accented letters at the smallest Arial); some letter shapes differ slightly.

### Not included

The packages hold no game data, music bank, original fonts or other files under someone else's licence. Each
operator supplies their own copy of the 0.0.28 client and GameServer data; `QUICKSTART.md` in each package says where
it goes.
