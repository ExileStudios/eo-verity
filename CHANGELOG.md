# Changelog

EO Verity's version is the `VERSION` file at the top of the repository. The server prints it at start-up and for
`--version`, `verity-dbtool --version` prints it, the page writes it to the browser's console, and the release
packages carry it in their names. Versions follow [Semantic Versioning](https://semver.org/): a new major version
when an operator has to change something to upgrade (a configuration key, the database, the site's files).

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
