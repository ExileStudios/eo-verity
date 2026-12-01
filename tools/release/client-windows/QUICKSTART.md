# EO Verity desktop client for Windows: quick start

This package holds the Endless Online 0.0.28 and 0.3.29K clients as Windows programs. They are **32-bit programs**,
as the originals were; they run on 64-bit Windows 10 and 11, and need nothing installed: each carries the C and C++
runtime it uses. The package holds no game data: that comes from your own copy of the game, prepared once into a data
folder beside the programs.

The desktop client is for Windows, Linux and macOS, each in its own package (for a Mac with Apple Silicon:
`eo-verity-<version>-client-macos-arm64.tar.gz`). On any other system, play in the browser at the server's site.

## What is here

- `verity_client.exe`: the 0.0.28 client. It reads its data from `data-0.0.28\` beside it.
- `verity_client-0.3.29k.exe`: the 0.3.29K client. It reads its data from `data-0.3.29k\` beside it.
- `examples/setup.ini`: the client's `config\setup.ini`, with `Host=` and `Port=` to fill in.
- `presets/`: each client's `setup.ini` at that client's defaults.

## Make the data folder

You need the asset tools package for Windows (`eo-verity-<version>-tools-windows-x64.zip`; the tools, unlike the
client, need the Visual C++ Redistributable: see the section "Requirements" in the tools package's QUICKSTART.md)
and your own copy of the 0.0.28 client (the folder with its `gfx\`, `sfx\`, `mfx\`, `jbox\`, `data\`, `pub\`,
`maps\`, `help\`, `screen\` and `config\`). From the tools package's folder:

```
verity-assets.exe --from <0.0.28 client folder> --out <this folder>\data-0.0.28
```

The step copies the game's files unchanged. It also adds the client's two fonts, drawn from freely licensed fonts, and
the music bank (GeneralUser GS, downloaded once; the tools package's QUICKSTART.md has `--music-bank` for a machine
without a connection). When Windows' own `gm.dls` is there, the client plays its music with that instead, as the
original did. The web files the step also writes (`verity\`'s packs and the `.br` and `.gz` copies) are not used here.

For the 0.3.29K client, the step takes both your 0.0.28 client and the 0.3.29K release (the section
"The 0.3.29K client" in the tools package's QUICKSTART.md):

```
verity-assets.exe --version 0.3.29k --from <0.0.28 client folder> --update <0.3.29K release folder> ^
  --out <this folder>\data-0.3.29k
```

Then copy `presets\0.3.29k\setup.ini` over `data-0.3.29k\config\setup.ini`.

A data folder somewhere else works too: give it on the command line (`verity_client.exe D:\eo\data-0.0.28`).

## Point it at a server

The data step writes the server into the data folder's `config\setup.ini` when you add `--site-server` with the
server's host and game port to its command:

```
verity-assets.exe --from <0.0.28 client folder> --out <this folder>\data-0.0.28 --site-server eo.example.org:8078
```

Or edit the two lines yourself (`examples/setup.ini` shows them); for the 0.3.29K client, do it after copying the
preset, which has its own:

```
[CONNECTION]
Host=eo.example.org
Port=8078
```

`Host=` is the server's host name or address and `Port=` its game port (TCP; verity-server's `tcp_port`, 8078 by
default). The client dials the host and port you write there, on any port. It never dials the official Endless
Online servers: `endless-online.com` and every name under it are refused (by the client and by `--site-server`), so
the setup.ini your copy of the game shipped with (`game2.endless-online.com`) must be changed before you can play.

## Play

Start `verity_client.exe` (or `verity_client-0.3.29k.exe`). The window opens at the largest whole-number size of the
original's 640 x 480 that fits the screen, and can be resized; the picture stays sharp at every size. The client
writes its settings (`verity-registry.txt`), the friend and ignore lists and the chat log into the data folder, as
the original wrote them into its own folder.

## Version

`VERSION` names this build. Read `CHANGELOG.md` before upgrading, and replace both programs; keep the data folders.
