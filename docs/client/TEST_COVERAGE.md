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
| A011 | G/ChatWrapTest.cpp (g, k) "A011: a server line that wraps to six lines shows them all..." (without the hunk, K on the native sanitizer build showed no line); e2e chat-overflow (typed lines) |
| A012 | gate: DrawMessageBoxButtons draws through the game's forms and surfaces |
| A013 | gate: the prefetch fetches through the browser's asset store (map-draw.steps); K's second call after a warp's `LoadMap`: stalls.mjs, the town and locker windows (no read of the new map's tiles from the network); the call after `AC_NEW`'s `LoadMap` (both trees): stalls.mjs, the remap window |
| A014 | G/DrawRateTest.cpp (g, k): every "A014: ..." case, incl. "...a whole number of quarters of the pass..." and "...on the step's slant: across twice down on every frame" |
| A015 | G/SweepTest.cpp (g) "A015: the news and help wrappers have a slot for each of the 13 lines..."; G/ChatWrapTest.cpp (g, k) "A015: a news item and a help text that wrap to thirteen lines..." |
| A016 | G/SweepTest.cpp (g) "A016: a map item starts in range..." |
| A017 | gate: AddPreviewPlayer needs the create-character form (new-player.steps) |
| A018 | G/SweepTest.cpp (g) "A018: a map effect with no table entry is not added" |
| A019 | G/SweepTest.cpp (g) "A019: an npc whose graphic has no table entry is not added" |
| A020 | G/SweepTest.cpp (g) "A020: an item id the item file lacks..." and "A020: a class id past the class file..." |
| A021 | gate: FormCreate/FormDestroy run only as the program starts and stops (missing-file.mjs) |
| A042 | G/ChatWrapTest.cpp (g, k) every "A042 systemTabWrap: ..." case (through `AddSystemMessage`, on a test face) |
| A043 | G/QuestWarpTest.cpp (g, k) every "A043 warpClosesQuestDialog: ..." case (through `MapController::AcceptPendingWarp`) |
| A044 | G/ActionDateTest.cpp (g, k) every "A044 actionTimerCountsDate: ..." case (through `Client::CanAct` and `CommitActionTime`, on a set clock) |
| A045 | G/MapNameTest.cpp (g, k) every "A045 mapNameFull: ..." case (a map file written with the name, read through the game's `DeobfuscateString`; 0.0.28's `MapController::ReadMapName`) |

## The 0.3.29K tree

| row | covered by |
| --- | --- |
| A001 (K) | gate: as A001 |
| A003 (K) | G/PacketTest.cpp (k) "Packets: the scramble..." (K's `char *` calls) |
| A006 (K) | G/PacketTest.cpp (k) "Packets: A006's requests..." (SendPasswordReset, SendChooseTitle) |
| A014 (K) | G/DrawRateTest.cpp (k): every "A014: ..." case, incl. "A014: a VerityDrawPass draws as OnIdle's hooks do"; G/BoxTextTest.cpp (k): every "A014 (K): ..." case (the text boxes over the view on an extra frame); e2e k-trade-gold-a/b.steps (duo.mjs) |
| A004 (K) | none, as A004: a removed `delete` of a stack array; the balloons draw in e2e, and the native handheld client's emulated run draws an npc's |
| A011 (K) | as A011 (k) |
| A015 (K) | as A015 (k) |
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
| A041 | G/ConfigTest03.cpp (k) "A041: a saved Scale is the window's on the desktop; the browser keeps 1 and offers no Size" (native and web) |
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
| Touch: keyboard follows boxes | U/touch-timing "the keyboard opens when a box takes the focus..." and the 3 after it; U/touch-keyboard (a turn of the phone, the login form after a lost connection) |
| Touch: on-screen controls | gate: layout on 13 phone and tablet sizes, Attack holds Ctrl, every page (controls.mjs); verity-controls.js has no unit test of its layout (open gap, below) |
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
| Player's settings kept | U/game-settings, all eleven cases; gate: localStorage across visits and a resume (game-settings.mjs) |
| Offline second visit | gate, open: verity-sw.js has no test at all (below) |
| A newer build of the site | U/update-check, all nine cases; client/tools/assets/tests (assets_tests: `TheManifestIdNamesTheManifest`) |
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
| Unreleased: the map's whole name (`mapNameFull`) | as A045; the setting: U/site-settings "the fixes: ..." and "every valid value is taken"; the extended preset: `TheExtendedPresetIsTheBaseOneWithEveryFixOnFrom120` |
| Unreleased: the action timer counts the date (`actionTimerCountsDate`) | as A044; the setting: U/site-settings "the fixes: ..." and "every valid value is taken"; the extended preset: `TheExtendedPresetIsTheBaseOneWithEveryFixOnFrom120` |
| 1.3.1 the system tab's wrap (`systemTabWrap`) | as A042; the setting: U/site-settings "every valid value is taken" and "the fixes: ..."; the extended preset: `TheExtendedPresetIsTheBaseOneWithEveryFixOnFrom120` |
| 1.3.1 the quest dialog closed by a warp (`warpClosesQuestDialog`) | as A043; the setting: U/site-settings "the fixes: ..."; the extended preset: `TheExtendedPresetIsTheBaseOneWithEveryFixOnFrom120` |
| 1.3.1 K's six-line chat message, long news and help (A011, A015 in K) | as A011 (K), A015 (K) |
| 1.3.2 the web client froze, then caught up (a hidden page's throttled timers) | U/host-wait (SdlHost.cpp's waits: a message ends every wait, a hidden page takes no turn); e2e freeze.mjs --hidden-at/--hidden-for (a message's wait for the loop and every keep-alive answer, the page hidden 7.5 min) |
| 1.3.2 the web client froze on a graphics request that never answered | e2e freeze.mjs --asset-hang 90000 (no pass of the loop over the gate, every keep-alive answered) |
| 1.3.2 the "Network unstable" note and the stall recorder | e2e freeze.mjs --net (a 12 s stall: the note shows and goes, the episode is recorded; a cut connection: Reconnecting, then resumed) |
| 1.3.2 K's amount box blinked its number with Modern drawing | as A014 (K): G/BoxTextTest.cpp (k); e2e k-trade-gold-a/b.steps (duo.mjs --site, the gold box while b walks) |
| 1.3.1 Modern's walk jitter | G/DrawRateTest.cpp (g, k) "A014: Modern draws each frame at the page's latest...", "...frame time never steps back...", "...a frame that stands for a time before the latest pass...", "...overlay with the view...", "...slides 0.3.29K's radar..."; U/jitter-analyze; gate: `call:jitter` |
| 1.3.1 K's minimaps still shook in Modern (the own mark, the radar's frame, Firefox's clocks) | G/DrawRateTest.cpp (g, k) "A014: Modern keeps the own player's marks on 0.3.29K's overlay still...", "A014: Classic draws 0.3.29K's full-map overlay and radar where the original does"; U/jitter-analyze "the own mark on the overlay and the radar's frame...", "a frame after an irregular refresh..."; gate: `call:jitter` (`tests/e2e/flows/k-jitter.steps`) in Chrome and in Firefox (`VERITY_BROWSER_ENGINE=firefox`) |
| 1.3.1 Modern's walk jittered in Firefox with resistFingerprinting (a coarse clock) | G/DrawRateTest.cpp (g, k) "A014: on a coarse clock, Modern's refreshes keep their even cadence...", "A014: on a coarse clock, callbacks that miss refreshes neither restart nor shake..."; U/jitter-analyze "a coarse clock times the frames by the refreshes counted..."; gate: `call:jitter` in Firefox with `VERITY_FIREFOX_PREFS='{"privacy.resistFingerprinting":true}'` (also `layout.frame_rate` 30 and 144, `privacy.reduceTimerPrecision` with a 100 ms clamp) and in Chrome |
| 1.3.1 Modern's map shook side to side walking straight | G/DrawRateTest.cpp (g, k) "A014: Modern keeps the map and every walker on the step's slant: across twice down on every frame", "A014: an in-between move is a whole number of quarters of the pass...", the overlay and radar cases (exactly on their slant); U/jitter-analyze "x and y rounded each by itself put the map a pixel either side of the walk's line: sideways", "a place held a refresh longer than a least move asks is a stall...", "standing, the view gliding off the slant...", "refreshes the browser skipped..."; gate: `call:jitter` (`sideways`, `overlaySideways`, `radarSideways`, in Modern and Classic) in Firefox at `--device-scale-factor` 1, 1.25 and 1.5, and with a player's profile (`VERITY_FIREFOX_PREFS`), on Aeven (`flows/k-aeven.seed.json`) |
| 1.2.0 K's opt-in fixes | as A030-A034; the `fixes` section: U/site-settings "the fixes: each true or false..." |
| 1.2.0 others' TP | as A035 |
| 1.2.0 `presets/0.3.29k-extended` | tools/release/tests/release_test.cpp `TheExtendedPresetIsTheBaseOneWithEveryFixOnFrom120` |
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
