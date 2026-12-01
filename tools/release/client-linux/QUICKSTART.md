# EO Verity desktop client for Linux: quick start

This package holds the Endless Online 0.0.28 and 0.3.29K clients as Linux programs. They are **32-bit x86 programs**,
as the originals were (the game's code keeps the original's 32-bit data model); they run on 64-bit x86 Linux with the
32-bit libraries below. The package holds no game data: that comes from your own copy of the game, prepared once into
a data folder beside the programs.

The desktop client is for Windows, Linux and macOS, each in its own package (for a Mac with Apple Silicon:
`eo-verity-<version>-client-macos-arm64.tar.gz`). On any other system, play in the browser at the server's site.

## What is here

- `verity_client`: the 0.0.28 client. It reads its data from `data-0.0.28/` beside it.
- `verity_client-0.3.29k`: the 0.3.29K client. It reads its data from `data-0.3.29k/` beside it.
- `examples/setup.ini`: the client's `config/setup.ini`, with `Host=` and `Port=` to fill in.
- `presets/`: each client's `setup.ini` at that client's defaults.
- `verity-client.desktop` and `verity-client.png`: a launcher entry and its icon (below).

## The 32-bit libraries

The programs carry their own C++ runtime. They need the 32-bit C library, and the 32-bit X11 or Wayland and sound
client libraries for the window and the sound (the same ones Steam and Wine use):

- Debian 13, Ubuntu 24.04 and later:

  ```
  sudo dpkg --add-architecture i386
  sudo apt update
  sudo apt install libc6:i386 libx11-6:i386 libxext6:i386 libxrandr2:i386 libxcursor1:i386 libxi6:i386 \
    libxfixes3:i386 libxss1:i386 libxkbcommon0:i386 libwayland-client0:i386 libwayland-cursor0:i386 \
    libwayland-egl1:i386 libdecor-0-0:i386 libasound2t64:i386 libpulse0:i386
  ```

- Fedora:

  ```
  sudo dnf install glibc.i686 libX11.i686 libXext.i686 libXrandr.i686 libXcursor.i686 libXi.i686 libXfixes.i686 \
    libXScrnSaver.i686 libxkbcommon.i686 libwayland-client.i686 libwayland-cursor.i686 libwayland-egl.i686 \
    libdecor.i686 alsa-lib.i686 pulseaudio-libs.i686
  ```

- Arch Linux (the `[multilib]` repository enabled in `/etc/pacman.conf`):

  ```
  sudo pacman -S lib32-glibc lib32-libx11 lib32-libxext lib32-libxrandr lib32-libxcursor lib32-libxi \
    lib32-libxfixes lib32-libxss lib32-libxkbcommon lib32-wayland lib32-alsa-lib lib32-libpulse
  ```

## Make the data folder

You need the asset tools package for Linux (`eo-verity-<version>-tools-linux-x64.tar.gz`) and your own copy of the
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

Run `./verity_client` (or `./verity_client-0.3.29k`). The window opens at the largest whole-number size of the
original's 640 x 480 that fits the screen, and can be resized; the picture stays sharp at every size. The client
writes its settings (`verity-registry.txt`), the friend and ignore lists and the chat log into the data folder, as
the original wrote them into its own folder.

## A launcher entry

To start the 0.0.28 client from your desktop's menu, from this folder:

```
mkdir -p ~/.local/share/applications ~/.local/share/icons
cp verity-client.png ~/.local/share/icons/
sed "s|^Exec=.*|Exec=\"$PWD/verity_client\"|" verity-client.desktop > ~/.local/share/applications/verity-client.desktop
```

## Version

`VERSION` names this build. Read `CHANGELOG.md` before upgrading, and replace both programs; keep the data folders.
