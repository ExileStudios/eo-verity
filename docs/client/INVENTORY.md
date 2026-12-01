# GameClient 0.0.28: platform inventory

What the original client uses from outside its own code, how it runs, and what data it needs. This is the checklist
the platform layer (`platform/`) must cover. The full counted tables are generated:
[INVENTORY.generated.md](INVENTORY.generated.md) (`build/bootstrap/bin/verity-clientdev inventory
<archive>/GameClient/src --out docs/client/INVENTORY.generated.md`). The tool classifies every identifier the game does
not define itself and exits non-zero while any name is unclassified (currently 0).

Source of record: `endless-online-archive/0.0.x/0.0.28/GameClient/src`, 143 `.cpp` (66,100 lines) and 143 `.h`.
Three units (`Animationprotector`, `Fileprotection`, `Gfx_mapobject`) are linked through `history/` wrappers that
only recreate an older header state for byte-identical link order; the port compiles the `src/` units directly.

## Shape of the program

- One VCL form, `TMainForm` (`TMainForm.dfm`, 689x488, `bsNone`, `fsStayOnTop`), is the only class derived from the
  VCL. It owns every controller (`new` in `FormCreate`) and holds the TDx components, a `TClientSocket`, a
  `TApplicationEvents` and one `TTimer` as published members.
- No `__property`, `__closure` (other than the VCL event members the form assigns), inline asm, SEH or
  `(char *)this + N` offset casts appear in 0.0.28 (checked: 0 hits each). Only `__fastcall` (68, all on form/VCL
  event signatures), `__published` (1), `__classid` (1), `__finally` (2), `PACKAGE` (2) and the `USE*` /
  `#pragma package|hdrstop|link|resource` project macros.
- `String` (AnsiString) is the game's string type everywhere: 1,445 type uses; `SubString` 1,178, `Length` 625,
  `Delete` 127, `Insert` 106, `c_str` 50, `SetLength` 19, `Pos` 13, `Trim` 2. Packets are `String`s of raw bytes
  (embedded NULs, 1-based indexing).
- Old Borland STL headers (`list.h`, `stack.h`, `queue.h`, `vector.h`, `fstream.h`): `vector` 411 uses, iterators
  331, `std::ofstream` writes 5 downloaded files.

## Main loop and timers

| driver | original | what runs |
|---|---|---|
| `Application->Run` + `OnIdle` | VCL message loop; `OnIdle` sets `Done = false`, so it runs every pass, then `Sleep(1)` (`Sleep(10)` during the intro) | music queue, Print Screen poll, and the whole frame draw into `OffscreenSurface`, then flip/blit to the primary |
| `timeSetEvent(12, 0, MMTimerProc, 0, TIME_PERIODIC)` | winmm multimedia timer, **its own thread**, 12 ms | `HandleMMTimerEvent`: keyboard poll every tick; `UpdateTimers` every 5th; animation, path following, every controller's `Tick` and mouse move every 10th (120 ms); `animation_tick_due` (which gates the game-screen redraw) on tick % 10 == 1; sounds every `SLOW_UPDATE_INTERVAL`; edits/caret, interface timer and tile frame every 50th |
| `Timer1` (`TTimer`, Interval 12) | `WM_TIMER` on the GUI thread | staged graphic loading by `display_width % 4`, distance purges, and a cache purge every 41 ticks (`display_width` doubles as its tick counter) |
| `TClientSocket` (`ctNonBlocking`) | Winsock async events on the GUI thread | `OnConnect` -> `SendInitRequest`, `OnRead` -> `Client::ReceiveData`, `OnDisconnect`, `OnError` (closes) |
| form input events | `OnMouseMove/Down/Up/WheelUp/WheelDown`, `OnKeyDown` | mouse and the few form-level keys; the rest of the keyboard is DirectInput state polled each MM tick (`Keys[]` 361 uses, 89 `DIK_*` codes) |

`Sleep` has 15 uses: the per-pass `Sleep(1|10)`, `Sleep(150)` between device re-creates at start-up, `Sleep(10)` in
`SetSubState`, `Sleep(1)` in the barber, and the anti-tamper `Sleep(1001)` in `UpdateTimers`. `MessageDlg` is used
once (missing-files error before the game starts); all in-game boxes are drawn by the game itself.

Porting consequence (detailed in ARCHITECTURE.md once written): the platform `Application::Run` keeps the loop as
written and yields to the browser inside `Sleep` (JSPI). The multimedia timer becomes a tick source owed by elapsed
time (12 ms per tick, counted from a monotonic clock) and delivered on the main thread at the same points the loop
already passes (each `Sleep` / idle pass). The original ran it on a second thread with no locking, so any interleaving
we choose is one the original could also produce; we pick the deterministic one (ticks between frames, never inside a
draw).

## Graphics (DirectDraw via TDx)

- TDx v1.70 component wrappers: `TDx_Draw`, `TDx_DrawSurface` (21 members, 1,398 uses: `BltFast` 606, `GetDC` 171 /
  `ReleaseDC` 197, `Create`/`Destroy`/`GetSurfaceDesc`, `SetColorKey` 41, `Blt` 21, `Lock`/`Unlock`, `Flip`,
  `Restore`), `TDDSurfaceDesc`, `TDDSCaps`, `TDDColorKey`, `TDDBltFX`, `TDDPixelFormat`, `TDx_DrawClipper`.
- Blit flags in use: `DDBLTFAST_WAIT` 617, `DDBLTFAST_SRCCOLORKEY` 261, `DDBLTFAST_NOCOLORKEY` 13,
  `DDBLT_COLORFILL` 11, `DDBLT_DDFX` 9, `DDBLT_KEYSRC` 3; colour keys set with `DDCKEY_SRCBLT` (41).
- Software alpha (`Gfx_alpha.cpp`): `Lock`, then direct pixel math on `lpSurface` with `Pitch` and the
  `dwR/G/BBitMask`s, with separate paths for 16, 24 and 32 bits per pixel. Full screen sets 640x480x**16**; windowed
  uses the desktop's depth. The platform surfaces must therefore expose real pixel memory with the same masks, and
  the chosen depth decides which alpha path runs (decision recorded in SEMANTICS.md).
- GDI on surfaces: `GetDC` on a surface, a `TCanvas` with `Handle = dc`, `TextOut` 290 / `TextWidth` 92 /
  `TextHeight` 7, `Font` (Name: "MS Sans Serif" x65 and "Arial" x8 assignments; Size 7, 8, 9, 10, 16, 20; `fsBold`,
  `fsUnderline`), `Brush`/`Pen`, `Rectangle`, `RoundRect`, `Polyline`, `LineTo`, `FillRect`, `Pixels`, `Draw` 78.
  MS Sans Serif is a bitmap font (`sserife.fon`) and Arial a TrueType font: both Microsoft-licensed, so neither can
  be committed. Plan: a one-time, user-run asset step reads the user's own installed fonts and renders exact GDI glyph
  bitmaps into the gitignored `assets/`; the runtime draws text from those bitmaps.
- Graphics files: the 25 `gfx/gfxNNN.egf` files (124 MB) are **PE resource DLLs**. The game opens them with
  `LoadLibraryA` (105) / `FreeLibrary` (88) and loads each picture with `TBitmap::LoadFromResourceID(library, id)`
  (77), then copies it into a surface through `CreateCompatibleDC` / `SelectObject` / `BitBlt` (19 `DEFINE_LOAD_*`
  macro bodies) or `TransparentBlt` (6). The platform replaces `LoadLibraryA` on an `.egf` with a PE resource-section
  reader (RT_BITMAP -> DIB decode), so the files load unchanged.
- `TBitmap` (425 member uses: `Width`/`Height`, `LoadFromResourceID`, `Transparent`, `TransparentColor`, `Handle`,
  `Canvas`).

## Sound and music

- DirectSound via TDx: `TDx_Sound`, 7 `TDx_SoundBuffer`s with `TDSBufferDesc`s (`CreateFromFile` of `.wav`, `Play`,
  `DSBPLAY_LOOPING`, `SetVolume`, `Playing`), device enumeration (`DSEnumerate`). 153 `.wav` files.
- MIDI via DirectMusic COM (`Midiplayer.cpp`: `CoInitialize`, `CoCreateInstance` of the performance, loader and
  segment, `GUID_StandardMIDIFile`, `GUID_Download`). 46 `mfx/*.mid` + 20 `jbox/*.mid`. DirectMusic plays MIDI with
  the Microsoft GS Wavetable set; the port uses a soft synth with a redistributable SF2 (the one audible difference,
  recorded in ADAPTATIONS.md).

## Input

- DirectInput keyboard (`TDx_Input`, `TDx_InputDevice` with `GUID_SysKeyboard`, `DISCL_NONEXCLUSIVE |
  DISCL_BACKGROUND`, `GetDeviceState` into `TDIKeyboardState::Keys[256]`), polled every 12 ms tick; 89 distinct
  `DIK_*` scan codes, including the text-entry keys (`Sys_keyboard.cpp` builds characters from scan codes and the
  shift state itself).
- `GetAsyncKeyState(VK_SNAPSHOT)`; form `OnKeyDown` (Alt+F4 via `ssAlt`/`VK_F4`); mouse through form events;
  `Mouse->CursorPos` and `SetCursorPos` (2 each); `Screen->Cursor` (hide during the full-screen intro).

## Network

- `TClientSocket`, non-blocking, event driven (`Active`, `Host`/`Address`, `Port`, `Socket->SendText`,
  `ReceiveText`, `Close`). Host and port come from `config/setup.ini` (`Host=`, `Port=`). The browser build maps the
  same socket class onto `emscripten/websocket.h` (binary frames carrying the original bytes); native uses TCP.
- `GetComputerNameA` and `GetVolumeInformationA("c:\\")` feed the account-create and login packets (computer name
  and drive serial). The browser has neither: the stand-in returns a stable per-browser value (ADAPTATIONS.md).

## Files, settings, system

- SysUtils file API (`FileOpen`/`FileRead`/`FileSeek`/`FileClose`, `fmOpenRead`), `access`, `filelength`,
  `fopen`/`fprintf` (chat log), `std::ofstream` (downloaded pub/map files), `TStringList::LoadFromFile`/`SaveToFile`
  (texts, friends/ignore lists). Paths are relative (`./config/`, `./maps/`, `./pub/`, `./help/`) with `\\` in places
  (`StringContainer::RestorePathSeparators`).
- `TRegIniFile` on `HKEY_CURRENT_USER` (`ReadInteger`/`WriteInteger`): inventory, spell and skill grid layouts.
  Stand-in: the same keys in a persisted key-value store (browser: IDBFS file under the persistent root).
- Writes at run time: `maps/*.emf` and `pub/*` (downloaded from the server), `config/friends.ini`, `config/ignore.ini`,
  `chatlog.txt`, screenshots. Browser: an IDBFS mount so they survive reloads.
- `CreateMutexA("EOINST")` single-instance guard, `ShellExecuteA` (opens the password-recovery URL), `Clipboard`
  (paste into edits), `MultiByteToWideChar`/`wcscpy` (DirectMusic file names), `GlobalLock`/`GlobalUnlock` (clipboard).
- Borland runtime with its own semantics: `random` (28), `randomize` (3), `IntToStr` (303), `StrToInt` (52; throws
  `EConvertError` on bad input), `IntToHex`, `LowerCase`/`UpperCase`, `Now`/`Date`/`Time`, `DateTimeToTimeStamp`,
  `TimeToStr`/`DateToStr`, `Exception` (165 uses, mostly `catch (Exception &)`).

## Data files the client needs

Located on this machine in the archive's local (gitignored) working folder
`endless-online-archive/0.0.x/0.0.28/GameClient/src/` beside the source. Never committed; supplied by the user into
the port's gitignored `assets/` folder with the same layout.

| folder | files | size | format |
|---|---:|---:|---|
| `gfx/` | 25 `gfxNNN.egf` | 124 MB | PE DLLs with RT_BITMAP resources |
| `sfx/` | 153 `.wav` (36 `gui`, 36 `har`, 81 `sfx`) | 6.7 MB | RIFF WAVE |
| `mfx/` | 46 `.mid` | 0.7 MB | Standard MIDI |
| `jbox/` | 20 `.mid` | 0.5 MB | Standard MIDI |
| `data/` | 12 `datNNN.edf` | small | scrambled text (credits, texts, song names) |
| `pub/` | `dat001.eif`, `dtn001.enf`, `dsl001.esf`, `dat001.ecf` | small | item/npc/spell/class records (also downloaded) |
| `maps/` | 4 `.emf` (more downloaded from the server) | small | map records |
| `help/` | 32 `.ehf` | small | help pages |
| `screen/` | `ENDL001.BMP`, `readme.txt` | 1.2 MB | 640x480 bitmap |
| `config/` | `setup.ini`, `friends.ini`, `ignore.ini` | small | ini text |

`FileController::VerifyFiles` checks the data files at start-up, so the assets must be the unmodified originals.
`config/setup.ini` ships with `Host=game2.endless-online.com`, `Port=8078`: the test harness supplies its own copy
pointing at the local server's listener on a proved-free high port; the shipped file format is unchanged.
