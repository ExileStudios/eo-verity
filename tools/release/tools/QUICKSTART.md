# EO Verity asset tools: quick start

These tools turn your own copy of the 0.0.28 client's data into the `assets/` folder your site serves beside the web
package's page. There are two packages of them, one per system:
`eo-verity-VERSION-tools-windows-x64.zip` and `eo-verity-VERSION-tools-linux-x64.tar.gz`. Each holds the same
programs built for its system. Below, `verity-assets` is `verity-assets.exe` on Windows and `./verity-assets` on
Linux.

## Requirements

- **Windows:** Windows 10 or later, x64, with the Microsoft Visual C++ Redistributable for Visual Studio 2015-2022
  (x64) installed, as for the server.
- **Linux:** x64; the tools need nothing else installed.

## What is here

- `verity-assets`, with `verity-soundfont` (the music bank) and `startup-assets.json`: the asset step.
- `fonts/`: the client's two faces, MS Sans Serif and Arial, drawn from freely licensed fonts (Wine's MS Sans Serif
  replacement, LGPL 2.1 or later, and Liberation Sans, SIL Open Font License 1.1; `fonts/README.txt`, which says what
  was changed, and the licence files beside it; `fonts/source/` holds the MS Sans Serif face's source and the
  programs that drew it). The original fonts may not be redistributed, so the page draws its text with these. The
  text keeps the original's layout: every line has the original's height and baseline, and every character the
  original's width (but for a few accented capitals and ì-ï, ý, ÿ at the smallest Arial, one pixel each); the
  letter shapes differ a little.

## Make the assets

```
verity-assets --from <0.0.28 client folder> --out <site>/assets --site-server eo.example.org:443
```

- `--from`: the folder holding the client's `gfx/`, `sfx/`, `mfx/`, `jbox/`, `data/`, `pub/`, `maps/`, `help/`,
  `screen/` and `config/`. The files are copied unchanged.
- `--out`: the `assets/` folder beside the web package's `index.html` (`site/assets`).
- `--site-server HOST:PORT`: writes your server's address into `config/setup.ini` (only its `Host=` and `Port=`
  lines): the public host name, and 443 behind an https proxy or the server's own WebSocket port (8079 by default).
- `--map-index <GameServer folder>/maps` (optional): lets the page fetch the graphics of the maps a player can warp
  to before the warp.

The music bank (GeneralUser GS, its own free licence: `LICENSE-GeneralUser-GS.txt`, written beside it) is
downloaded once, pinned by its SHA-256; a failed download is tried again three times. Without a working connection to
GitHub, download `GeneralUser-GS.sf2` yourself from the address the step prints (any browser) and pass it with
`--music-bank FILE`; it is checked by the same SHA-256, and the step then needs no network at all.

Run the step again when your data changes; `--manifest-only` rewrites only the manifest and the compressed copies.

On Windows with the source repository, the asset step can draw the fonts from the machine's own MS Sans Serif and
Arial instead (the original's exact pixels); those files are then yours to serve, not ours to ship.
