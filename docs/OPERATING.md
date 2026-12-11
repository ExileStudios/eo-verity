# Operating an EO Verity server

How to run EO Verity for players: the server, the page, private and public setups, the two game versions, and the
release packages. Building from source is in [docs/server/BUILD.md](server/BUILD.md) and
[client/README.md](../client/README.md); every server setting is in [docs/server/CONFIG.md](server/CONFIG.md).

- [What you need](#what-you-need)
- [Run](#run)
- [Play on a phone on the same network](#play-on-a-phone-on-the-same-network)
- [Run a private server for players](#run-a-private-server-for-players)
- [Operator configuration](#operator-configuration)
- [Site configuration](#site-configuration)
- [Choosing a game version](#choosing-a-game-version)
- [Releases](#releases)

## What you need

Your own copy of the game's data. None of it is in this repository or in the release packages.

- **The 0.0.28 client's data:** `gfx/`, `sfx/`, `mfx/`, `jbox/`, `data/`, `pub/`, `maps/`, `help/`, `config/`.
- **The 0.0.28 GameServer's folder:** `config/`, `maps/`, `pub/`, `quests/`, and an empty `logs/` (see "Run").
- **Optional, the arenas:** `pub/dta001.eaf`, the arena file Apollo's Data Studio writes. With it the server uses its
  arenas in place of the original's five built-in ones; without it, the built-in ones. A file it cannot use (a bad
  header, cut short, a map not in `maps/`, a tile outside its map) stops the start-up, naming the arena; the start-up
  log says which arenas are in use (`arenas: ...`). Each arena's fields: active (0 is off); spawn_time, the time
  between rounds in the original server's seconds, each 1.5625 real seconds at the default `tick_ms` (the original's
  60, roughly 94 real seconds; 0 means 60); min_players, how many fighters still inside hold the next round (the
  original's 4, and 2 in its rooms, maps 137 and 138); and its spawn tiles. The format: docs/server/ADAPTATIONS.md,
  A-ARENAS.
- **For 0.3.29K,** also the 0.3.29K release's folder ([Choosing a game version](#choosing-a-game-version)).

The release packages (below) need nothing else installed, for the server or the asset step. To build from source
instead, see the build documents above.

## Run

1. Start the server from the GameServer folder:

   ```
   mkdir data logs
   verity-dbtool init data/endless_db.sqlite
   cp <repo>/server/config/verity.example.ini config/verity.ini      # optional: every key has a default
   verity-server
   ```

   From a source build the programs are in `build/windows-clang-release/server/` (Linux:
   `build/linux-gcc-release/server/`); in a server package they are at its top. The server listens on server.ini's
   TCP port and on WebSocket port 8079. Type `status` or `shutdown` at its console. The folder needs a `logs/`
   folder (the original's boot and error logs): without it the server stops right after its settings lines, with
   exit code 3 and no message.

   Run it at normal or below-normal priority, not Idle. On a busy machine an Idle server's timer and packet reads
   fall seconds behind: measured on one core 70% loaded by a below-normal program, its answers to walks and attacks
   came up to 4.3 s late (median 61 ms, against 9 ms unloaded). Walks then fail on npcs the client has not seen move
   yet, so the player is shown where the server does not have them, and damage shows several swings late.

2. Serve the page. Serve the page's files (a web package's `site/`, or from a source build `index.html`, `verity-*`
   and `verity_client.*` in the build folder; not the rest of that folder, which holds CMake's files and the tests)
   as the site root, and the `assets/` folder at `assets/`, from any static HTTP server that answers Range requests.
   The server must serve every file `assets/verity/manifest.json` lists: the page stops loading at the first one it
   is refused (`verity-assets` lists no dotfiles, so a rule that denies those is fine).
   The page's `verity-version.json` and the assets' `verity/manifest-id.json` must be served uncached
   (`Cache-Control: no-cache`, or no caching header at all; never a long `max-age`): an open page reads them every
   few minutes to learn that the site was deployed again, and then suggests a reload. A deploy of either the page
   or the data changes them. `verity-assets` writes `manifest-id.json` with the manifest (also with
   `--manifest-only`); a data folder made before 1.3.1 has none, and its pages then notice only a new page build.
   Optional extras:
   - a server that sends `FILE.br` or `FILE.gz` for the matching `Accept-Encoding` saves most of the download;
   - a server that accepts `POST crash-log` receives the page's crash reports.

3. Open the page in a current Chrome, Microsoft Edge or Firefox, or Safari 27+ (iOS 27): the game needs WebAssembly
   JSPI (Chrome and Edge 137+, Firefox 153+). An older browser shows a message naming these instead of the game. The
   tests run on Chrome; `VERITY_BROWSER_ENGINE=firefox` runs an e2e session in Playwright's Firefox instead (`node
   node_modules/playwright-core/cli.js install firefox` in `tests/e2e/` once; not the throttles or `--host-map`).

## Play on a phone on the same network

```
build/bootstrap/bin/verity-clientdev build web --config Release --play-lan    # into build/client-web-release-play
```

The play build connects to a private or link-local IPv4 address (10/8, 172.16/12, 192.168/16, 169.254/16), so a
phone on the same network can play against a server bound to this machine's LAN address. Point setup.ini at that
address (`verity-assets --site-server 192.168.x.y:8079`) and serve the page on the same address.

## Run a private server for players

The operator release is the client a private server's site serves to its players. It is the web package's `site/`,
or from source:

```
build/bootstrap/bin/verity-clientdev build web --config Release --operator    # into build/client-web-release-operator
```

It differs from the other builds in one thing: its connection guard dials whatever host the site's `setup.ini` names,
a DNS name or an address, on any port, but never an official Endless Online server (endless-online.com and every
name under it, refused by every build). It keeps no test hooks. Everything else is configured, not built in:

1. **Where the server is.** `assets/config/setup.ini`, in the original's format: `Host=eo.example.org` and
   `Port=443` (or the server's own `ws_port`). The page reads `config/` fresh on every visit.
2. **How the page reaches it.** The scheme follows the page: an `https://` page dials `wss://`, an `http://` page
   dials `ws://` (a browser refuses `ws://` from an https page anyway, so there is no setting for it). A default
   port is left out of the URL (443 for wss, 80 for ws). The path is `server.path` in `verity-site.json` (below),
   `/` by default.
3. **TLS.** Serve the page over https, then either:
   - end TLS in a reverse proxy in front of both the page and the game (the usual setup). nginx:

     ```
     server {
         listen 443 ssl;
         server_name eo.example.org;
         ssl_certificate     /etc/letsencrypt/live/eo.example.org/fullchain.pem;
         ssl_certificate_key /etc/letsencrypt/live/eo.example.org/privkey.pem;
         root /srv/verity/client-web-release-operator;   # assets/ inside it, or an alias
         location /game {
             proxy_pass http://127.0.0.1:8079;
             proxy_http_version 1.1;
             proxy_set_header Upgrade $http_upgrade;
             proxy_set_header Connection "upgrade";
             proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
             proxy_read_timeout 1h;
         }
     }
     ```

     Caddy does the same with `reverse_proxy /game 127.0.0.1:8079` beside `file_server`, and gets the certificate
     itself. The server then has `ws_bind = 127.0.0.1`, `ws_path = /game` and `trusted_proxies = 127.0.0.1`
     ([docs/server/CONFIG.md](server/CONFIG.md), "Behind a proxy"); the site has `Host=eo.example.org`,
     `Port=443` and `"server": { "path": "/game" }`. Players open `https://eo.example.org/`, and the game connects
     to `wss://eo.example.org/game`.
   - or let the game server end TLS itself: `wss_enabled = on` with `cert_file` and `key_file` (PEM) on its
     WebSocket listener, and `Port=` that listener's port, path `/`. The page may then come from any https host.
4. **Check it.** `node tests/e2e/operator.mjs build/client-web-release-operator build/client-web-release` plays both
   setups on this machine: an https page under its own host name (mapped to 127.0.0.1 in the browser) entering the
   game over the server's own wss listener, and through a TLS proxy at `/game`.

## List the server on the SLN

The Server Link Network (https://apollo-games.com/SLN/sln.php/) is the community list of Endless Online servers. A
server joins it by checking in; nothing is listed until it does, and EO Verity never checks in unless told to.

1. Read the SLN's rules (https://apollo-games.com/SLN/sln.php/info): the name is the server's name alone, the site is
   a web site and not a client download, nothing is falsified, and bots must be marked.
2. Give the server a host name that resolves to it, and open its TCP port to the internet: the SLN checks each
   check-in by connecting to the game port, and lists the players it reads there. The browser's WebSocket listener
   is not enough; `[network] tcp_enabled` must be on.
3. Add an `[sln]` section to `config/verity.ini` ([docs/server/CONFIG.md](server/CONFIG.md), "[sln]"):

   ```
   [sln]
   enabled = on
   host = game.example.org
   name = Example Online
   site = https://example.org/
   clienturl = https://play.example.org/
   zone = Test
   ```

   `zone = Test` lists a server that is public but mostly for testing; leave it out for the Public zone.
4. If accounts on the server are played by programs (bots), mark them with `bot_accounts`, a regular expression the
   whole account name must match (`bot_accounts = vb[0-9]+`). The SLN then leaves their characters out of its player
   count; players in the game still see them.
5. Start the server. The log says `sln: on (...)`, then one line per reply: `sln: (200) check-in accepted` and
   `sln: next check-in in 600 s` when all is well. A `(4xx) configuration error` names the setting to fix (a 401 url
   drops the site from the next check-ins); `(500) SLN error: ...` usually means the host name does not resolve to
   the server's address; a `(300) warning` names a value the SLN changed (the name, the site or the period), which
   the server uses from the next check-in. Each check-in runs on a thread of its own, so a slow or dead SLN never
   holds the game.

The list shows the software as EO Verity and the version from the VERSION file. The SLN's software catalogue links
the software names it knows; ask the SLN's operator to add EO Verity if it is not linked yet.

## Operator configuration

- **Server.** `config/verity.ini` covers:
  - listeners, ports and bind addresses;
  - `wss://` with a certificate, and proxies;
  - MariaDB/MySQL instead of SQLite;
  - password hashing: read [Security](server/CONFIG.md#security) before a server goes public;
  - the seamless reconnect's window;
  - the SLN listing (`[sln]`, above).

  Every key has a default and can also come from the environment (`VERITY_NETWORK_WS_PORT=8080`,
  `VERITY_DB_PASSWORD=...`). See [docs/server/CONFIG.md](server/CONFIG.md), and
  [docs/server/DOCKER.md](server/DOCKER.md) for Docker.
- **Client.** The site serves `assets/config/setup.ini`. Its `Host=` and `Port=` name the server's WebSocket
  listener; the page opens it as `ws://HOST:PORT/PATH`, or `wss://` when the page itself is https, with the path from
  `verity-site.json` (`/` by default, matching the server's `ws_path`). The page fetches `config/` fresh on every
  visit and replaces the browser's kept copy with it, so any change reaches every player at their next load. Every
  other key is the original's (`Fullscreen=`, `Skipintro=`, ...): [docs/client/SETUP_INI.md](client/SETUP_INI.md)
  lists them all, how a line is read, and what the player switches in game.
- **Connection guard.** Every build checks the host first: a DNS name or an address, nothing that could change the
  URL. Development and test builds connect only to this machine (loopback); the play build also to a private LAN
  address; the operator release to any host on any port. No build dials an official server (endless-online.com and
  every name under it), and the development and test builds never dial port 8078.
- **Page options.** `?prefetch=0` turns off the idle download of sounds and music.

## Site configuration

`verity-site.json`, next to `index.html`, holds what the site decides about the page around the game. The game's
`setup.ini` keeps the original's format. The page fetches the file fresh on every visit, so a change applies at the
next load.

```json
{ "drawing": { "default": "modern", "playerChoice": true }, "server": { "path": "/" } }
```

- `drawing.default`: the drawing rate players start with, `"modern"` (smooth walking and scrolling) or `"classic"`
  (the original's, about 8 pictures a second).
- `drawing.playerChoice`: `true` lets players switch from the gear menu; their own choice, kept in their browser,
  wins over the default. `false` hides the item and draws everyone at the default, whatever they chose before.
- `server.path`: the path of the game server's WebSocket after `setup.ini`'s host and port: `"/"` for a server
  reached directly, or the path a reverse proxy forwards (`"/game"`), which is also the server's `ws_path`. It is `/`
  followed by letters, digits, `-`, `.`, `_`, `~` and `%XX`, with single slashes. The scheme is not a setting: it
  follows the page (https: `wss://`).
- `fixes`: the clients' opt-in fixes, each `true` or `false`, all `false` when left out (the original's behaviour,
  its faults included). All but `systemTabWrap`, `warpClosesQuestDialog`, `actionTimerCountsDate` and
  `mapNameFull` are the 0.3.29K client's; the 0.0.28 client ignores them. The extended preset (below) turns them
  all on.
  - `npcBalloonQueue`: an npc that speaks while its balloon shows no longer ends in a fault (our 0.3.29L build).
  - `spellPopupGuard`: a discover spell at an npc missing from the npc file shows no popup instead of a fault (0.3.29L).
  - `discoverSpellTarget`: discover spells take a target and show the npc's weakness (0.3.29L).
  - `fkeySpellFallback`: F1 to F8 with an empty hotkey cast the spell in that column of the spell panel, Shift with
    F1 to F8 the second row (0.3.29M).
  - `spellIconUntilCast`: the armed-spell icon on the map stays until the spell is cast or dropped (a player's
    suggestion).
  - `systemTabWrap`: the chat's system tab wraps a line too long for the panel (the admin's server stats, for one)
    as the other tabs do, instead of running it under the scrollbar and off the panel (a player's report). Both
    clients.
  - `warpClosesQuestDialog`: a quest dialog open when a warp is accepted closes, as the shop and bank do, so a
    later click on its link no longer drops the connection (the server's idle warp beside a quest npc). Both
    clients.
  - `actionTimerCountsDate`: the client's action timer counts the date, so a page left open overnight can walk
    the next day; the original refused every step, swing and spell until the clock passed the last one's time of
    day. Both clients. The server's own timer is `[game] action_timer_counts_date`.
  - `mapNameFull`: a map's name is read from all 24 bytes of its file's name field, so a name of 17 to 24
    characters (as the community's map editors write) shows whole in "You entered" and the 0.0.28 memo's
    location; the original cut it to 16 characters (0.0.28) or 23 (0.3.29K). Both clients.

  What each does with the setting off and on is in [client/ADAPTATIONS.md](client/ADAPTATIONS.md#the-0329k-tree)
  (A030-A034, A042-A044).

The shipped file is the one above. A missing file, one that is not JSON, or a value of the wrong type keeps the
shipped value for what it got wrong and warns in the browser's console; the page always starts.
`node tests/e2e/site.mjs <build dir>` checks four cases: a classic default, a locked choice, a player's own choice
kept over the shipped default, and a missing file.

## Choosing a game version

A server and its site serve the original 0.0.28 client (the default, everything as in 1.0.0) or the 0.3.29K client,
the last 0.3 build. One page serves one client; a server can serve both (below). What differs for the 0.3 client,
and why, is in the two ADAPTATIONS files ([server](server/ADAPTATIONS.md), [client](client/ADAPTATIONS.md)).

### The presets

`presets/<version>/` holds each version's settings as drop-in files (in the release packages: the web package's
`presets/` for the site's two, the server packages' `presets/` for the server's). There are three:
`presets/0.0.28`, `presets/0.3.29k` (the base 0.3.29K settings, pinned as 1.1.0 shipped them) and, from 1.2.0,
`presets/0.3.29k-extended`: the base 0.3.29K settings with the client's fixes on (`fixes`, above) and the server's
`[v03] show_others_tp = on` ([CONFIG.md](server/CONFIG.md#v03)), which shows other players' TP drains and
recoveries, `[server] view_edge_updates = on` ([CONFIG.md](server/CONFIG.md#server)), so a player or an npc that
leaves the view is not left drawn at its edge, `[game] count_levelup_kills = on`
([CONFIG.md](server/CONFIG.md#game)), so the kill that levels a player up counts toward a quest's kill step, and
`[game] drop_stale_trades = on`, so a trade agree, add or remove that arrives after the trade is over closes the
trade window, not the connection, `[game] action_timer_counts_date = on`, so a player idle since the day before
can walk at once, and `[game] guild_create_all_members = on`, so a new guild takes in every player who agreed to
it.
Its steps are 0.3.29K's below, with its files in place of `presets/0.3.29k`'s.

| File | Goes | What it sets |
| --- | --- | --- |
| `verity.ini.fragment` | its lines into the server's `config/verity.ini`, in place of any `[game] clients` line (and `[v03]` section) there | `[game] clients`, `[security] password_hash = argon2id` ([Security](server/CONFIG.md#security)), and for 0.3.29K the `[v03]` keys |
| `verity-site.json` | beside `index.html`, as the site's file | `client.version` (which client the page loads), the shipped drawing and path settings, and for the extended preset `fixes` |
| `setup.ini` | the site's `config/setup.ini` in its assets folder, then its `Host=` and `Port=` set to your server | the client's own settings at that client's defaults |

`verity.ini` also holds the database, network and security settings, so the server's preset is a fragment to add,
not a file to replace. The 0.0.28 preset is 1.0.0's shipped settings: applying it changes nothing.

### 0.3.29K: the steps

From the release packages (`eo-verity-<version>-server-*`, `-web.zip`, `-tools-*`; [Releases](#releases)).
Each step's source-build form follows it.

1. **Server.** The same GameServer folder (the 0.0.28 one, with `logs/`: "Run") and the same programs. Put the lines
   of the server package's `presets/0.3.29k/verity.ini.fragment` into `config/verity.ini` (as the table above says)
   and start the server; its start-up log says `clients: 0.3.29`.
2. **Assets.** No 0.3 release shipped the graphics libraries: they updated the player's 0.0.28 ones. So the asset
   step takes both folders, and does the release's update itself (it never runs a program of the release). In the
   unpacked tools package:

   ```
   verity-assets --version 0.3.29k --from <0.0.28 client folder> --update <0.3.29K release folder> \
     --out <site>/assets-0.3.29k
   ```

   `--from` is the same 0.0.28 client data as for 0.0.28; `--update` is the 0.3.29K release's folder (the one
   holding its `gfx/`, `gfx-update/`, `data/` and `sfx/`; `VERITY_GAME_DATA_03` can name it instead). The output
   has 0.3.29K's start-up packs (`startup-assets-0.3.29k.json`). From the repository the program is
   `build/<preset>/client/tools/assets/verity-assets`, run from the repository's root, and `--out` defaults to
   `assets-0.3.29k/`.
3. **The client's settings.** Copy the web package's `presets/0.3.29k/setup.ini` over
   `<site>/assets-0.3.29k/config/setup.ini`, set its `Host=` and `Port=` lines to your server's WebSocket listener
   (as for 0.0.28: [Operator configuration](#operator-configuration)), then run
   `verity-assets --version 0.3.29k --out <site>/assets-0.3.29k --manifest-only` so the `.br` and `.gz` copies
   beside it are written again (a server that sends those would otherwise send the old file). A full asset run
   copies the 0.0.28 `setup.ini` back, so repeat this step after one. 0.3.29K also reads a 0.0.28 `setup.ini`; its
   own keys then keep their defaults.
4. **The page.** The web package's `site-0.3.29k/` is the 0.3.29K page: `verity_client-0.3.29k.js` and `.wasm`,
   and a `verity-site.json` that loads that client (`"client": { "version": "0.3.29k" }`), beside the same page
   files as `site/`. Use it as `<site>`: serve it as the site root, with `assets-0.3.29k/` inside it (the 0.3.29K
   page reads its data from there, and keeps it in its own browser cache, `verity-assets-0.3.29k`, apart from a
   0.0.28 page's). From the repository, `build/bootstrap/bin/verity-clientdev build web --config Release --operator
   --client 0.3.29k` builds the same page into `build/client-web-release-operator-0.3.29k/` (without `--operator`, the
   development build: loopback servers only, with test hooks).

### `[game] clients`

| Value | Who gets in | Who is turned away |
| --- | --- | --- |
| `0.0.28` (the default) | the 0.0.28 client, through the original's version check, exactly as 1.0.0 | a 0.3 client: "Incompatible server protocol" |
| `0.3.29` | the 0.3.29K client | a 0.0.28 client or an older 0.3 one is told to get 0.3.29; any other gets "Incompatible server protocol" |
| `0.0.28, 0.3.29` | both at once: each connection's version is read from its first packet, and it gets that client's behaviour | an older 0.3 client is told to get 0.3.29; any other goes through the original's version check |

**An imported world on the site.** The server sends a client any pub part or map it lacks or has different, so a
world the site does not carry is downloaded by every new browser from the game server. The world import writes the
new folder's client pubs and maps again under `client-overlay/`; build the site's assets with it laid over the
client's data, then check the two match byte for byte:

```
verity-assets --from CLIENT_DIR --out ASSETS_DIR --overlay NEW_DIR/client-overlay [--site-server HOST:PORT]
verity-worldtool verify --server NEW_DIR --site ASSETS_DIR
```

A pub kind the overlay has keeps only the overlay's parts on the site, and `maps/` keeps only the overlay's maps.
Without `--map-index`, the map index is made from the overlay's maps. Run both again whenever the server's pubs or maps
change.

**A mixed server's pub files.** One world folder serves both clients, so its `pub/` files must be ones the 0.0.28
client reads: every part but the last holds 900 records (250 for classes), as the 0.0.28 Pub Studio saves them. The
0.3 Pub Studio writes parts of any size, which the 0.0.28 client misreads. A mixed server checks this at start-up and
names the file and its record counts instead of starting. A 0.0.28-only or 0.3-only server does not check.

The `[v03]` keys (the 0.3.29K client's timings) are listed in [docs/server/CONFIG.md](server/CONFIG.md), "[v03]",
with every other key.

### For players: 0.3.29K's password rule

The 0.3.29K client checks a new account's password itself (and a changed one), and sends nothing until it passes:

- at least 6 characters, and at least 3 different ones;
- an upper-case letter (A-Z) and a lower-case letter;
- a digit, or one of `! _ + - * ^ @ &`.

`Secret12` passes; `secret12` (no capital) and `Secret` (no digit) do not. Accounts made with the 0.0.28 client on
a mixed server keep their passwords: the rule is the client's, at creation and change, not the server's at login.

## Releases

The version is the `VERSION` file, its one source: the CMake projects read it, `verity-server` and `verity-dbtool`
print it (`--version`, and the server at start-up), and the page's `verity-version.json` carries it. What changed in
each version, for operators, is in [CHANGELOG.md](../CHANGELOG.md).

```
build/windows-tools/tools/release/verity-release   # from the repository's root, into out/release/
```

(the `windows-tools` preset builds it) builds and packs what an operator downloads:

- `eo-verity-<version>-server-windows-x64.zip`;
- `eo-verity-<version>-server-linux-x64.tar.gz` (built in Docker, `server/docker/Dockerfile` stage `release-bin`;
  `--no-linux` without Docker);
- `eo-verity-<version>-web.zip` (the operator release: `site/` the 0.0.28 page, `site-0.3.29k/` the 0.3.29K one);
- `eo-verity-<version>-tools-windows-x64.zip` and `eo-verity-<version>-tools-linux-x64.tar.gz` (the asset step and
  the world tool, built for each system, below);
- from 1.3.0, `eo-verity-<version>-lxc-amd64.tar.xz` and `eo-verity-<version>-lxc-incus-metadata.tar.xz`, the LXC
  container template for Proxmox VE and Incus (built in Docker, `server/lxc/Dockerfile`, from the Linux package's
  programs; `verity-release lxc` makes it alone; [docs/server/LXC.md](server/LXC.md));
- from 1.3.0, the desktop clients `eo-verity-<version>-client-windows-x86.zip` and
  `eo-verity-<version>-client-linux-x86.tar.gz` (both game versions; Linux's built in Docker, `client/docker`);
- `SHA256SUMS`.

On macOS, `verity-release --macos` makes the macOS packages, for Apple Silicon: `server-macos-arm64.tar.gz`,
`tools-macos-arm64.tar.gz` and the desktop clients' `client-macos-arm64.tar.gz`, into `out/release-macos/`. The release
workflow (`.github/workflows/release-macos.yml`) builds them on GitHub's macOS runner and signs and notarizes their
programs.

Each holds a `QUICKSTART.md` (from `tools/release/`), the changelog, the example configs, and the licence and notice
files at the repository's root; from 1.3.0 the server and tools packages also hold the migration guide,
`MIGRATING_FROM_EOSERV.md`. A package holds only the files on its allow-list and nothing on the deny-list (game data,
fonts, sound banks, the TDx library, databases, keys, debug files, and any font face but the ones the run drew from the
free fonts); either stops the packing. Each carries `MANIFEST.txt` (every file's SHA-256), and the archives are
reproducible. `--verify PACKAGE...` checks finished packages; its tests (`tools/release/tests`, in the server gate)
pack stand-in packages, unpack them again and check them. `AGENTS.md`, `CLAUDE.md`, `verity-doctor` and `verity-test`
(tools/doctor, tools/test) are for working on the repository, so no package holds them (the allow-lists leave them out
on purpose).

The tools packages are the asset step for operators, one per system, from the same builds as the server packages
(the Windows build, and the Docker build's stage `release-bin`): `verity-assets` with `verity-soundfont`,
`startup-assets.json` and a `fonts/` folder, and `verity-egfpatch` with `startup-assets-0.3.29k.json` for the 0.3.29K
client (`--out` names the site's `assets/`, `--site-server HOST:PORT` its server). They also hold the world tool,
`verity-worldtool`, which both server packages carry too: it moves an EOSERV, etheos or REOSERV world into a new
0.0.28 GameServer folder, its quests translated into the original's language where its engine can run them (the rest
copied to `quests-source/`, each reason in the report), and checks a server folder as the original reads it
(`verity-worldtool verify --server DIR`); docs/server/EOSERV_IMPORT.md is its design.
[docs/MIGRATING_FROM_EOSERV.md](MIGRATING_FROM_EOSERV.md) walks through a whole move from EOSERV, etheos or REOSERV,
step by step. A program that is not built, or has no CMake target, stops the release with its name.
Its fonts are the client's two faces drawn from freely licensed fonts (`verity-release fonts`,
`tools/release/Fonts.cpp`: Wine's MS Sans Serif replacement and Liberation Sans, from pinned Debian packages, through
the same GDI path, Liberation set in Arial's cells), with their licences; no original font ships. From the
repository, without `--fonts`, `verity-assets` still draws the machine's own MS Sans Serif and Arial.
`verity-release font-compare ORIGINAL OTHER [--png FILE] [--json FILE]` measures the difference
([docs/client/ADAPTATIONS.md](client/ADAPTATIONS.md), "The release's fonts").
