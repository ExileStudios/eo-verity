# EO Verity web client: quick start

This package holds the page your site serves to players: the 0.0.28 client in the browser. It holds no game data:
that comes from your own copy of the 0.0.28 client, prepared once into an `assets/` folder by the asset tools.

## What is here

- `site/`: the page. Serve this folder as your site's root (or any folder of it).
- `examples/setup.ini`: the client's `config/setup.ini` with `Host=` and `Port=` to fill in.
- `site/verity-site.json`: the page's own settings (below).
- `site-0.3.29k/`: the same page with the 0.3.29K client instead (below). A page serves one client: serve one of
  the two folders, or each from its own address.
- `presets/`: each client's `setup.ini` and `verity-site.json` at that client's defaults.

## The 0.3.29K client

`site-0.3.29k/` is set up as `site/` is, with two differences. Its data goes in `assets-0.3.29k/` beside its
`index.html`, made by the tools package from both your 0.0.28 client and the 0.3.29K release (its QUICKSTART.md,
"The 0.3.29K client"), with `presets/0.3.29k/setup.ini` as its `config/setup.ini`. And its game server must serve
0.3.29K clients: `[game] clients = 0.3.29` (or `0.0.28, 0.3.29`), from the server package's
`presets/0.3.29k/verity.ini.fragment`. Its `verity-site.json` already names its client (`"client": { "version":
"0.3.29k" }`); keep that line when you change the rest.

## Set up

1. **Game data.** Players' browsers download the 0.0.28 client's data from `assets/` beside `index.html`. Make that
   folder from your copy of the client with the asset tools package for your system
   (`eo-verity-<version>-tools-windows-x64.zip` or `-tools-linux-x64.tar.gz`; its QUICKSTART.md has the details):

   ```
   verity-assets --from <0.0.28 client folder> --out site/assets --site-server eo.example.org:443
   ```

2. **Where the server is.** `--site-server` above writes your server's public host name and port into
   `site/assets/config/setup.ini` (or edit its two lines by hand; `examples/setup.ini` shows them):
   `Host=eo.example.org`, and `Port=443` behind an https proxy, or the server's own WebSocket port (`ws_port`, 8079
   by default). The page reads it fresh on every visit.
3. **https.** Serve the page over https; the game then connects with `wss://`. Either end TLS in a reverse proxy that
   serves the page and forwards a path (for example `/game`) to the server's WebSocket port, or turn on the server's
   own `wss_enabled`. With a proxy path, set it in `verity-site.json` as `"server": { "path": "/game" }`, and as
   `ws_path` on the server.
4. **The web server.** Any static server works. It must answer HTTP Range requests (all common ones do). Sending
   `FILE.br` or `FILE.gz` for the matching `Accept-Encoding` saves most of the download. A server that accepts
   `POST crash-log` receives the page's crash reports.

## verity-site.json

```json
{ "drawing": { "default": "modern", "playerChoice": true }, "server": { "path": "/" } }
```

- `drawing.default`: `"modern"` (smooth walking and scrolling) or `"classic"` (the original's drawing rate).
- `drawing.playerChoice`: `true` lets players switch in the gear menu; `false` draws everyone at the default.
- `server.path`: the WebSocket path after `setup.ini`'s host and port; `/` for a server reached directly.

## Browsers

The game needs WebAssembly JavaScript Promise Integration: Chrome and Edge 137 or later and Firefox 153 or later
(all tested), and Safari 27 or later (iOS and iPadOS 27; from Apple's release notes, not tested). An older browser
shows a message naming these instead of the game.

## Version

`site/verity-version.json` names this build and its version; the page also writes the version to the browser's
console. Read `CHANGELOG.md` before upgrading, and replace every file in `site/` except `assets/` and your
`verity-site.json`.
