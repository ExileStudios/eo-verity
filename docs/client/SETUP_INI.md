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

**The player owns what they switch in game.** The settings panel's switches (sound, music, speech balloons, shadows,
keyboard, word filter, language, chat log, private messages, requests) start from setup.ini and last for the
session, as in 0.0.28, where they were never saved either. The page's own choice, the drawing rate
(`verity-draw-rate` in the browser's storage), is the player's and is kept (verity-site.json decides whether they
may choose). The other files the game writes in `config/`, `friends.ini` and `ignore.ini`, are the player's and are
kept across visits.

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
