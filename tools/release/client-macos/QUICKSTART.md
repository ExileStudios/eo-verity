# EO Verity desktop client for macOS: quick start

This package holds the Endless Online 0.0.28 and 0.3.29K clients as macOS programs for **Apple Silicon** (M1 and
later), 64-bit, for macOS 13.3 or later. They are signed with a Developer ID and notarized by Apple. On an Intel Mac,
play in the browser at the server's site. The package holds no game data: that comes from your own copy of the game,
prepared once into a data folder beside the programs.

## What is here

- `verity_client`: the 0.0.28 client. It reads its data from `data-0.0.28/` beside it.
- `verity_client-0.3.29k`: the 0.3.29K client. It reads its data from `data-0.3.29k/` beside it.
- `examples/setup.ini`: the client's `config/setup.ini`, with `Host=` and `Port=` to fill in.
- `presets/`: each client's `setup.ini` at that client's defaults.

The programs carry everything they need inside them (SDL and the game's code); macOS needs nothing installed.

## Unpack it

Open Terminal, go to the folder you downloaded the package to, and unpack it there:

```
VERSION=1.3.2
cd ~/Downloads
tar -xzf eo-verity-$VERSION-client-macos-arm64.tar.gz
cd eo-verity-$VERSION-client-macos-arm64
```

Double-clicking the package in Finder unpacks it too. Move the folder wherever you like to keep the game; the data
folders go inside it.

The programs are plain programs, not `.app` bundles, so that their data folders can sit beside them: an app's bundle
is sealed by its signature, and macOS runs a downloaded app from a temporary read-only copy until it is moved.

## Make the data folder

You need the asset tools package for macOS (`eo-verity-<version>-tools-macos-arm64.tar.gz`) and your own copy of the
0.0.28 client (the folder with its `gfx/`, `sfx/`, `mfx/`, `jbox/`, `data/`, `pub/`, `maps/`, `help/`, `screen/` and
`config/`). From the tools package's folder:

```
./verity-assets --from <0.0.28 client folder> --out <this folder>/data-0.0.28
```

The step copies the game's files unchanged; their names may be in any case. It also adds the client's two fonts,
drawn from freely licensed fonts, and the music bank (GeneralUser GS, downloaded once; the tools package's
QUICKSTART.md has `--music-bank` for a machine without a connection). The web files the step also writes
(`verity/`'s packs and the `.br` and `.gz` copies) are not used here.

For the 0.3.29K client, the step takes both your 0.0.28 client and the 0.3.29K release (the section
"The 0.3.29K client" in the tools package's QUICKSTART.md):

```
./verity-assets --version 0.3.29k --from <0.0.28 client folder> --update <0.3.29K release folder> \
  --out <this folder>/data-0.3.29k
```

Then copy `presets/0.3.29k/setup.ini` over `data-0.3.29k/config/setup.ini`.

A data folder somewhere else works too: give it on the command line (`./verity_client ~/eo/data-0.0.28`).

## Point it at a server

The data step writes the server into the data folder's `config/setup.ini` when you add `--site-server` with the
server's host and game port to its command:

```
./verity-assets --from <0.0.28 client folder> --out <this folder>/data-0.0.28 --site-server eo.example.org:8078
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

In Terminal, from this folder, run `./verity_client` (or `./verity_client-0.3.29k`). Double-clicking a program in
Finder starts it too, in a Terminal window of its own; closing that window closes the game.

The window opens at the largest whole-number size of the original's 640 x 480 that fits the screen, and can be
resized; the picture stays sharp at every size. The client writes its settings
(`verity-registry.txt`), the friend and ignore lists and the chat log into the data folder, as the original wrote
them into its own folder.

The game reads a PC keyboard: its Ctrl (to attack, and Ctrl+V to paste into the chat line) is the Control key, not
Command, and its Alt is the Option key.

## What macOS asks on the first run

The first time each program starts, macOS checks its notarization with Apple, so the first start needs an internet
connection and can take a few seconds. Started from Finder, macOS may also ask once whether to open a program
downloaded from the Internet: choose **Open**.

If macOS instead says the program cannot be opened because Apple cannot check it, or that it is damaged, the file is
not the one released: delete it, download the package again from the release page and check it against the
release's `SHA256SUMS` before unpacking:

```
shasum -a 256 -c --ignore-missing SHA256SUMS
```

## Version

`VERSION` names this build. Read `CHANGELOG.md` before upgrading, and replace both programs; keep the data folders.
