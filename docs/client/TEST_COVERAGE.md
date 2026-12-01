# Client test coverage

Each row of ADAPTATIONS.md and each client item of CHANGELOG.md, with the in-process test that covers it: the file
and the start of the test case's name (doctest `-tc="<start>*"`, `node --test --test-name-pattern`, or the GoogleTest
name, `--gtest_filter`). **gate**: only a browser flow can prove it (the e2e named in ADAPTATIONS.md); **none**: nothing
observable changes, and the build proves it.

Files: `G/` tests/client/game, `L/` tests/client/legacy, `R/` tests/client/res, `N/` tests/client/net,
`A/` tests/client/audio, `T/` tools/client/tests (devtools_tests), `U/` tests/e2e/unit (`.test.mjs` left out).
Programs: `g` client_game_tests, `k` client_game_tests_0329k, `c` client_tests.

## Game-code hunks

| row | covered by |
| --- | --- |
| A001 | gate: the lambdas wrap form events only a running window sends (no form outside the game) |
| A002 | L/StandInTest.cpp (c) "TRegIniFile keeps an integer..."; the rethrow path is the language's own |
| A003 | G/PacketTest.cpp (g, k) "Packets: the scramble and its undoing match the server's..." |
| A004 | none: a removed `delete` of a stack array; the balloons draw in e2e chat-overflow |
| A005 | G/HunkTest.cpp (g) "A005: the chat log writes each line's text" |
| A006 | G/PacketTest.cpp (g, k) "Packets: A006's requests start with their first field..." |
| A007 | G/HunkTest.cpp (g) "A007: the news panel gives its line count" |
| A008 | G/HunkTest.cpp (g) "A008: the corner button's hover says whether it changed" |
| A009 | G/HunkTest.cpp (g) "A009: an npc starts with no queued balloon..." |
| A010 | N/ResumeTest.cpp (c) "a resume waits 0.25 s, sends hello then resume..." and the cases after it |
| A011 | gate: the wrap writes into Ctrl_chat.cpp's file-local buffers through the chat window's draw |
| A012 | gate: DrawMessageBoxButtons draws through the game's forms and surfaces |
| A013 | gate: the prefetch fetches through the browser's asset store (map-draw.steps) |
| A014 | G/DrawRateTest.cpp (g, k): every "A014: ..." case, incl. "...rounded half away from zero" |
| A015 | G/SweepTest.cpp (g) "A015: the news and help wrappers have a slot for each of the 13 lines..." |
| A016 | G/SweepTest.cpp (g) "A016: a map item starts in range..." |
| A017 | gate: AddPreviewPlayer needs the create-character form (new-player.steps) |
| A018 | G/SweepTest.cpp (g) "A018: a map effect with no table entry is not added" |
| A019 | G/SweepTest.cpp (g) "A019: an npc whose graphic has no table entry is not added" |
| A020 | G/SweepTest.cpp (g) "A020: an item id the item file lacks..." and "A020: a class id past the class file..." |
| A021 | gate: FormCreate/FormDestroy run only as the program starts and stops (missing-file.mjs) |

## The 0.3.29K tree

| row | covered by |
| --- | --- |
| A001 (K) | gate: as A001 |
| A003 (K) | G/PacketTest.cpp (k) "Packets: the scramble..." (K's `char *` calls) |
| A006 (K) | G/PacketTest.cpp (k) "Packets: A006's requests..." (SendPasswordReset, SendChooseTitle) |
| A014 (K) | G/DrawRateTest.cpp (k): every "A014: ..." case, incl. "A014: a VerityDrawPass draws as OnIdle's hooks do" |
| A022 | G/PubTest.cpp (k) "Pub files: the npc file as the server sends it..." (Npcvalues.cpp writes with it) |
| A023 | G/ConfigTest03.cpp (k) "0.3.29K setup.ini: the preset reads every key..." (Configuration.cpp runs it) |
| A024 | gate: the returns end draw and inventory functions run from the game's forms (K start-up e2e) |
| A025 | none: a cast where the stand-in's handle type differs; the K build |
| A026 | none: `class` to `struct` for the MSVC ABI's name; the K native link |
| A027 | G/MenuTest03.cpp (k) "K's window menu: ..."; T/dfm_test.cpp `ClientDevDfm.EventsBindToFormMethodsAndOnCreateRunsLast` |
| A028 | G/PubTest.cpp (k) "Pub files: the npc file..." (saved in pub/, read back); the separator: gate (*) |
| A029 | G/HunkTest03.cpp (k) "A029: the player menu names no player until one is opened..." |
| A030 | G/FixesTest03.cpp (k) "A030 npcBalloonQueue: on, ..." and "A030 npcBalloonQueue: off, ..." |
| A031 | G/FixesTest03.cpp (k) "A031 spellPopupGuard: ..." (`VerityShowWeaknessPopup`; the click around it: gate) |
| A032 | G/FixesTest03.cpp (k) "A032 discoverSpellTarget: ..." (through `UseSpell`) |
| A033 | G/FixesTest03.cpp (k) "A033 fkeySpellFallback: ..." (through `UseHotkey` and `UseSlot`) |
| A034 | G/FixesTest03.cpp (k) "A034 spellIconUntilCast: ..." (`IsTargetIconShown` through `UseSpell`, `Tick`, `CancelCast`); the draw: gate |
| A035 | G/FixesTest03.cpp (k) "A035: the others' TP shows ..."; the dispatch line: gate |
| A036 | G/PointerWidthTest03.cpp (k) "A036: HalfBlendBlt reaches both surfaces' pixels..." |
| A037 | G/PointerWidthTest03.cpp (k) "A037: Npcs::SortByPosition swaps the npc pointers whole..." |
| A038 | G/PointerWidthTest03.cpp (k) "A038: K's paste reads the clipboard's text..." (K's statements; the key handling around them: gate) |
| A039 | G/PointerWidthTest03.cpp (k) "A039: the offscreen DC that TMainForm keeps in an INT_PTR..." (through `DrawGroupHealthBars`) |
| A040 | G/PointerWidthTest03.cpp (k) "A040: the experience to the next level is a 32-bit long..." (through `SetExperience`) |
| No Forte | T/font_faces_test.cpp `ClientDevKFontFaces.*` |

(*) Windows also opens `.\pub\dtn001.enf` as `pub/dtn001.enf`, natively and in node's NODERAWFS, so only the
browser's file system shows the old separator failing (k-mobile-controls.steps).

## Platform stand-ins

| stand-in | covered by |
| --- | --- |
| DirectDraw (TDx) | L/LegacyTest.cpp (c) "BltFast draws nothing...", "Lock exposes..."; gfx/BlitTest.cpp |
| Desktop and frame | L/LegacyTest.cpp (c) "A 640 x 500 single-border window has a 640 x 480 client area..." |
| GDI text | gdi_oracle/GdiOracle.cpp (client_gdi_oracle, verity-clientdev check's native stage) |
| DirectMusic | A/AudioTest.cpp (c) "MIDI length follows the tempo map" and the three after it |
| gm.dls | A/AudioTest.cpp (c) "A DLS collection becomes a SoundFont..."; "Windows' gm.dls converts..." |
| DirectSound | A/AudioTest.cpp (c) "A wave decodes...", "DirectSound volume is an attenuation..." |
| TClientSocket | L/LegacyTest.cpp (c) "OnDisconnect sees the socket already inactive..."; G/PacketTest.cpp (g, k) |
| TRegIniFile | L/StandInTest.cpp (c) "TRegIniFile keeps an integer per section and name..." |
| Volume serial | L/StandInTest.cpp (c) "GetVolumeInformation gives the fixed serial..." |
| GetComputerName | L/StandInTest.cpp (c) "GetComputerName gives VERITY..." |
| ShellExecute | L/StandInTest.cpp (c) "ShellExecute opens nothing and reports success" |
| SetCursorPos | L/StandInTest.cpp (c) "SetCursorPos moves only the position the game reads back" |
| Chat log stdio | G/SweepTest.cpp (g) "A-STDIO: the chat log drops its lines when its file cannot be opened" |
| timeSetEvent | L/LegacyTest.cpp (c) "Multimedia ticks are owed per interval..." and the key-poll cases after it |
| TTimer | L/LegacyTest.cpp (c) "Timer rates are the ones XP ran..." |
| Form creation | T/dfm_test.cpp `ClientDevDfm.EventsBindToFormMethodsAndOnCreateRunsLast` |
| Large data files | R/AssetEgfTest.cpp (c) "a graphics library opens with LoadLibraryA..."; R/PeResourcesTest.cpp |
| System menu (K) | G/MenuTest03.cpp (k) "K's window menu: WM_SYSCOMMAND sent to a form..." |
| Handles kept in an int | R/AssetEgfTest.cpp (c) (modules); G/PointerWidthTest03.cpp (k) "K's window menu: a submenu passed as K passes it...", "A038: ...", "A039: ..." |
| K-only Win32 names | none: declarations the K units compile against; the K build and link |
| clock() (K) | G/ClockTest03.cpp (k) "K's clock() counts the program clock's milliseconds..."; G/PointerWidthTest03.cpp (k) "K's clock() is BCB5's 32-bit count..." |
| TScreen size | none: two constants the K units read; the K build (open: a one-line check would be cheap) |
| TRegIniFile text | L/StandInTest.cpp (c) "TRegIniFile keeps text values beside the integers..." |
| Canvas Pixels | L/StandInTest.cpp (c) "Canvas Pixels can be written..." |
| SetFrequency | A/AudioTest.cpp (c) "SetFrequency plays a clip at that many samples a second..." |
| OnShow, OnActivate | gate: fired by the host's window (start.mjs) |
| MessageDlg | L/LegacyTest.cpp (c) "MessageDlg shows the set's buttons..."; "MessageDlg on a host that cannot ask..." |

## Browser page and build options

| row | covered by |
| --- | --- |
| Screen size | gate: layout in real viewports (present.mjs) |
| Phones: page stays put | gate: CSS and browser gestures (present.mjs, touch.steps) |
| Corner bar, layout regions | gate: layout (present.mjs) |
| Touch: typing | U/touch-timing "a typed key goes up in the task it went down in..." and the six after it |
| Touch: keyboard follows boxes | U/touch-timing "the keyboard opens when a box takes the focus..." and the 3 after it |
| Touch: on-screen controls | gate: verity-controls.js has no unit test (open gap, below) |
| Touch: room for the controls | gate: layout (present.mjs) |
| Touch: mouse buttons | U/touch-timing "a tap lifted at 120 ms...", "a press lifted at 900 ms...", "...10 px..." |
| Touch: tile under the finger | U/touch-timing "a tap: the pointer rests 130 ms...", "a long press: the pointer..." |
| Touch: K's keys | U/touch-timing "an Alt shortcut...", "two Tabs go 408 ms apart..."; controls: gate |
| Touch: a click draws its result | L/LegacyTest.cpp (c) "The mouse button hook runs right after..."; gate: mobile-shop.steps, k-mobile-shop.steps |
| Touch: Sit reads Stand | U/controls-sit (the label follows verity-sit; a tap sends F11 only); gate: mobile-sit.steps, k-mobile-sit.steps |
| Start with no click | gate: audio unlock needs a real user gesture (start.mjs) |
| Start-up file check | gate: Emscripten FS of the loaded program (missing-file.mjs) |
| Ctrl+V | gate: the browser clipboard |
| When the game stops | gate: a crash of the loaded program (start.mjs) |
| One frame per refresh | gate: display refresh (perf.mjs, drawrate.mjs) |
| Test hooks option | none: a build switch; the play and operator builds |
| Data files kept | gate: IndexedDB across two visits (revisit.mjs) |
| Server address in setup.ini | gate: the site file linked into the program's FS (revisit.mjs) |
| Offline second visit | gate, open: verity-sw.js has no test at all (below) |
| Own persistent folder | U/persist-mount "0.0.28 mounts /persist...", "0.3.29K mounts its own folder..." |
| Storage names | U/site-settings "the eoweb-draw-rate key moves to verity-draw-rate once..."; cache: gate |
| Play build: LAN | N/ConnectionGuardTest.cpp (c) "the play build also allows private and link-local IPv4..." |
| Operator build | N/ConnectionGuardTest.cpp (c) "the operator build allows any..."; N/WebSocketUrlTest.cpp |
| Seamless reconnect | N/ResumeTest.cpp (c), all six cases |
| Site settings file | U/site-settings, the first six cases, "the fixes: each true or false..." and "no choice kept: the shipped Modern..." |
| Fixes from the page (`Module.verityFixes`) | gate: read by Fixes.cpp's EM_JS in the loaded page; the setting itself: as A030-A034 |
| Browser can't run it | gate: `canRunGame` is inside verity-loader.js's start-up (unsupported.mjs) |
| Release fonts | client/tools/assets/tests (assets_tests: `--fonts`, `--out`); tools/release/tests/release_test.cpp, fonts_test.cpp |

## CHANGELOG.md, client

| item | covered by |
| --- | --- |
| Unreleased: K's opt-in fixes | as A030-A034; the `fixes` section: U/site-settings "the fixes: each true or false..." |
| Unreleased: others' TP | as A035 |
| Unreleased: `presets/0.3.29k-extended` | tools/release/tests/release_test.cpp `TheExtendedPresetIsTheBaseOneWithEveryFixOnFrom120` |
| 1.1.0 K in the browser, `client.version` | U/persist-mount "each client's program and assets folder..." |
| 1.1.0 K's window menu | U/site-settings "0.3.29K's window menu: a corner button..."; G/MenuTest03.cpp |
| 1.1.0 K's setup.ini keys, reads a 0.0.28 file | G/ConfigTest03.cpp (k), all three cases |
| 1.1.0 K on phones | U/touch-timing keyboard cases; the pages: gate (verity-controls.js) |
| 1.1.0 K showed no npc (A028) | as A028 |
| 1.1.0 K's Alt+P (A029) | as A029 |
| 1.1.0 K reconnect "Server busy" | gate: the skip is in the loaded page's resume (reconnect.mjs) |
| 1.1.0 friends.ini etc. per client | U/persist-mount "0.3.29K mounts its own folder..." |
| 1.1.0 and 1.0.1 repeated letters | U/touch-timing "a page that stalls after a keydown..." |
| 1.1.0, 1.0.1 stalled tap or drag | U/touch-timing "a tap lifted at 120 ms...", "...moved away at 150 ms..." |
| 1.0.0 0.0.28 in the browser | gate: the whole page |
| 1.0.0 data on demand, kept | assets_tests ManifestTest; the cache: gate (revisit.mjs) |
| 1.0.0 scaled 640 x 480, smooth walking | G/DrawRateTest.cpp (g); U/site-settings rate cases; scaling: gate |
| 1.0.0 touch controls, layout | U/touch-timing; controls and layout: gate |
| 1.0.0 operator release, `wss://` | N/WebSocketUrlTest.cpp (c); U/site-settings "a WebSocket path..." |
| 1.0.0 browsers; older ones told | gate: `canRunGame` (unsupported.mjs) |
| 1.0.0 crash reported | gate: a crash of the loaded program (start.mjs) |
| Game protocol and data (all) | G/PacketTest.cpp, G/PubTest.cpp (g, k); G/ConfigTest.cpp (g, 0.0.28's setup.ini) |

## Open gaps

- `verity-controls.js` (the pad, Attack, emotes, the F-key and More pages; of the Sit control only its label has a unit
  test, controls-sit) and `verity-present.js` have no unit test; only the e2e flows cover them.
- `verity-sw.js` has no test of any kind.
- `canRunGame` cannot be loaded apart from verity-loader.js's start-up without editing that file.
