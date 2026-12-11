# setup.ini

`config/setup.ini` is the 0.0.28 client's settings file, kept in the original's format and read by the original's
code (`Config::LoadSettings`, `client/game/Configuration.cpp`). The site serves it as `assets/config/setup.ini`; the
asset step copies the one from your 0.0.28 client, and `tools/release/web/setup.ini` is a commented example.

## Who owns it

**The site owns the whole file.** The game reads it once, when it starts, and never writes it (the original's own
comment: "every time you launch the game it will be set up with these instructions"). The page fetches it fresh on
every visit and replaces the copy the browser kept from an earlier visit with it, every line
(`client/web/verity-loader.js`, `SITE_FILES`). So a change an operator makes reaches every player at their next load,
whatever the change.

**The player owns what they switch in game.** The settings start from setup.ini, and the ones the player changes
in game are kept by the browser and win over the site's lines for the same keys (below, "What the browser keeps").
The page's own choices are the player's and are kept: the drawing rate (`verity-draw-rate` in the browser's
storage; verity-site.json decides whether they may choose) and the theme (`verity-theme`). On 0.3.29K a theme is the
setup.ini line `ThemeFile=` (the original's configuration tool wrote it): a player who chose one gets it added with
the kept lines below, `ThemeFile=NAME000.ini` for one of the site's `gfx/themes/` and `ThemeFile=default` for the
game's own interface; a player who never chose one reads the site's line, if any. The other files the game writes in `config/`, `friends.ini` and
`ignore.ini`, are the player's and are kept across visits.

## What the browser keeps

A downloadable client reads its settings from the setup.ini on the player's own disk; neither original writes it, so
an in-game switch there lasts until the game closes, and a setting a player wants every time goes in the file. On the
page the file is the site's, so the browser keeps the player's part of it: each setting the player changes in game is
kept in the browser's storage (localStorage `verity-game-settings-v1`, per client version) as the setup.ini line
that sets it. At every load the site's setup.ini is taken whole, its lines for the kept keys are taken out, and the
kept lines are added at its end, under a `# Kept by this browser` comment; the game then reads them with its own
parser before anything plays, so music a player turned off never starts. A setting the player never changed follows
the site's file, and a browser that kept nothing reads the site's file byte for byte.

| Client | Kept keys |
|---|---|
| 0.0.28 | `Sound`, `Music` (on, off), `Keyboard`, `Language` (0-3), `HearWhisper`, `ShowBaloons`, `ShowShadows`, `Filter`, `FilterAll`, `LogChat`, `Interaction`: the settings panel |
| 0.3.29K | the same, with `Sound` and `Music` as volumes (0 to 100; the panel steps 100, 0, 50); and the window menu's `StatusWidget` (0-3), `MinimapMode` (0-2), `MinimapIcons`, `MinimapGrid`, `AutoDropGamebarsDamage`, `AutoDropGamebarsRecover`, `AutoDropGamebarsExp`, `ElementalIcons`, `ExtendedTooltip`, `ShowBaloonName`, `ShowGridCursor`, `WasdKeys`, `AlwaysGhost` |

Nothing else is kept: no server address, account name or password. A value the game cannot hold, a key not in the
table, or storage that is missing, corrupt, turned off or full is ignored without a message, and the site's file
applies. Clearing the site's data in the browser forgets them.

## How a line is read

As the original reads it, so any of these spellings work:

- One `KEY=VALUE` a line; lines end at a line feed, and carriage returns are dropped.
- Every space is taken out of the line and the line is upper-cased (ASCII), so ` host = eo.example.org` is
  `HOST=EO.EXAMPLE.ORG`. Host names are not case-sensitive, so that is the same server.
- The key is what comes before the first `=`; a line whose key is not one below is ignored, so `#` comments, blank
  lines and `[SECTION]` headers do nothing. When a key appears twice, the last line wins.
- On/off keys keep only the letters O, N and F of the value: `on`, `ON` and `o n` are on. A key reads its "other"
  value only when the result is exactly that word (a key that defaults to on is turned off only by `OFF`, and the
  other way round); anything else leaves the default.
- `Language` and `Keyboard` are a number from 0 to 3; anything else is 0.

## The keys

"Default" is the value when the key is missing; "shipped" is the 0.0.28 client's file, which the asset step copies.

| Key | Values | Default | Shipped | Meaning | In the browser |
|---|---|---|---|---|---|
| `Host` | host name or IPv4/IPv6 address | (none) | `game2.endless-online.com` | The game server. | The WebSocket's host; the page's connection guard decides which hosts a build may dial (docs/OPERATING.md, "Connection guard"). |
| `Port` | 1 to 65535 | (none) | `8078` | The game server's port. | The WebSocket's port (the server's `ws_port`, or 443 behind an https proxy); 8078 is refused by every build. |
| `Fullscreen` | on, off | on | off | Full screen (640 x 480 x 16, a flipping chain) or a window. | off: the window's client area is shown; on: the full-screen picture is shown whole (docs/client/ARCHITECTURE.md, "Window"). |
| `Sizeable` | on, off | on | off | The window can be resized. | The window frame is not drawn: no visible effect. |
| `StayOnTop` | on, off | off | off | The window stays above others. | No visible effect. |
| `Pageflipping` | on, off | on | on | Full screen: flip the back buffer instead of copying. | As the original, in full screen. |
| `BlockTransfer` | on, off | off | off | Draw with plain copies instead of the faster DirectDraw paths ("only enable if you see weird graphics"). | As the original. |
| `StaticSprites` | on, off | off | on | Keep character and npc graphics loaded. | As the original (memory, not disk). |
| `StaticObjects` | on, off | off | on | Keep map object graphics loaded. | As the original. |
| `StaticTiles` | on, off | off | on | Keep map tile graphics loaded. | As the original. |
| `Music` | on, off | on | off | Music. Switchable in game. | The music plays only after the bank arrives (docs/client/ADAPTATIONS.md, DirectMusic). |
| `Sound` | on, off | on | on | Sound effects. Switchable in game. | As the original. |
| `ShowBaloons` | on, off | on | on | Speech balloons over characters (the original's spelling). Switchable in game. | As the original. |
| `ShowShadows` | on, off | on | on | Shadows. Switchable in game. | As the original. |
| `Filter` | on, off | on | off | The word filter. Switchable in game. | As the original. |
| `FilterAll` | on, off | off | off | The strict filter: a chat line with a filtered word is not shown. Switchable in game. | As the original. |
| `LogChat` | on, off | off | off | Write the chat to a file. Switchable in game. | The file is in the page's memory and is gone when the page closes. |
| `LogFile` | a file name | `chatlog.txt` | `CHATLOG.TXT` | The chat log's file. | As above. |
| `HearWhisper` | on, off | on | on | Private messages are received. Switchable in game. | As the original. |
| `Interaction` | on, off | on | on | Requests from players (trade, party...) are received. Switchable in game. | As the original. |
| `Language` | 0 English, 1 Dutch, 2 Swedish, 3 Portuguese | 0 | 0 | The game's messages. Switchable in game. | As the original. |
| `Keyboard` | 0 English, 1 Dutch, 2 Swedish, 3 AZERTY | 0 | 0 | The keyboard layout. Switchable in game. | As the original. |
| `Skipintro` | on, off | off | on | Skip the intro. | As the original. |
| `Skipsoftpad` | on, off | off | on | Type the password instead of using the on-screen pad. | As the original. |
