# Client architecture

The 0.0.28 GameClient runs unchanged on top of stand-ins for the platform it was written against. The layers:

```
client/game/              the archive's units, copied verbatim; every difference is a recorded hunk (ADAPTATIONS.md)
   |  includes <vcl.h>, <Forms.hpp>, <TDx_Draw_Library_Install.H>, <list.h>, ... exactly as written
platform/legacy/          headers with the original names and interfaces: VCL subset (Forms, Graphics, Controls,
   |                      ExtCtrls, ScktComp, Registry, Clipbrd, AppEvnts), TDx v1.70, the Win32 subset, DirectMusic;
   |                      no real <windows.h> reaches game code on any build
platform/src/legacy/      their implementations (TDxDraw, Gdi, Graphics, Forms, ScktComp, Win32, ...), plus Entry.cpp
   |                      (main: host set-up, asset folder, then the game's WinMain)
platform/src/{gfx,text,audio,net,res,asset}
   |                      the services under them, free of VCL and Win32 names: pixel buffers and blits, GDI colour
   |                      and shape rules, the GDI font faces, the mixer and MIDI, TCP/WebSocket transports with the
   |                      connection guard, PE resources and DIBs, the asset store (large files read on demand)
platform/src/host/        the Host interface (clock, sleep, input, present, clipboard, messages) and its SDL3
                          implementation, used by both builds (SDL's offscreen video driver natively)
```

Shared non-GUI stand-ins (`AnsiString`, `TStringList`, `TList`, SysUtils, Borland `random`, path resolution) come from
`compat/core/`, shared with the server; the client consumes them and keeps client-only pieces under `platform/`.

## Execution model

The original runs `Application->Run()`: a Win32 message loop that dispatches input and socket events, calls `OnIdle`
(which draws a frame and `Sleep`s), fires `TTimer`, while a winmm multimedia timer thread calls
`HandleMMTimerEvent` every 12 ms. The port keeps `Application->Run()` and `OnIdle` as written. Each pass of the
loop polls the host's events and delivers them to the main form, dispatches socket events, runs the timers that are
due, calls `OnIdle`, and presents the frame if anything drew on the screen. `Sleep(ms)` is the yield point: on the web
it suspends the wasm stack with JSPI and returns to the browser event loop, so WebSocket messages, input and audio
callbacks arrive where the original's message loop would deliver them. The multimedia timer becomes a tick source
owed by a monotonic clock (one tick per 12 ms elapsed, catch-up capped at 1 s) and run on the main thread between
loop passes with its own random seed, as the timer thread had; the original ran it unsynchronised on its own thread,
so this is one of the interleavings the original itself could produce (SEMANTICS.md #13, #14). Input carries its
arrival time: the ticks due before an event run before it is applied, so the keys a tick polls (`GetDeviceState`) are
the keys down at that tick's time even when a slow pass delivers many owed ticks at once.

## Web page

`client/web/index.html` and `verity-loader.js` are the page around the program, which starts as soon as its data
is in (the first input on the page lets the sound on). The loader puts the user's data, listed in `assets/verity/manifest.json`, into the
virtual file system's `/game` (the large files on demand, next section), mounts `/persist` on IndexedDB for what the
client writes (`config/` and the registry stand-in), then calls `main`. Each client has its own IndexedDB database,
named after its mount point: 0.0.28 mounts `/persist` (1.0.0's database), and 0.3.29K mounts `/persist-0.3.29k`, with
`/persist` a link to it, so both pages on one site keep their files apart. The data files are the originals,
unchanged.
`verity-present.js` shows the unchanged 640 x 480 frame at the screen's size. Each Present writes the frame as RGBA
bytes into one buffer in the program's memory (`SdlHost::Present`; a lookup table for 16-bit displays); the page puts
the latest one on screen once per animation frame, with one upload: into SDL's canvas, scaled by CSS with nearest
neighbour, at whole device pixels per game pixel, or into a sharp-bilinear WebGL picture at other scales. The
blurred backdrop is made from the same bytes with each picture shown (blurred in the page, no read back from the
GPU). SDL's canvas stays the input target, laid exactly over the picture, so input needs no mapping of ours. It also
locks the page
(no scrolling or zoom; the game refitted into the visible area above a phone's keyboard). On a touch screen
`verity-touch.js` adds what a phone needs to reach every action of the original: the mouse buttons and typing, with
the phone keyboard following the game's text boxes (`client/web_hooks/EditFocus.cpp`), and `verity-controls.js` the
original's keys as controls in a band beside or below the picture (ADAPTATIONS.md, browser page).

An open page keeps the build it loaded. `verity-update.js` reads the site's build id when the page opens and again
every 5 minutes and when the tab is shown again: the page's `verity-version.json` and the assets'
`verity/manifest-id.json` (written by `verity-assets` with the manifest), one low-priority `no-store` request each,
none while the tab is hidden, waiting longer after each failure. When the id has changed it shows a small note at the
top of the page with a Reload button, and never reloads by itself (ADAPTATIONS.md, "A newer build of the site").

## Asset loading

The original read its data from the disk when it needed it; a page has to download it first, and the data is
141.7 MB. What the original touches, and when (measured by logging every file read of a session): at start-up
`VerifyFiles` only checks that the graphics, sound and music files exist (`access()`); the game then opens 23 of
the 25 graphics libraries (`LoadLibrary`) before the menu, but loads their bitmaps one at a time as it first draws
each one (`LoadFromResourceID` in each Timer1 slot); sounds, music and fonts are opened as they are first played or
drawn. Small files (config, data files, maps, `pub/`) the game reads itself through the C library and compat.

So the large files are read through the platform, never directly: `platform/src/asset/Assets.cpp` gives
`ReadFile(path)` (a whole file), `IsBitmapLibrary(path)` and `ReadBitmap(path, id)`, and the four places that open
large files use them: `LoadLibraryA` and `TBitmap::LoadFromResourceID` (graphics libraries), the TDx sound loader,
the DirectMusic loader and the font library. Natively they read the file. On the web they ask the page's asset store
(`Module.verityAssets`, `client/web/verity-loader.js`) and the game's call waits for the bytes with JSPI, as it
waited for the disk; no game code changed.

A disk answers; a network may not. While the game waits, its loop reads none of the server's messages (they are
read between two passes, `TApplication::Run`), so a request that never answered (a dead connection the browser
reused, or HTTP/1.1's six connections to the site all busy with the prefetch) froze the game and left the server's
keep-alive unanswered until the server closed the session (the author on eshost, Dec 8 2026). So every request of
the asset store ends: one with no answer, or no new bytes, for 8 s is given up and asked once more; while the game
is connected, one pass of its loop waits on assets at most 10 s in all (a warp's map prefetch 15 s), and what is
still coming then is "could not be got" for that draw and keeps coming for the next; IndexedDB has 5 s to answer
before a read is a miss; and the background fetches use one connection each, in requests of 256 KB at most. The
server's keep-alive comes every 20 s and is given up on after two unanswered, so the game answers it in time.
The page's network watch (`netWatch`) shows "Network unstable, waiting for the server..." over the page after 3 s
of trouble (the server silent for twice its usual quiet and at least 5 s, or an asset request of the game's that
stalled), gone after 2 s without it, never on a hidden page, and the game's own "Reconnecting" box when the
connection drops. The stall recorder keeps the last 50 episodes, every pass of the loop over 1 s and every request
that stalled in the browser's storage (`verity-stalls`; `verityStalls()` in the console lists them).

- **Manifest.** `verity-assets` (`client/tools/assets/`) writes `assets/verity/manifest.json`: every file with its size
  and a content hash. The small files are downloaded before `main`; the large ones (`gfx/`, `sfx/`, `mfx/`, `jbox/`) are
  0-byte placeholders in `/game` (the start-up check only needs them to exist).
- **Bitmap packs.** Opening a library downloads nothing. Each library has a pack (`assets/verity/egf/gfxNNN.pack`)
  holding every bitmap compressed on its own (raw deflate), located by `assets/verity/egf-index.json`; the first
  bitmap the game asks for is one HTTP Range request for its compressed slice, inflated in the page
  (`DecompressionStream`). A map library's pack is never downloaded whole (the author's decision: the page fetches
  only what the current map needs, the maps it warps to and the start-up sets); the libraries no map holds come whole
  once the game runs (idle prefetch, below). Whole libraries up front cost 8.89 MB (brotli) before the menu; raw
  ranges of the original files were small in count but large in bytes (the bitmaps are uncompressed); a pack's
  slices are the brotli-class ratio of the whole file (128.05 MB of bitmaps in 11.72 MB of packs) and still
  addressable one by one.
- **Start-up packs.** The bitmaps and lazy files the original asks for before its menu, and from the menu into the
  game, were recorded once (from a measured session's `verityAskedLog`, kept in `client/tools/startup-assets.json`); the
  asset step writes each set as one file (`assets/verity/startup/menu.pack`, `game.pack`, the items' plain bytes, sent
  brotli-compressed whole: a fifth smaller than the items compressed one by one). The menu set comes with the start-up
  files and the game set as soon as the game runs, so the game does not wait a round trip per read: before the menu on
  fast 3G, 1 wait instead of 19.
- **A map's bitmaps before its first frame** (ADAPTATIONS A013). When the game has loaded a map file and the
  entities around the player (entering the game, every warp), `client/adapt/MapPrefetch.cpp` asks for every bitmap
  the map draws (its nine tile layers and fill tile, the npcs and items around the player) and waits, on the screen
  the original shows while loading (the "Loading game" box, a warp's filled view), until they are here: bitmaps
  that lie close together in a pack come in one high-priority Range request, six requests at a time, those kept from
  an earlier visit from IndexedDB. The game then draws the map from memory as the original drew it from its disk:
  no black tiles filling in. Then the bitmaps of the maps it warps to come at low priority, one map at a time and
  only while the game asks for nothing, from the map index (`assets/verity/map-index.json`, written by
  `verity-assets --map-index` from the server's map files: the client ships only a few maps), so the next
  warp most likely finds them here.
- **From page open.** The manifest, the start-up files and the menu set are downloaded as soon as the page opens; the
  click (which browsers require before sound) only starts the game.
- **Caching.** Every whole file is kept in IndexedDB under its content hash (`verity-assets`; a browser that played
  before the EO Verity rename has its `eoweb-assets` moved into it once), and every bitmap fetched alone under its
  pack's hash and its id: a second visit reads everything from there with no download, and a new manifest downloads
  only what changed. Requests carry the hash
  (`?v=HASH`), so the HTTP cache may keep them forever. The page, its scripts, the wasm and the manifest carry no
  hash and are revalidated on every visit (an unchanged file is a 304), so they are always one build.
  `verity-sw.js`, a service worker, keeps a copy of them for when the network fails, so a second visit starts with no
  network at all.
  Service workers and Cache Storage exist only in a secure context (https or localhost); on a LAN address over http
  (the play build) the page skips the worker and relies on IndexedDB and the HTTP cache. `config/` comes from the site
  (the server that hosts the page writes its own address into setup.ini): always fetched fresh, never cached; the
  copy the client keeps in `/persist` is replaced by the site's setup.ini on every visit (the game never writes it),
  while the friends.ini and ignore.ini the game writes are kept ([SETUP_INI.md](SETUP_INI.md)).
- **The server's data files.** The pub files and maps the game downloads after character select are kept in the
  same IndexedDB store under their content hash (`saved:HASH`, with an index of what each path holds) and put back in
  `/game` before the game starts, so the next login asks the server for none of them; the game's own checksum and
  size check at login still fetches a file the server has changed (ADAPTATIONS.md, browser page).
- **Compression.** The server sends the `.br` or `.gz` copy the asset step writes next to each file it shrinks by at
  least 10% (graphics libraries 16.6x with brotli, fonts 16.7x, MIDI 13.6x, WAV 1.2x). The packs are compressed
  already.
- **Idle prefetch.** Once the game runs, the libraries no map holds come whole, each pack in one low-priority request
  and kept in IndexedDB as one record and in memory: the bodies and paperdoll (gfx008-020), the items (gfx023), the
  npcs (gfx021), the spell effects (gfx024), the shadows, map icons and visual docs (gfx022, 025, 026), the game's
  interface (gfx002) and last the menu's (gfx001), in that order; for 0.3.29K about 8.5 MB once, much of it bytes a
  player who meets enough people, npcs and items fetches slice by slice. The menu's comes for the next visit: the menu
  draws a background and artwork picked at random each visit and changed while it shows, and the start-up set holds
  only the ones of the session it was measured in, so the others were a round trip each before the game (968 ms
  measured on a warm visit). The original builds a player's sprite sheets in one pass as the player
  appears (about 14 bitmaps); one round trip each froze the game for about a second per player that warped in at
  43 ms (`tests/e2e/stalls.mjs`). A bitmap of a held library is inflated from memory (well under a millisecond; the
  `DecompressionStream` is fed by its writer, a Blob source cost up to 25 ms) and asks IndexedDB for nothing. Then
  the one bitmap of a map library a window draws (gfx003 #100, the item slot of the shop, trade, chest and crafter
  windows) and the sounds and music (whole files the game would otherwise wait for while it plays them), one at a
  time, at low priority. Each step waits for 1.5 s in which the game asked for nothing, so it never competes with a
  first use; the sounds go in the client's order (`soundsFirst`: for 0.0.28 as a measured session first used them;
  for 0.3.29K, whose sounds are in folders, the menu's, the warp, the attacks, an npc's attacks, the steps that sound
  and a death first), and each is held in memory once got (from IndexedDB on a later visit) while it fits under the
  16 MB below, so the game's first play of it reads neither the network nor IndexedDB. The map libraries come with
  their map. The page keeps the keys of its IndexedDB store in memory, so
  a read of something never kept does not queue behind a pack being written (IndexedDB serves a read after the
  writes before it: up to 860 ms measured). For the same reason the lazy files the game reads (a sound it plays
  again, as the warp sound on every warp) are held in memory for the visit, up to 16 MB, and a bitmap of a start-up
  set is kept rather than taken once, so the same map's prefetch on a refresh of the view, or the game's read of a
  tile it freed, does not fetch it again. A visit that kept the libraries fetches nothing. `?prefetch=0` turns it
  off.

Measured before the map prefetch (A013) and while the page still downloaded whole packs in the background, with
`tests/e2e/flows/loading.steps` (Release build, headless Chrome, a fresh profile unless warm; MB the
browser received by each stage; "waited" is the longest single time the game's loop was suspended for an asset in
that stage, which is when a blocking read could show):

| run | menu | login form | character select | in game | after a minute | longest wait, entering the game | longest wait, walking |
|---|---|---|---|---|---|---|---|
| cold, no prefetch | 4.92 MB | 4.93 MB | 5.07 MB | 10.88 MB | 10.88 MB | 10 ms | none |
| cold | 18.60 MB | 18.60 MB | 18.60 MB | 18.60 MB | 18.60 MB | 4 ms | none |
| warm (second visit) | 0.01 MB | 0.01 MB | 0.01 MB | 0.01 MB | 0.01 MB | none | none |
| fast 3G, cold | 1.69 MB | 1.76 MB | 4.17 MB | 6.71 MB | 16.64 MB | 672 ms (10 reads) | 198 ms (29 reads) |
| fast 3G, cold, no prefetch | 1.69 MB | 1.76 MB | 4.06 MB | 5.60 MB | 11.43 MB | 625 ms (7 reads) | 194 ms (30 reads) |
| fast 3G, warm | 0.46 MB | 0.63 MB | 1.67 MB | 2.41 MB | 2.42 MB | none | none |

On a fast network the bytes by the menu are mostly the packs fetched behind the first bitmaps (and, with the
prefetch, everything else during the menu's idle seconds); the menu itself needs 1.69 MB, as the throttled runs show.
The 3G warm run still downloads the page's prefetch backlog the first run did not finish. Before the menu on fast 3G
the start-up files take 4.5 s and the game then waits 8.3 s in all for 19 reads (14 of them gfx001 bitmaps, one
round trip each, as the game asks for them one after the other). A cold visit on fast 3G waits one round trip for
each bitmap the game draws first: up to 672 ms while it enters the game, up to 198 ms while walking, until the packs
arrive; a warm visit, and any visit on a fast network, never waits more than 23 ms.

The game presents a frame only when something changed, so the gap between presented frames is not a measure of a
hitch; the game's own waits are. Before this change the page downloaded all 141.7 MB before the menu.

## Window

The client runs windowed (`Fullscreen=off`, as setup.ini ships) on a virtual 640 x 500 desktop: the window is the
desktop, with a 20-pixel caption and no side or bottom frame, so a 640 x 500 bsSingle form has a 640 x 480 client
area at y = 20. The game blits its offscreen surface to `BoundsRect.top + 20` of the primary surface, as it did on
Windows, and the host shows the client-area rectangle of the primary surface. The frame itself is not drawn. Full
screen (`Fullscreen=on`) gives a 640 x 480 x 16 primary with a flipping chain, shown whole.

## Text

GDI drew the client's text (`TCanvas::TextOut`) in MS Sans Serif (a raster font) and Arial. The asset step's
`verity_fontgen` asks GDI on the user's machine for every glyph of every face and size the client can use (7 to 20
pt, regular and bold, Windows-1252) and writes `.eofont` files into `assets/verity/fonts`; the canvas draws those
glyphs with GDI's advances and underline. Arial's smoothing is the named `TextQuality` setting (SEMANTICS.md #18).

## Network

`TClientSocket` keeps Delphi 5's non-blocking event order (connect, read, disconnect, error) over a transport: TCP
natively, a WebSocket in the browser carrying the same bytes to the server's listener. Every non-release build
refuses port 8078 and any host that is not loopback (`ConnectionGuard`). The play build (`verity-clientdev build web
--config Release --play-lan`, CMake option `VERITY_GUARD_ALLOW_LAN`) also dials a private or link-local IPv4 literal, so
a phone on the same network reaches a server bound to this machine's LAN address; host names, public addresses and 8078
stay refused.

On a touch device (coarse pointer) `client/web/verity-touch.js` brings up the on-screen keyboard through a hidden
text field when one of the game's text boxes takes the focus (the program sends them, `client/web_hooks/EditFocus.cpp`)
and replays the typing as key presses; `client/web/verity-controls.js` adds the movement pad and the action buttons
(ADAPTATIONS.md, browser page).

## Music and sound

DirectSound buffers become voices in the platform mixer (44.1 kHz stereo, DirectSound's attenuation in hundredths of
a decibel). DirectMusic segments play through the platform's SoundFont synthesizer (`platform/src/audio/SoundFontSynth.cpp`,
TinySoundFont with GeneralUser GS, voiced against the Microsoft software synthesizer; ADAPTATIONS.md, DirectMusic). The
legacy DirectMusic layer asks for the bank (`verity/music/GeneralUser-GS.sf2`, a lazy file) when the game first plays a
segment and attaches the synthesizer when it arrives; until then a segment keeps its timing (length from the tempo
map) and plays silently. Natively, when Windows' own gm.dls is there, it is converted in memory
(`platform/src/audio/DlsSoundFont.cpp`) and played instead, nothing fetched.

## Drawing rate

The settings gear also chooses how often the game is drawn (ADAPTATIONS.md A014; Modern by default, the site's choice in
verity-site.json). Classic draws as the original: a new picture on every animation pass (every tenth 12 ms tick). Modern
also draws on every display refresh between two passes while something moves, with walkers and the map's scroll placed
at the fraction of the way to the next pass (`client/adapt/DrawRate.cpp`, through the loop's idle hooks in
`platform/include/verity/legacy/Loop.h`). The game's logic only advances on the original ticks in both; the page passes
the choice as `Module.verityDrawRate` and keeps it in localStorage.

## Build

`client/CMakeLists.txt` builds on its own, or from the top-level `CMakeLists.txt` with `VERITY_BUILD_CLIENT=ON`. Web:
Emscripten 7.0.1, `-sJSPI`, `-fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0` (exnref), SDL3 3.4.2 port. Native: clang-cl
(LLVM 23.1.5) for 32-bit x86 (the original's ILP32 data model, SEMANTICS.md #21) with the MSVC libraries, SDL3 3.4.2
built from the same archive the port pins, `VERITY_SANITIZE="address;undefined"` for ASan+UBSan. The Linux desktop
client is clang `-m32` in Docker (`client/docker/linux-client.sh`); the macOS one is AppleClang, 64-bit arm64
(SEMANTICS.md #21, the handle tables and A036 to A040).
`verity-clientdev build web|native` builds with every process at Idle priority.

The web Release build (and the play build) is optimised for size, `-Oz` at compile and link (`verity-clientdev build
--opt O3|Os` for another level). Measured on the same source, Nov 26: the wasm is 1.998 MB against 2.530 MB at `-O3`
(469 KB against 522 KB with brotli, 613 KB against 711 KB with gzip); walking in game (`flows/perf.steps`, 20 s at each
CPU throttle) the main thread's script share was 1.6%, 5.6% and 9.9% at 1x, 4x and 6x against 1.9%, 5.1% and 8.9%, and
the game made 6.0, 5.0 and 5.4 frames a second against 5.6, 5.6 and 2.9: the same speed within run-to-run noise.
