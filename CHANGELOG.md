# Changelog

EO Verity's version is the `VERSION` file at the top of the repository. The server prints it at start-up and for
`--version`, `verity-dbtool --version` prints it, the page writes it to the browser's console, and the release
packages carry it in their names. Versions follow [Semantic Versioning](https://semver.org/): a new major version
when an operator has to change something to upgrade (a configuration key, the database, the site's files).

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
