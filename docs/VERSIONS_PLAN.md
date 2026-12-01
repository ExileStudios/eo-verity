# Versions plan: 0.0.28 and 0.3.29K as settings (EO Verity 1.1.0)

Status: phase 1, research and plan only. No code yet. The client work came first; the server items began as
proposals. Every finding below comes from the archive's reconstructed source (the endless-online-archive,
which this repository does not hold: `0.0.x/0.0.28/GameClient/src` = **A**, `0.3.x/GameClient/src` = **K**,
`0.0.x/0.0.28/GameServer/src` = **S**) and from the two patch-note pages
(https://www.endless-online.com/deep/patch.html, https://www.endless-online.com/deep/techinfo.html, both fetched without
trouble).

Evidence marks, used throughout:

- **[code]** proved by the client (or server) source, with file and function;
- **[notes]** stated in the patch notes or the techinfo page;
- **[inferred]** our reading, not proved by either.

## 0. Decisions and hard requirements

- **Release.** 0.3.x support ships as EO Verity **1.1.0**, a minor version.
- **Compatibility is a hard requirement.**
  - 0.0.28 stays the default everywhere.
  - Every 1.0.0 `verity.ini`, `verity-site.json`, `setup.ini` and converted game-file folder (`assets/`) must keep
    working on 1.1.0 unchanged, with the same behaviour.
  - Every new setting therefore has a default equal to 1.0.0's behaviour. A missing key means 0.0.28.
  - Section 3.6 lists the places where that requirement is at risk.
- **Which 0.3 build.** The 0.3 preset targets **0.3.29K**, the last build of the line in the archive (commit 3f6cf7b).
  There is no "0.3.28" release. The author can change this target: the archive also has 0.3.29D, D2 and E to J. Most
  0.3 server work applies from D on, and section 1.4 lists what each build added.
- **No 0.3 GameServer exists.** The only server is 0.0.28's. The 0.3 server behaviour is adapted from three sources:
  - the 0.3.29K client: what it sends and expects;
  - the patch notes;
  - the 0.0.28 server's own rules.

## 1. Client differences, 0.0.28 to 0.3.29K

Size of the change: 266 of the shared units differ, 24 units are new and 3 are gone (Datafile.h and
Gfx_npcs/Gfx_sprites, which split into the Gfx_global_* and Gfx_mapnpc(s) units). Across the two trees the diff is 781
files, +38,421 −30,178 lines. The commit messages of c0eaac2 (0.1.29) through 3f6cf7b (0.3.29K) list every new and changed
function.

### 1.1 Protocol

**What does not change** [code]:

- **Framing.** Two-byte length, base 253, plus 1, low byte first.
- **Number encoding.** Base 253, each digit plus 1; 254 pads; 255 separates tokens.
- **Client-to-server encryption.** `ScrambleBytes(send_key)` then `FlipHighBits`.
- **Server-to-client decoding.** Reverse order.
- **Raw frames.** `255 255` plus codes 4 to 12, for the map and the file parts.
- **Sequence numbers.** The init reply seeds them as `7*b4 + b5 - 13`. The counter runs 1..9, 0. The account reply
  replaces the start value, and the `OP_SECURITY` ping resets it.
- **`HashChallenge`.** Same arithmetic.

Sources: `Packetcontrols.cpp` in A and K, `Tmainform.h:301` in K, `Client_SendEncoded` and `Connection_Ping` in S.

**Init and handshake** [code]:

- **Init packet.** Unencrypted, same layout:
  - fields: `challenge(3) | major minor build | 112 | serial`;
  - 0.3.29K sends `0 3 29`; the letter K is never sent;
  - 0.0.28 sends `0 0 28`.
- **The 0.0.28 server accepts 0.3.29.** `Server_HandleInit` in S checks each part against a minimum.
- **New raw reply 20** (0.3.29D): "Incompatible server protocol (N)".
  - The 0.0.28 client ignores it.
  - A server can use it to turn away a client it cannot serve.
- **`BuildVersion=` in setup.ini** overrides the build byte (`TMainForm.cpp:476`) [code][notes]. Server owners can gate
  on it.

**Login, account and character**:

- **Unchanged layouts** [code]:
  - login request;
  - account name check;
  - account create;
  - character create, select and delete;
  - welcome reply 1: session, character id, map id, map checksum and size, then each pub file's checksum and record
    count;
  - the file-part requests, `RequestGameData`;
  - welcome reply 2.
- **The extra signup token.** Account create may carry a 7-character signup code as a 9th token. The 0.0.28 server's
  parser stops before it, so the token is harmless [code].
- **New in 0.3.29D** (all optional for the server) [code]:
  - `LOGIN CONFIG` (skins, hairs, name length; defaults 4, 20, 12);
  - `ACCOUNT CONFIG` (reply timeout, email confirmation; defaults 120 s and off);
  - the signup PIN flow (`ACCOUNT CONFIRM`);
  - password recovery (`LOGIN GET/NEW/CONFIRM/UPDATE`);
  - login reply codes 7 and 8, and account reply code 8 (wrong PIN).
- **Behaviour that hurts on the 0.0.28 server: the 2-minute account-create stall** [code].
  - After the account-name check, 0.3 waits `server_reply_timeout` before it shows the create form.
  - 0.0.28 waited 512 ticks instead.
  - That timeout defaults to **120 s** (`Animationprotector.cpp:65`). Only `ACCOUNT CONFIG` can shorten it, to no less
    than 10 s.

**Families and actions** (the two enums are identical; 0.0.28 already defined `OP_BOSS=52` and `OP_CAPTCHA=249`
without using them) [code]:

| Direction | Pair | Since | Server today |
|---|---|---|---|
| S→C new | LOGIN CONFIG/GET/NEW/CONFIRM/UPDATE | 0.3.29D | never sent |
| S→C new | ACCOUNT CONFIG/CONFIRM | 0.3.29D | never sent |
| S→C new | PAPERDOLL SWAP (equip over a worn weapon or shield) | 0.3.29D | never sent |
| S→C new | CHAT UPDATE / CHAT ERROR (admin command echo) | 0.3.29D | never sent |
| S→C new | BOSS SYN1 (slot, npc, damage, hp%, state; 0.3.29D layout) | 0.2.29 | never sent |
| S→C new | CAPTCHA OPEN/UPDATE/CLOSE | 0.3.29H | never sent |
| S→C new | ADMIN CONFIRM (`#item` / `#npc` lookups) | 0.3.29I | never sent |
| S→C new | ADMIN NEW/ADD (server memo dialog) | 0.3.29K | never sent |
| C→S new | LOGIN GET ("R", the recover button), NEW, CONFIRM, UPDATE | 0.3.29D | **disconnects** |
| C→S new | ACCOUNT CONFIRM (only when the server turned confirmation on) | 0.3.29D | **disconnects** |
| C→S new | ITEM PUBLIC (title certificate, item type 28) | 0.3.29D | **disconnects** |
| C→S new | CAPTCHA RESULT/REQUEST (only for a captcha the server opened; K's hidden `#badcaptcha` opens one the client checks itself, reward 0: no CAPTCHA packet, though the line itself still goes out as public chat, K not marking it handled [code: K Sys_keyboard.cpp]; e2e `tests/e2e/flows/k-badcaptcha.steps`) | 0.3.29H | **disconnects** |
| C→S new | ADMIN GET (the `#item` / `#npc` chat commands) | 0.3.29I | **disconnects** |

- **Why "disconnects".** `Player_HandlePacket` in S returns false for any pair it has no handler for, and
  `Server_ClientRead` then closes the socket [code]. A player on today's server is disconnected by:
  - the login screen's recover button;
  - typing `#item` or `#npc`;
  - using a type-28 item.
- **Changed packets that still parse 0.0.28's layout** [code]. Each extension is a trailing field the client reads only
  when the packet is long enough:
  - `ITEM GIVE`: an optional set-amount flag, 0 adds and 1 sets [notes: techinfo valueMode].
  - `ITEM RESULT`: item types 5, 7 and 28 added; type 3 heals from the pub values.
  - `GAMEBAR RESULT`: optional max HP/TP/SP.
  - `GAMEBAR GROUP`: 0 means "leave it as it was".
  - `BARBER OPEN`: optional style count and prices.
  - `SKILL` learn: optional gold left.
  - `GROUP GROUP`: loop bound.
  - Appearance change: kinds 4 (skin) and 5 (gender).
- **Removed packets.** None.
- **Robustness.** 0.3 indexes its local NPC file directly (`GetNpc(id-1)`), so an NPC id past the end of the client's
  file crashes it [code]. The server must never send NPC ids the client's file lacks.

### 1.2 File formats

**Pub files** (`.eif`, `.enf`, `.esf`, `.ecf`) [code]:

- **Unchanged:**
  - names (`pub/datNNN.eif`, `dtnNNN.enf`, `dslNNN.esf`, `datNNN.ecf`);
  - the 10-byte header in each part (magic, checksum high and low, record count, version byte);
  - the record layouts, byte for byte: item = name + 58, NPC = name + 39, spell = name + shout + 51, class = name + 14.
- **K reads parts more tolerantly.**
  - A reads exactly 900 records a part, 250 for classes, so a shorter part misaligns.
  - K stops at the end of each part.
  - The 0.3 Pub Studio (misc/EoPub) splits parts at 900 rows *or 64,000 bytes*, so 0.3-era pub files can be unreadable
    by the 0.0.28 client. That matters for a shared world (3.1).
- **The "checksum" is not a hash.** It is a random signature written by the pub editor. The server passes it through,
  and the client compares it with its local copy [code].
- **K stores the version byte but never uses it.**
- **A bug fixed in K.** A reads an item's STR requirement one byte early (A QUIRKS); K reads it correctly.

**Map files** (`maps/NNNNN.emf`) [code]:

- **Unchanged:** the 46-byte header and all sections (NPC spawns, doors, chests, tile specs, warps, nine graphic layers,
  signs).
- **Changes in how K uses them:**
  - the name is cut at 23 characters instead of 16;
  - K reads the spawn records' NPC ids to set `has_boss`, so it needs the NPC file loaded before maps;
  - edge tiles and minimap marks are drawn differently.
- **`Mapglow` is dead code.** Nothing fills `MapController::glows`, so no map section is needed.

**Graphics** (`gfx/gfxNNN.egf`, PE resource DLLs of bitmaps) [code]:

- **Unchanged:** the format, the library numbering 1 to 25 and every resource-id formula.
- **K loads them through `GfxVault`** (`LoadLibraryExA` as data, an idle unload timer), and through `GfxTransfers` for
  dialog bitmaps.
- **What K needs that the 0.0.28 files lack:**
  - **gfx002** ids 170 to 174, 176 and 177: element icons, popup icons, spare surface, edit canvas, crafter window,
    visual-document background, captcha background.
  - **gfx002 ids 122 and 123 mean different pictures in K.** A 0.3 gfx002 is required, not optional.
  - **gfx008** id 109, the kind sheet.
  - **gfx026**, visual documents: a whole new library.
  - Whether bitmaps both versions share (for example the HUD sheet 158) kept their sizes cannot be checked without 0.3
    data [inferred].
- **Themes (0.3.29F)** [code]:
  - `gfx/themes/<base>000.ini` (KEY=VALUE, six header keys, then colour keys);
  - `<base>001.egf` and `<base>002.egf` replace gfx001 and gfx002.
- **Fonts (0.3.29D)** [code]:
  - K draws with the Windows system faces Arial, MS Sans Serif and **Forte**, through `Fonts.cpp`.
  - Forte is a licensed Monotype face; see 3.6.

**Sounds** [code]:

- **K reorganises sfx into subfolders:**
  - `sfx/client/sfxNNN.wav`: interface sounds;
  - `sfx/ctrl/sfxNNN-R.wav`: four random variants each;
  - `sfx/effect/efxNNN.wav`: spell effects;
  - `sfx/instr/ifxNNN.wav`: one sample per instrument, pitched per note;
  - plus the flat `sfx/sfxNNN.wav` for sounds the server names.
- **0.0.28 is flat:** `sfxNNN`, plus `gui`/`har` notes.
- The mapping from the old sounds to the new ids is not derivable from code alone [inferred]: the 0.3 data is needed.

**Data files** [code]:

- `data/dat001-012.edf`: same format.
  - The credits are now built into K, which only checks that the files exist.
- **New `data/dat013.edf`.**
  - Captcha pictures, a fixed obfuscated file.
  - K's start-up check requires it: exact size `0x1597B`, a checksum, and a marker byte.
- **Unchanged:** `help/*.ehf`, `mfx/`, `jbox/`, `config/friends.ini` and `config/ignore.ini`.

**setup.ini** (`config/setup.ini`) [code]:

- **K parses it differently.**
  - It skips `#` and `[` lines.
  - It keeps the value's case.
  - Switches accept ON, OFF, 1 and 0.
  - Values are validated and clamped.
  - A, by contrast, upper-cases each whole line and strips its spaces.
- **Changed defaults:**
  - FULLSCREEN off;
  - SKIPINTRO on;
  - SKIPSOFTPAD on;
  - STATIC* on;
  - SOUND and MUSIC become volumes (100 and 50).
- **New keys (31).** BUILDVERSION, AUTOACCOUNTNAME, DDRAWHARDWARE, LIGHTING, FORCEBUFFER, FORCECLIENTSIZE, SCALE,
  POSITION, WASDKEYS, ALWAYSGHOST, THEMEFILE, SOUNDBUFFERS, SHOWBALOONNAME, AUTOOPENINVENTORY, EXTENDEDTOOLTIP,
  ELEMENTALICONS, HOTKEYNOTIFICATIONS, STATUSWIDGET, AUTODROPGAMEBARS*, MINIMAPMODE, RADARPOSITION, RADARCOORDS,
  MINIMAPICONS, MINIMAPGRID, IDLEDISCONNECT, DEFAULT/NPC/GROUPCOLOR, DEBUG and SHOWGRIDCURSOR.
- **No key was removed.** A 0.0.28 setup.ini is read by K, with K's defaults for the new keys.

**Registry** (platform-emulated in the web build) [code]:

- **A's key:** `Software\EndlessOnline\<account>\<character>\...`.
- **K's key:**
  - It adds `<host>:<port>` before the account.
  - It adds a `hotkeys` subkey (16 slots, stored as `kind:id`).
  - K's `SetAccountName` is a no-op, so the account part of the key is always empty [code].

### 1.3 Features (0.0.28 to 0.3.29K)

**Client-only (no server work)** [code]:

- **Tooltips** (0.1.29; scrolling and AoE in 0.2.29).
- **Settings rework:**
  - WASD and space keys;
  - DDraw, scale and position;
  - minimap modes and radar;
  - status widget;
  - auto-drop bars;
  - balloon names and colours;
  - idle disconnect.
- **Private-chat tabs.**
- **Hotkeys** (2×8 item and spell slots, 0.3.29D).
- **Notifications** (low health, item and spell readiness).
- **Elemental-weakness popups** (0.2.29).
- **Crafter window** (0.3.29D2). It uses the existing SHOP packets.
- **Barber window** (0.3.29E).
- **File themes** (0.3.29F), which replace TextTheme.
- **Visual documents** (0.3.29G; item type 8, gfx026; no packet).
- **Positional sound.**
- **Lighting and darkness.**
- **A wider draw range** (dx + dy ≤ 12 instead of 11).
- **Friendlier missing-file and DirectX messages** (0.3.29K).

**Needs the server:** see section 2.

### 1.4 Release progression (so the author can pick another 0.3 build)

| Build | Commit | Adds |
|---|---|---|
| 0.1.29 | c0eaac2 | tooltips, settings rework, WASD, private tabs; no protocol change |
| 0.2.29 | c5d3d4d | boss bars (an older BOSS SYN1 layout), elemental popups, account reply-timeout precursor, class parents |
| 0.3.29D | a579b0c | hotkeys, notifications, fonts, LOGIN/ACCOUNT CONFIG, email PIN, recovery, PAPERDOLL SWAP, BOSS SYN1 (new layout), CHAT UPDATE/ERROR, item types 5/7/28, barber fields, AlwaysGhost |
| 0.3.29D2 | 2ab0d1a | crafter window |
| 0.3.29E | 9b4a961 | barber window |
| 0.3.29F | ea0db79 | file themes |
| 0.3.29G | e836653 | visual documents (gfx026, item type 8) |
| 0.3.29H | 40cba37 | captcha (needs dat013) |
| 0.3.29I | 50c90ca | `#item` / `#npc` lookups (ADMIN GET/CONFIRM) |
| 0.3.29J | c8b4c7f | lookup display fixes |
| 0.3.29K | 3f6cf7b | ADMIN NEW/ADD memo dialog; reload of pub files from a folder; friendlier error messages |

## 2. Server work to speak 0.3.29K

The 0.0.28 server already passes the init check, the login, the account, the character steps, entering the game and
the file transfers for a 0.3.29K client [code]. Everything below is behind the version setting (3.1). Nothing changes
for 0.0.28 clients.

| # | Item | What the server does | Evidence |
|---|---|---|---|
| S1 | Never disconnect on the 9 new C→S pairs | Handle each pair, or at least ignore it with a "disabled" reply: recovery `LOGIN NEW` reply 4; `ADMIN GET` no reply; `ITEM PUBLIC` see S5. Recovery runs before login | [code] K `Sys_mouse.cpp:4387`, `Sys_keyboard.cpp:1044`; S `Player_HandlePacket` |
| S2 | `ACCOUNT CONFIG` before or with the account-name reply | Timeout 10+ s and confirmation off; this ends the 2-minute create stall | [code] K `Animationprotector.cpp:65, 698-727`; [notes] "sent after the client's first account-name check" |
| S3 | `LOGIN CONFIG` after the first login request | Skin and hair counts and name length, from the server's own limits (4, 20, 12 match S); character create is validated against the same limits | [code] K `Packetproces.cpp:355, 1371`; [notes] "sent after the first login request" |
| S4 | `PAPERDOLL SWAP` | Equipping over a worn weapon or shield puts the old item back in the inventory and sends SWAP. S today refuses silently (`Player_EquipItem`) | [code] K `Ctrl_inventory.cpp:370-420`, `Packetproces.cpp:699-760`; [notes] "+ swappable weapons and shields **" |
| S5 | Item types 5, 7, 28 and 29 on `ITEM DO`, plus `ITEM PUBLIC` | 5 changes the skin (appearance change 4 to others); 7 teaches the spell and saves it; 28 sets a title (stored, shown); 29 sets the hair. Type 8 is client-only and must not be consumed. S today removes the item before checking its type, so unknown types are lost | [code] K `ITEM RESULT` handling, S `Packets.cpp:2503-2520`; [notes] "item.type 5: transformation", "Item title (014/021)" |
| S6 | `BOSS SYN1` broadcast map-wide on a boss hit or death | Uses the 0.3.29D layout; killed = 1 removes the bar | [code] K `Packetproces.cpp:2163`; [notes] "intended for broadcast when a boss is hit" |
| S7 | `ADMIN GET` → `ADMIN CONFIRM` | Item: drop sources, crafts, sellers, quest rewards, gather and chest counts. NPC: drops and spawns. Built from S's drop, shop, craft, quest and spawn tables | [code] K `Packetproces.cpp:4380`; [notes] "Lookup notification (048/009)"; reply layout from code only |
| S8 | `CHAT UPDATE` / `CHAT ERROR` for admin-command feedback; `ADMIN NEW/ADD` for server text | Optional, but cheap | [code] K `Packetproces.cpp:2656, 4531`; [notes] "+ new dialog packet", "+ dialog.addText packet" |
| S9 | Captcha | OPEN, verify, UPDATE and CLOSE with exp; an in-captcha flag blocks exp gains. Off by default | [code] K `Ctrl_captcha.cpp`; [notes] "local or remote captcha check", the inCaptcha advice. Techinfo gives the reward as 3 bytes, the client reads 4: follow the client |
| S10 | Email PIN on signup, password recovery | Needs a mail backend; off by default | [code] K `Packetoperations.cpp`; [notes] marked "**" (needs server support) |
| S11 | AlwaysGhost walking through NPCs | S drops a walk onto an NPC tile without a reply, so client and server diverge; allow it or refuse with a refresh. The walk-sync fix (A-STEPSYNC: a refresh on a refused step) already covers the refusal | [code] K `Ctrl_game.cpp:338`, S `Walk_Execute`; [inferred] the remedy |
| S12 | Optional trailing fields | ITEM GIVE set-amount flag (0 adds, 1 sets); GAMEBAR RESULT max HP/TP/SP; BARBER OPEN style count and prices | [code]; [notes] "Barber open (038/013)", "Item give (014/026)" |
| S13 | Discover spells (skill type 3) do no damage | The client sends a normal cast | [code] K `Sys_mouse.cpp:3029`; [inferred] server rule |
| S14 | View range one diagonal wider | dx + dy ≤ 12 | [code] K `Packetcontrols.cpp`; [inferred] that the server must match |
| S15 | Never send an NPC id outside the client's NPC file | Already true when the server and client pub files agree | [code] K `GetNpc(id-1)` |
| S16 | Raw init reply 20 for a client the server will not serve | See 3.1 and 3.6 | [code] K `Packetcontrols.cpp` |

No new timers or keepalives are needed: the only periodic exchange is still the `OP_SECURITY` ping [code].

## 3. Design: a version is a setting

### 3.1 Server: one binary, a protocol setting

**One binary. A new key, `[game] clients` in verity.ini.**

| Value | Meaning |
|---|---|
| `0.0.28` (default; also when the key is missing) | Exactly 1.0.0's behaviour |
| `0.3.29` | 0.3 clients only |
| `0.0.28, 0.3.29` | Mixed |

**How it works:**

- **The client's version is known per connection** from its init packet (`major minor build`), before anything else
  [code]. Each connection carries its protocol, and the 0.3 behaviour (S1 to S15) applies only to 0.3 connections. A
  mixed server therefore serves both clients at once, with each one seeing its own protocol.
- **A client whose version is not listed** gets raw reply 20 if it is a 0.3 client: "Incompatible server protocol".
  A 0.0.28 client gets the original's wrong-version reply 1.
- **Why not two binaries:**
  - The game rules are the same.
  - The pub and map formats are the same.
  - The wire format is the same.
  - The differences are a set of extra handlers and trailing fields.
  - Two binaries would fork the 0.0.28 port, which has to stay byte-faithful.
- **World data stays one folder per server** (pub, maps, server pubs). A mixed server must serve pub files the 0.0.28
  client can read: every part a full 900 records, except the last (1.2). The server checks this at start-up when
  0.0.28 is in `clients` and refuses to start otherwise, with the reason [inferred rule, from A's loader].
- **Optional 0.3 features get their own keys, all off or defaulted**, in a new `[v03]` section:
  - `account_reply_timeout_s`;
  - `skins`, `hair_styles`, `name_max_length`, `barber_price_per_level`;
  - `captcha_kills` (0, the default, is off) and `captcha_reward_exp`;
  - `boss_bars`, `item_lookup` and `hotswap`, each on by default (0.3's behaviour); off sends no reply and keeps
    the connection, so a private server can turn the feature off.

  They take effect only for 0.3 connections (docs/server/CONFIG.md, [v03]).
- **Out of scope: `email_validation` and `password_recovery` (S10).** Both need a mail backend (an SMTP server, its
  account and its secrets) that the server does not have, so a switch for them could not work. The server sends
  confirmation off and answers recovery with "Recover Disabled", which is K's own off state (ADAPTATIONS.md, S10).
- **Server adaptations go in the server ledger.** Each 0.3 behaviour is a recorded adaptation
  (docs/server/ADAPTATIONS.md and adaptations.ledger), so the 0.0.28 path stays provably the original's.

### 3.2 Client: one game tree per archived client, one wasm each

- **The ported game code is a copy of the archive's units, with ledgered hunks.** Today that is `client/game/`, 288
  files, `client/game/adaptations.json` and docs/client/ADAPTATIONS.md.
- **For 0.3.29K, add `client/game-0.3.29k/`**:
  - a copy of `0.3.x/GameClient/src` at 3f6cf7b;
  - its own `adaptations.json`;
  - its own ADAPTATIONS section;
  - each 1.0.0 adaptation (A001 onwards) carried forward where the 0.3 unit still has the same code, and recorded
    again where it differs.
- **`verity-clientdev ledger` checks both trees.** It takes `--tree game --archive 0.0.28` and
  `--tree game-0.3.29k --archive 0.3.x`.
- **Shared code stays shared:** `platform/` (the VCL, TDx, Win32 and GDI stand-ins, net, gfx, audio) and `client/adapt/`
  (DrawRate, MapPrefetch, Reconnect).
- **Platform gaps K adds** [code]:
  - `LoadLibraryExA` used as data (GfxVault);
  - the TDx v170 headers (K builds against v162 and v170, per its LIBRARIES.md);
  - `GetTextExtent`/`DrawText` on surface DCs for Fonts.cpp;
  - the registry key shape with `host:port`;
  - more `PlaySound` variants.

  `verity-clientdev inventory` lists the exact API set per tree.
- **The build makes one wasm per tree:**
  - `verity_client.js` and `.wasm` for 0.0.28. **The names do not change**, so 1.0.0 sites keep working.
  - `verity_client-0.3.29k.js` and `.wasm` for 0.3.29K.
  - The native build likewise makes `verity_client` and `verity_client-0.3.29k`.

### 3.3 Web: the site picks the client

- **`verity-site.json` gets a new section**: `"client": { "version": "0.0.28" }`.
  - It is one of `["0.0.28", "0.3.29k"]`.
  - The shipped value is 0.0.28; a missing section or a bad value keeps 0.0.28 (`SITE_OPTIONS`).
- **The loader loads the client for that version.**
  - Script and wasm names come from a small table, so nothing else in the page needs to know.
- **Each version's data lives under its own asset root.**
  - 0.0.28 keeps `assets/` exactly as 1.0.0 lays it out.
  - 0.3.29K uses `assets-0.3.29k/` beside it.
  - The service worker's cache and IndexedDB names get a version suffix only for non-default versions. The 0.0.28
    names stay `verity-assets` and so on, so 1.0.0 caches stay valid.
- **Why one site serves one version:** a page serves one game. Offering both on one site would mean two pages, which
  an operator can already do with two folders.

### 3.4 Drop-in presets

**A new folder, `presets/`,** shipped in the release's tools package and in the repository:

```
presets/0.0.28/   verity.ini.fragment  ([game] clients = 0.0.28; [security] password_hash = argon2id; [v03] absent)
                  verity-site.json     (client.version 0.0.28, drawing as shipped)
                  setup.ini            (1.0.0's shipped setup.ini, unchanged)
presets/0.3.29k/  verity.ini.fragment  ([game] clients = 0.3.29; [v03] keys at the 0.3.29K client's defaults, with
                                        account_reply_timeout_s = 10)
                  verity-site.json     (client.version 0.3.29k)
                  setup.ini            (K's keys and defaults: SkipIntro on, Fullscreen off, sound volumes ...)
                  README.txt           (what "authentic" means for this version, and which optional features are on)
```

- **How a preset is applied:**
  - the site's two files are copied beside `index.html`;
  - the `[game]` and `[v03]` lines go into the server's `config/verity.ini`.

  `verity.ini` also carries the database, network and security settings, so the preset is a fragment, not a whole
  file.
- **0.0.28 stays the default.** The 0.0.28 preset equals 1.0.0's shipped files, so applying it is a no-op.

### 3.5 Asset tools for 0.3-era files

- **`verity-assets --from DIR --version 0.3.29k --update K`** (default 0.0.28):
  - `--from` is the 0.0.28 data; `--update` is the 0.3.29K release folder (or `VERITY_GAME_DATA_03`);
  - writes `assets-0.3.29k/`.
- **Why two folders.** No 0.3 release shipped the graphics libraries. Endless03X, J and K hold only gfx026, the
  themes and a `gfx-update/` set that the release's EgfUpdater wrote into the player's 0.0.28 libraries.
  - **Each set holds every earlier one's bitmaps.** Every updater carries its list built in. 0.3X's (updater 0.3C,
    32 bitmaps) is wholly inside K's (0.3F, 46), with 4 redrawn; J's set is byte-identical to K's.
  - **Proof:** 0.0.28 patched with X then K equals 0.0.28 patched with K alone, bitmap by bitmap, in gfx001, 002, 008
    and 025. None of K's 38 replacements equals the 0.0.28 bitmap. K adds 002:170-177, 008:109 and 025:115.
  - **The tool does the updater's work itself** (`verity-egfpatch`, `client/tools/assets/Egf.cpp`), and never runs any
    program of the release. `--update` may be given more than once, applied in order.
- **What it handles for 0.3:**
  - patches gfx001, 002, 008 and 025 with the gfx-update bitmaps;
  - copies the `sfx/client`, `sfx/ctrl`, `sfx/effect` and `sfx/instr` subfolders, gfx026, `data/dat013.edf` and
    themes;
  - checks K's start-up list: dat001-013, gfx001-025, `sfx/client/sfx001.wav`, all four `sfx/ctrl/sfx001-R.wav`,
    `sfx/instr/ifx001.wav`;
  - packs the egf files as it already does.
- **`startup-assets.json` becomes per version.** The 0.0.28 list is unchanged.
- **`--version` absent means 0.0.28,** with today's paths and output, so 1.0.0's command lines and folders keep
  working.
- **`VERITY_GAME_DATA` keeps meaning the 0.0.28 archive layout.** The 0.3 release folder is named with
  `--update` or with `VERITY_GAME_DATA_03`.

### 3.6 Risks to 1.0.0 compatibility, and open questions (flagged, not designed around)

1. **No 0.3.29K game data in the archive.** The archive holds only the 0.3 source.
   - The 0.3 client needs gfx002 with ids 170-177, gfx008 with 109, gfx026, the new sfx folders and dat013. None of
     these can be made from 0.0.28 data.
   - The author has to supply a 0.3.29K data folder. Without it, nothing for 0.3 can run, even in tests.
   - **Blocker for phase 2's e2e work.**
   - **Decided:** until the data is at hand, everything that does not need it goes ahead: the tree port, the wasm
     build and its parity checks, the setup.ini parser, the presets, the compatibility gate and the asset-tool code
     paths.
2. **Forte font.** K names Arial, MS Sans Serif and Forte (Monotype). None may ship.
   - The 1.0.0 release draws the first two from Wine and Liberation.
   - **Found: K never draws with Forte.** `Fonts::DrawString`, `TextWidth` and `TextHeight` map face 2 to "Forte",
     but nothing sets face 2:
     - every assignment of `face` in client/game-0.3.29k is 0 (Arial) or 1 (MS Sans Serif);
     - the `Fonts` constructor never sets `face`, and the heap zero-fills a new block as the original's fresh pages
       did (SEMANTICS.md #25), so the first draw is Arial.
   - **Decided:** no Forte look-alike ships. A font no code path reaches would break the minimal-includes rule.
     - An unknown face name keeps the platform's fallback: the canvas draws nothing, and its width and height are 0.
     - `tools/client/tests/font_faces_test.cpp` pins all three facts. A new face value in the source fails it, and
       the release would then need that face.
3. **Behaviour of the default server toward 0.3 clients changes.**
   - 1.0.0 lets a 0.3.29 client in, then disconnects it on the first new pair.
   - 1.1.0 with the default `clients = 0.0.28` refuses it at init with reply 20.
   - That is a change of behaviour for 0.3 clients only; 0.0.28 clients and configs are unaffected.
   - **Decided:** refuse at init with the incompatible-protocol reply (20).
4. **Mixed servers and 0.3-era pub files.**
   - A pub set exported by the 0.3 Pub Studio can have short parts the 0.0.28 client misreads.
   - The design refuses to start a server whose `clients` includes 0.0.28 with such files. A 1.0.0 config never
     includes 0.3 pub files, so it is unaffected.
   - **Decided:** yes, as planned.
5. **Registry and localStorage key shape.**
   - K keys inventory, spell and hotkey layouts by `host:port`.
   - The web's emulated registry for 0.0.28 stays as it is.
   - The 0.3 client gets its own namespace, so the two never collide.
6. **`verity-loader.js` and the service worker pick the client.**
   - Picking the wasm by version and suffixing the cache names happen there.
   - This plan only fixes the contract: 0.0.28 names unchanged, others suffixed.
7. **The 0.3 build target can change.** If the author prefers another 0.3.29 letter, only the copied tree, the preset
   and the version string change. Sections 1.4 and 2 say which items a build earlier than K lacks.
8. **Server-side features with outside dependencies.** Email PIN and password recovery need a mail service; captcha
   needs dat013 on the client. These stay off by default.

## 4. Work split and tests

### 4.1 Client

- **`client/game-0.3.29k/`** (new; copy, ledger and adaptations) and its section in docs/client/ADAPTATIONS.md.
- **`client/tools/`:**
  - verity-clientdev ledger and inventory, per tree;
  - verity-assets, with `--version` and the per-version start-up lists;
  - verity-clientdev build and `client/CMakeLists.txt`: the second target.
- **`platform/`:** the API gaps from 3.2. These are shared, so they must leave the 0.0.28 tree's behaviour exactly as
  it is, proved by the unit tests and e2e flows.
- **`client/web/`:**
  - verity-site.js / verity-site.json (`client.version`);
  - verity-settings.js;
  - index.html, if it needs anything.
- **`presets/*/setup.ini` and `presets/*/verity-site.json`.**
- **`tests/client/`, `tests/e2e/`:** the per-version flows.

### 4.2 Server

- **`server/`:**
  - the `[game] clients` setting and the per-connection protocol;
  - S1 to S16 behind it;
  - the `[v03]` section;
  - verity.example.ini and docs/server/CONFIG.md;
  - the server ledger.
- **`presets/*/verity.ini.fragment`.**
- **`client/web/verity-loader.js` and `verity-sw.js`:** the version table and the cache names (3.3).
- **`tests/server/`** and **`server/tools/`:**
  - the packet tests with a 0.3 init;
  - the flows' client (`tools/flows/EoClient.h`) with the new pairs.

### 4.3 Repository files

Root files, `docs/`, the release tool (`tools/release/`: a `presets/` folder in the tools package, and the second
client in the web package), README and CHANGELOG.

### 4.4 Test plan

1. **1.0.0 config set on 1.1.0, no edits (the compatibility gate).**
   - Take the 1.0.0 release's packages: `verity.example.ini` as `verity.ini`, the shipped `verity-site.json` and
     `setup.ini`, and an `assets/` folder converted by 1.0.0's asset step.
   - Run them on 1.1.0's server and web unchanged. Pass when all of these hold:
     - the server starts with the same effective settings (its settings dump is equal);
     - the page loads `verity_client.wasm` from `assets/`;
     - new-player, enter-game, walk and draw-rate pass;
     - the service worker reuses the 1.0.0 caches (no asset downloaded again but the manifest);
     - storage keys are unchanged.
   - Lives in tests/e2e as `compat-1.0.0` and in CI.
2. **Parity, per tree:**
   - `verity-clientdev ledger`: every hunk in each tree is recorded;
   - `verity-clientdev inventory`;
   - the client unit tests, run for both builds;
   - for 0.3, the 1.0.0 parity probes that apply (timing probe, GDI oracle).
3. **Server:**
   - packet tests for each new pair with a 0.3 init, and for the same pairs with a 0.0.28 init (which must behave as
     1.0.0);
   - a `clients` matrix (0.0.28 / 0.3.29 / mixed) for the init replies (accept, reply 1, reply 20);
   - the pub-part check on start-up;
   - fuzzing of the new parsers.
4. **e2e per version** (`--version 0.3.29k` in client.mjs). For both clients:
   - new-player;
   - enter-game;
   - walk all four directions;
   - draw-rate.

   For 0.3 only:
   - account creation with no 2-minute stall (S2);
   - login and create limits (S3);
   - hot-swapping a weapon (S4);
   - each new item type (S5);
   - boss bar sync with two players (S6);
   - `#item` and `#npc` (S7);
   - the recover button not disconnecting (S1);
   - captcha, when enabled (S9);
   - a mixed server with one 0.0.28 and one 0.3 player on the same map (duo.mjs).
5. **Assets:**
   - `verity-assets --version 0.3.29k` against the author's 0.3.29K data: K's start-up list passes;
   - `verity-assets` with no `--version` gives byte-identical output to 1.0.0's for the 0.0.28 archive.
6. **Presets:**
   - applying `presets/0.0.28` to a 1.0.0 install changes nothing (a byte-identical diff);
   - `presets/0.3.29k` brings up a working 0.3 server and site.
