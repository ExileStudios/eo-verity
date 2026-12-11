// The page around the client: the user's game data into the virtual file system's /game, the persistent folder
// /persist (IndexedDB) for settings, then the program's main, as soon as the page has them (no click first). The
// browser holds sound back until the first input on the page; that input also reaches the game (see unlockSound).
//
// assets/verity/manifest.json (verity-assets: client/tools/assets/) lists every file with its size and content hash.
// The small files the game reads itself with the C library are downloaded before main starts. The large ones ("lazy":
// graphics libraries, sounds, music, fonts) are only placeholders in /game (the start-up file check looks for them
// with access()); the platform asks Module.verityAssets for their bytes when the game opens one, and the game's call
// waits for them (JSPI; platform/src/asset/Assets.cpp). The original opens most graphics libraries at start-up and
// loads their bitmaps one by one as it draws them, so a library is never downloaded itself: its pack holds each
// bitmap compressed on its own (assets/verity/egf/, located by assets/verity/egf-index.json), and a bitmap is one HTTP
// Range request on the pack, inflated here, until the whole pack is here. What the original reads before its menu,
// and from the menu into the game, was measured once (client/tools/startup-assets.json): each of those two sets is
// one file (assets/verity/startup/), fetched in one request, the first with the start-up files and the second as soon
// as the game runs, so the game does not wait one round trip per read. Once the game runs, the libraries no map holds
// come whole (their packs), then the sounds and music, one at a time while the page is idle (prefetch).
//
// The downloads start when the page opens, and the game starts as soon as they are in.
//
// Every whole file is kept in IndexedDB under its content hash: a second visit reads from there with no download,
// and a new manifest downloads only the files whose hash changed. Requests name the hash (?v=HASH), so the HTTP cache
// may keep them too, and the server sends the compressed copy the browser accepts.
//
// /persist keeps the files the client writes: config/ (setup.ini, friends.ini, ignore.ini) and the registry
// stand-in, so settings survive a reload as they survived a restart on Windows. Each client has its own (CLIENTS).
'use strict';

(function () {
  // The archived clients a site can run (verity-site.json "client.version", verity-site.js): each one's build, its
  // assets folder, its IndexedDB cache and its persistent folder's mount point (its IndexedDB database: mountPersist).
  // 0.0.28's names are 1.0.0's, so a 1.0.0 site and its visitors' caches and settings stay as they were; a missing or
  // unknown version is 0.0.28.
  // soundsFirst: the order of the idle prefetch's sounds and music, by path prefix (the rest after, by path): the
  // sounds a player hits first. 0.0.28: as a measured session first used them. 0.3.29K keeps its sounds in folders
  // (its Fileprotection.cpp: client/ for the game's, ctrl/ for attacks in four variants, effect/ for spells and
  // warps): the menu's click, select and notice (a measured session's first three), the warp (efx002), the attacks
  // (ctrl sfx001 bare hands, sfx002 a weapon), an npc's attacks (client sfx010, sfx011), the steps that sound (water
  // sfx033, ghost sfx030, a jump sfx032), a death (sfx062).
  // skins: the client reads a theme (setup.ini ThemeFile=, gfx/themes/: 0.3.29K's FileThemes::LoadTheme), so the
  // site's themes are offered to the player (verity-settings.js).
  const CLIENTS = {
    '0.0.28': { script: 'verity_client.js', assets: 'assets/', cache: 'verity-assets', persist: '/persist',
      soundsFirst: ['sfx/sfx002.', 'sfx/sfx004.', 'sfx/sfx005.', 'sfx/', 'mfx/', 'jbox/'] },
    '0.3.29k': { script: 'verity_client-0.3.29k.js', assets: 'assets-0.3.29k/', cache: 'verity-assets-0.3.29k',
      persist: '/persist-0.3.29k', skins: true,
      soundsFirst: ['sfx/client/sfx002.', 'sfx/client/sfx004.', 'sfx/client/sfx005.', 'sfx/effect/efx002.',
        'sfx/ctrl/sfx001-', 'sfx/ctrl/sfx002-', 'sfx/client/sfx010.', 'sfx/client/sfx011.', 'sfx/client/sfx033.',
        'sfx/client/sfx030.', 'sfx/client/sfx032.', 'sfx/client/sfx062.', 'sfx/client/', 'sfx/ctrl/', 'sfx/effect/',
        'sfx/', 'mfx/', 'jbox/'] },
  };
  const DEFAULT_CLIENT = CLIENTS['0.0.28'];
  // The site's client's; set before anything is downloaded (chosen, at the end).
  let ASSET_BASE = DEFAULT_CLIENT.assets;
  const GAME = '/game';
  const PERSIST = '/persist';
  const SYNC_INTERVAL_MS = 2000;
  let CACHE_DB = DEFAULT_CLIENT.cache;
  let SOUNDS_FIRST = DEFAULT_CLIENT.soundsFirst;
  let CLIENT_VERSION = '0.0.28'; // CLIENTS' key: the player's kept settings are per version (verity-game-settings.js)
  const OLD_CACHE_DB = 'eoweb-assets'; // its name before the EO Verity rename: moved into CACHE_DB once (cache.open)
  const CACHE_STORE = 'files';
  const EGF_INDEX = 'verity/egf-index.json';
  // ?prefetch=0 turns the idle prefetch off (measuring what the game alone asks for).
  const PREFETCH = new URLSearchParams(location.search).get('prefetch') !== '0';

  const startPanel = document.getElementById('start');
  const status = document.getElementById('status');
  const canvas = document.getElementById('canvas');

  function say(text) {
    status.textContent = text;
  }

  let runtimeReady;
  const runtime = new Promise((resolve) => { runtimeReady = resolve; });

  // When the game stops. The program's own end (Exit Game) prints "verity: exit" (platform/src/legacy/Entry.cpp); an
  // abort, a trap or an exception nothing caught is a crash: its reason, stack and the last lines the program printed
  // go to the page's console and to the server that sent the page (POST crash-log; the play server keeps them in
  // play/client-crash.log), and the frame says so instead of standing still.
  const RECENT_LINES = 40;
  const REPORT_LIMIT = 32 * 1024;
  const recent = [];
  let stopped = false;
  function remember(text) {
    recent.push(String(text).slice(0, 500));
    if (recent.length > RECENT_LINES) recent.shift();
  }
  function gameStopped(reason, error) {
    if (stopped) return;
    stopped = true;
    const crashed = reason !== 'exit';
    const detail = error && (error.stack || error.message) ? String(error.stack || error.message) : String(error ?? '');
    if (crashed) {
      console.error(`verity: the game stopped (${reason})`, detail);
      const report = JSON.stringify({ at: new Date().toISOString(), reason, detail, recent, page: location.pathname,
        agent: navigator.userAgent }).slice(0, REPORT_LIMIT);
      fetch('crash-log', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: report })
        .catch(() => {});
    }
    status.textContent = crashed ? 'The game stopped unexpectedly. Reload the page to continue.'
      : 'The game has closed. Reload the page to play again.';
    const reload = document.createElement('button');
    reload.type = 'button';
    reload.textContent = 'Reload';
    reload.addEventListener('click', () => location.reload());
    startPanel.appendChild(reload);
    startPanel.classList.add('stopped');
    startPanel.hidden = false;
    window.dispatchEvent(new CustomEvent('verity-stopped', { detail: { reason } }));
  }

  window.Module = {
    canvas,
    noInitialRun: true,
    print: (text) => console.log(text),
    printErr: (text) => {
      console.error(text);
      remember(text);
      if (String(text).startsWith('verity: exit ')) {
        gameStopped(recent.some((line) => line.startsWith('verity: uncaught')) ? 'exception' : 'exit');
      }
    },
    onAbort: (what) => gameStopped('abort', what),
    onRuntimeInitialized: () => runtimeReady(),
  };
  // This page's build (verity-version.json, written by the build): the client's `hello` names it (Resume.cpp). It
  // also names EO Verity's version (the VERSION file), shown in the console for an operator's bug reports.
  const buildKnown = fetch('verity-version.json', { cache: 'no-store' })
    .then((response) => (response.ok ? response.json() : null))
    .then((version) => {
      if (version && version.build) Module.verityBuildId = String(version.build);
      if (version && version.version) {
        window.verityVersion = String(version.version);
        console.log(`EO Verity ${window.verityVersion}`);
      }
    })
    .catch(() => {});
  addEventListener('error', (event) => remember(`error: ${event.message}`));
  addEventListener('unhandledrejection', (event) => remember(`unhandled: ${event.reason && event.reason.message}`));

  // The content cache: IndexedDB, one record per content hash. Without IndexedDB (a private window, blocked storage)
  // every file comes from the network, through the HTTP cache.
  const cache = (() => {
    let opened = null;
    // A database, made with the cache's store when it is new; null without IndexedDB. `onlyIfThere`: an existing one
    // only (its creation is undone, so asking makes nothing).
    function openDatabase(name, onlyIfThere = false) {
      return new Promise((resolve) => {
        try {
          const request = indexedDB.open(name, 1);
          request.onupgradeneeded = () => {
            if (onlyIfThere) request.transaction.abort();
            else request.result.createObjectStore(CACHE_STORE);
          };
          request.onsuccess = () => resolve(request.result);
          request.onerror = () => resolve(null);
          request.onblocked = () => resolve(null);
        } catch {
          resolve(null);
        }
      });
    }
    const step = (request) => new Promise((resolve, reject) => {
      request.onsuccess = () => resolve(request.result);
      request.onerror = () => reject(request.error);
    });
    // Once, in a browser that played before the EO Verity rename: every record of the old cache moves into the new
    // one, one at a time (a few hundred files, up to the whole game's data), then the old database goes. A record
    // that fails to move is simply downloaded again when needed.
    async function moveOldCache(db) {
      const old = await openDatabase(OLD_CACHE_DB, true);
      if (!old) return;
      try {
        const keys = await step(old.transaction(CACHE_STORE, 'readonly').objectStore(CACHE_STORE).getAllKeys());
        for (const key of keys) {
          const value = await step(old.transaction(CACHE_STORE, 'readonly').objectStore(CACHE_STORE).get(key));
          await step(db.transaction(CACHE_STORE, 'readwrite').objectStore(CACHE_STORE).put(value, key));
        }
      } catch (error) {
        console.warn('moving the old asset cache', error);
      } finally {
        old.close();
        indexedDB.deleteDatabase(OLD_CACHE_DB);
      }
    }
    function open() {
      if (!opened) {
        opened = openDatabase(CACHE_DB).then(async (db) => {
          // the cache from before the rename held 0.0.28's files only
          if (db && CACHE_DB === DEFAULT_CLIENT.cache) await moveOldCache(db);
          return db;
        });
      }
      return opened;
    }
    // A request IndexedDB has not answered in CACHE_ANSWER_MS is a miss (the network has the file), so a database
    // that hangs does not hold the game.
    const CACHE_ANSWER_MS = 5000;
    function run(mode, action) {
      return open().then((db) => new Promise((resolve) => {
        if (!db) {
          resolve(undefined);
          return;
        }
        let timer = 0;
        const answer = (value) => {
          clearTimeout(timer);
          resolve(value);
        };
        try {
          const request = action(db.transaction(CACHE_STORE, mode).objectStore(CACHE_STORE));
          request.onsuccess = () => answer(request.result);
          request.onerror = () => answer(undefined);
        } catch {
          answer(undefined);
          return;
        }
        timer = setTimeout(() => answer(undefined), CACHE_ANSWER_MS);
      }));
    }
    // Every key the store holds, read once when it opens and kept up to date by this page's own writes, so asking
    // whether a record is there, or for one that is not, opens no transaction. IndexedDB runs a read after every
    // write queued before it: a game's read waited behind the prefetch storing its packs (up to 860 ms measured while
    // a pack of a few MB was being written), even for a record that was never kept. Another page writing the same
    // store meanwhile only costs a download this page could have read.
    let held = null;
    const keys = () => {
      held ??= run('readonly', (store) => store.getAllKeys()).then((all) => new Set((all ?? []).map(String)));
      return held;
    };
    return {
      get: (hash) => keys().then((set) => (set.has(String(hash)) ? run('readonly', (store) => store.get(hash))
        : undefined)),
      has: (hash) => keys().then((set) => set.has(String(hash))),
      put: (hash, bytes) => keys().then((set) => {
        set.add(String(hash));
        return run('readwrite', (store) => store.put(bytes, hash));
      }),
      keys: () => keys().then((set) => [...set]),
      remove: (hash) => keys().then((set) => {
        set.delete(String(hash));
        return run('readwrite', (store) => store.delete(hash));
      }),
    };
  })();

  // The files the game writes from the server's data: the pub files and the maps it downloads after character select
  // (ItemValues::SaveFilePart and the like, MapController::SaveMapFile) and the ones it deletes before a new set
  // (ItemValues::DeleteFiles). On Windows they stayed on the disk, so the next login found them current and asked the
  // server for nothing; /game is in memory, so they are kept here: each file's bytes in the content cache under
  // their own hash (`saved:HASH`), and one index record (`saved-files`) of what each path holds, with the manifest
  // hash of the shipped file it replaced. A path whose shipped file has changed since drops its record (the new data
  // wins); the game itself still compares every file with the server's checksum and size at login and downloads a
  // changed one, which is then kept in its place. The folders are compared every few seconds and when the page hides.
  const savedFiles = (() => {
    const FOLDERS = ['pub', 'maps'];
    const INDEX_KEY = 'saved-files';
    const BLOB_PREFIX = 'saved:';
    const SHIPPED_NONE = '';
    let records = {}; // path -> { hash: string | null (deleted), size, base: manifest hash of the shipped file or '' }
    let shippedHash = new Map(); // path -> manifest hash of the file the page placed
    let seen = new Map(); // path -> { mtime, size, hash } as last compared
    let comparing = false;

    // A 64-bit content digest (two independent 32-bit mixes) and the size: crypto.subtle is missing outside a secure
    // context (the play build is served over http on a LAN address).
    function digest(bytes) {
      let a = 0xdeadbeef ^ bytes.length;
      let b = 0x41c6ce57 ^ bytes.length;
      for (let i = 0; i < bytes.length; i += 1) {
        a = Math.imul(a ^ bytes[i], 2654435761);
        b = Math.imul(b ^ bytes[i], 1597334677);
      }
      a = Math.imul(a ^ (a >>> 16), 2246822507) ^ Math.imul(b ^ (b >>> 13), 3266489909);
      b = Math.imul(b ^ (b >>> 16), 2246822507) ^ Math.imul(a ^ (a >>> 13), 3266489909);
      const hex = (n) => (n >>> 0).toString(16).padStart(8, '0');
      return `${hex(b)}${hex(a)}-${bytes.length}`;
    }

    function listFolder(folder) {
      const FS = Module.FS;
      const found = new Map();
      const root = `${GAME}/${folder}`;
      if (!exists(root)) return found;
      for (const name of FS.readdir(root)) {
        if (name === '.' || name === '..') continue;
        const stat = FS.stat(`${root}/${name}`);
        if (FS.isFile(stat.mode)) found.set(`${folder}/${name}`, { mtime: stat.mtime.getTime(), size: stat.size });
      }
      return found;
    }

    function listAll() {
      const all = new Map();
      for (const folder of FOLDERS) for (const [path, stat] of listFolder(folder)) all.set(path, stat);
      return all;
    }

    async function writeIndex() {
      await cache.put(INDEX_KEY, { version: 1, files: records });
    }

    // Before main: the kept files over the shipped ones (and the deletions), when the shipped file is the one each
    // record replaced. Records that no longer apply are dropped.
    async function restore(manifest) {
      const inFolders = (path) => FOLDERS.some((folder) => path.startsWith(`${folder}/`));
      shippedHash = new Map(manifest.files.filter((file) => inFolders(file.path)).map((file) => [file.path, file.hash]));
      const index = await cache.get(INDEX_KEY);
      const kept = index && index.version === 1 && index.files && typeof index.files === 'object' ? index.files : {};
      records = {};
      for (const [path, record] of Object.entries(kept)) {
        if (!inFolders(path) || path.includes('..')) continue;
        if ((shippedHash.get(path) ?? SHIPPED_NONE) !== record.base) continue;
        const target = `${GAME}/${path}`;
        if (record.hash === null) {
          if (exists(target)) Module.FS.unlink(target);
          records[path] = record;
          continue;
        }
        const bytes = await cache.get(BLOB_PREFIX + record.hash);
        if (!(bytes instanceof ArrayBuffer) || digest(new Uint8Array(bytes)) !== record.hash) continue;
        makeTree(target.slice(0, target.lastIndexOf('/')));
        Module.FS.writeFile(target, new Uint8Array(bytes));
        records[path] = record;
      }
      seen = new Map();
      for (const [path, stat] of listAll()) {
        seen.set(path, { ...stat, hash: digest(Module.FS.readFile(`${GAME}/${path}`)) });
      }
      await writeIndex();
      await forgetUnused();
    }

    // Kept bytes no record names any more (an older version of a file).
    async function forgetUnused() {
      const named = new Set(Object.values(records).map((record) => BLOB_PREFIX + record.hash));
      for (const key of (await cache.keys()) ?? []) {
        if (String(key).startsWith(BLOB_PREFIX) && !named.has(key)) await cache.remove(key);
      }
    }

    // What the game wrote or deleted since the last comparison, kept.
    async function compare() {
      if (comparing || !Module.FS) return;
      comparing = true;
      try {
        let changed = false;
        const now = listAll();
        for (const [path, stat] of now) {
          const before = seen.get(path);
          if (before && before.mtime === stat.mtime && before.size === stat.size) continue;
          const bytes = Module.FS.readFile(`${GAME}/${path}`);
          const hash = digest(bytes);
          seen.set(path, { ...stat, hash });
          if (before && before.hash === hash) continue;
          await cache.put(BLOB_PREFIX + hash, bytes.slice().buffer);
          records[path] = { hash, size: bytes.length, base: shippedHash.get(path) ?? SHIPPED_NONE };
          changed = true;
        }
        for (const path of [...seen.keys()]) {
          if (now.has(path)) continue;
          seen.delete(path);
          if (shippedHash.has(path)) records[path] = { hash: null, size: 0, base: shippedHash.get(path) };
          else delete records[path];
          changed = true;
        }
        if (changed) {
          await writeIndex();
          await forgetUnused();
        }
      } catch (error) {
        console.warn('saved files', error);
      } finally {
        comparing = false;
      }
    }

    return { restore, compare, isOwnKey: (key) => key === INDEX_KEY || String(key).startsWith(BLOB_PREFIX) };
  })();

  // Test builds only (verity-build.js, VERITY_TEST_HOOKS): the logs below; the play build keeps nothing.
  const testHooks = self.verityTestHooks === true;
  // Long-task watchdog: every main-thread task over LONG_TASK_MS (the browser's own long-task timing), with when it
  // started on the page's clock and what the game was doing (its last printed line), for the e2e report.
  const LONG_TASK_MS = 200;
  if (testHooks && typeof PerformanceObserver === 'function' &&
      (PerformanceObserver.supportedEntryTypes || []).includes('longtask')) {
    const longTasks = [];
    window.verityLongTasks = longTasks;
    new PerformanceObserver((list) => {
      for (const entry of list.getEntries()) {
        if (entry.duration > LONG_TASK_MS && longTasks.length < 1000) {
          longTasks.push({ start: Math.round(entry.startTime), ms: Math.round(entry.duration),
            last: recent[recent.length - 1] ?? '' });
        }
      }
    }).observe({ type: 'longtask', buffered: true });
  }
  // What the asset store did, for the e2e measurements (tests/e2e/lib/session.mjs mark: steps): every read that
  // went to IndexedDB or the network, with how long the game (cause 'demand') or the prefetch waited.
  const assetLog = [];
  const noteAsset = testHooks ? (row) => assetLog.push(row) : () => {};
  if (testHooks) window.verityAssetLog = assetLog;
  // Every lazy file and bitmap the game asked for, in order, wherever it came from: [path, bitmap id or null, time
  // asked, time answered]. The page's clock (performance.now()) starts when the page opens; verityStartedAt is when
  // the game was started.
  const askedLog = [];
  const noteAsked = testHooks ? (row) => askedLog.push(row) : () => {};
  if (testHooks) window.verityAskedLog = askedLog;
  window.verityStartedAt = null;

  // The network as the game sees it, and what the page does when it falters (the author on eshost, Dec 8 2026: the
  // people around him stopped, he could not stand up, then everything came at once; the server had closed his session
  // for want of its keep-alive's answer). The game reads its server's messages only between two passes of its loop
  // (platform/src/legacy/Forms.cpp), and a pass that draws something new waits for its bitmap here: a request that never
  // answered (a dead connection the browser reused, or the six connections HTTP/1.1 allows a site all busy with the
  // prefetch) held the whole game, and its keep-alive answer, for as long as the browser took to give up.
  // - Every request of the asset store ends: one with no answer, or no new bytes, for STALL_MS is given up (which
  //   closes its connection) and asked once more (fetchBytes).
  // - While the game is connected (Module.verityOnline, WebSocketTransport.cpp), one pass of its loop waits on assets
  //   at most PASS_ASSET_MS in all (forThePass); past it, what is still coming is "could not be got" for the game (a
  //   bitmap not drawn this time), and keeps coming for the next ask. The server's keep-alive comes every 20 s and is
  //   given up on after two unanswered, so the game always answers in time.
  // - The background fetches (the maps a warp leads to, the idle prefetch) take at most one connection each, in small
  //   requests, so the game's own reads find one free.
  // - The network watch (netWatch) shows a note over the page while the network falters, and every episode of it,
  //   and every pass of the loop that took over STALL_RECORD_MS, goes to the stall recorder (window.verityStalls()).
  const STALL_MS = 8000;
  const PASS_ASSET_MS = 10000;
  const MAP_PREFETCH_MS = 15000; // a warp's map prefetch, which the game waits for on its loading screen
  class StallError extends Error {}
  // The requests under way: { url, cause, lastProgress }.
  const requests = new Set();
  // When an asset request last stalled or failed, and when one last completed.
  const assetHealth = { stalledAt: 0, completedAt: 0 };
  async function fetchBytes(url, init = {}, cause = 'demand') {
    for (let attempt = 1; ; attempt += 1) {
      const controller = new AbortController();
      const request = { url, cause, lastProgress: performance.now() };
      let timer = 0;
      const arm = () => {
        request.lastProgress = performance.now();
        clearTimeout(timer);
        timer = setTimeout(() => controller.abort(new StallError(`${url}: nothing for ${STALL_MS} ms`)), STALL_MS);
      };
      requests.add(request);
      arm();
      try {
        const response = await fetch(url, { ...init, signal: controller.signal });
        arm();
        let buffer;
        if (response.body && response.body.getReader) {
          // Read as it comes, so a body that stops is noticed.
          const reader = response.body.getReader();
          const chunks = [];
          let length = 0;
          for (;;) {
            const { done, value } = await reader.read();
            if (done) break;
            arm();
            chunks.push(value);
            length += value.length;
          }
          const bytes = new Uint8Array(length);
          let at = 0;
          for (const chunk of chunks) {
            bytes.set(chunk, at);
            at += chunk.length;
          }
          buffer = bytes.buffer;
        } else {
          buffer = await response.arrayBuffer();
        }
        assetHealth.completedAt = performance.now();
        return { status: response.status, ok: response.ok, buffer };
      } catch (error) {
        const stalled = controller.signal.aborted && controller.signal.reason instanceof StallError;
        if (stalled || error instanceof TypeError) {
          assetHealth.stalledAt = performance.now();
          stallRecorder.note({ kind: stalled ? 'request stalled' : 'request failed', url, cause, attempt,
            error: String(error && error.message) });
        }
        if (!stalled || attempt >= 2) throw stalled ? controller.signal.reason : error;
      } finally {
        clearTimeout(timer);
        requests.delete(request);
      }
    }
  }

  // A wait of the game's, inside a pass of its loop (SdlHost's WaitForWake notes when each pass ends): while the game
  // is connected, all such waits of one pass end within PASS_ASSET_MS (or `limitMs`), with undefined ("could not be
  // got") for what is still coming. The time is checked on a timer and on every socket event (Module.verityTick), so
  // it holds where the browser holds the page's timers back. `label`: what is waited for (the stall recorder).
  const passWaits = new Set();
  const pass = { at: -1, spent: 0 };
  Module.verityTick = () => {
    for (const check of [...passWaits]) check();
  };
  function forThePass(promise, label, limitMs = PASS_ASSET_MS) {
    if (!Module.verityOnline) return promise;
    const passAt = Module.verityLoopWaitAt ?? 0;
    if (pass.at !== passAt) {
      pass.at = passAt;
      pass.spent = 0;
    }
    const left = Math.max(0, limitMs - pass.spent);
    const started = performance.now();
    return new Promise((resolve) => {
      let settled = false;
      let timer = 0;
      const wait = { label, started };
      const finish = (value) => {
        if (settled) return;
        settled = true;
        clearTimeout(timer);
        passWaits.delete(check);
        gameWaits.delete(wait);
        if (pass.at === passAt) pass.spent += performance.now() - started;
        resolve(value);
      };
      const check = () => {
        if (performance.now() - started < left) return;
        stallRecorder.note({ kind: 'gave up waiting', label, ms: Math.round(performance.now() - started) });
        finish(undefined);
      };
      gameWaits.add(wait);
      passWaits.add(check);
      timer = setTimeout(check, left);
      promise.then(finish, (error) => {
        console.error('asset', error);
        finish(undefined);
      });
    });
  }
  // What the game is waiting for now: { label, started }.
  const gameWaits = new Set();

  // The stall recorder: what went wrong, kept for a report (the last RECORDS_KEPT in the browser's storage, under
  // verity-stalls; window.verityStalls() lists them, and each is printed to the console as "[stall] ..."): every pass
  // of the game's loop that took over STALL_RECORD_MS (what it waited for, whether the page was hidden, how many server
  // messages arrived meanwhile), every asset request that stalled or failed, every wait the game gave up, and every
  // episode of the network watch. Nothing is sent anywhere.
  const STALL_RECORD_MS = 1000;
  const RECORDS_KEPT = 50;
  const STALLS_KEY = 'verity-stalls';
  const stallRecorder = (() => {
    let records = [];
    try {
      records = JSON.parse(localStorage.getItem(STALLS_KEY) || '[]');
    } catch {
      records = [];
    }
    const keep = () => {
      try {
        localStorage.setItem(STALLS_KEY, JSON.stringify(records.slice(-RECORDS_KEPT)));
      } catch {
        // storage full or refused: the console has it
      }
    };
    const note = (record) => {
      const full = { at: new Date().toISOString(), hidden: document.hidden, ...record };
      records.push(full);
      if (records.length > RECORDS_KEPT) records = records.slice(-RECORDS_KEPT);
      keep();
      console.warn('[stall]', JSON.stringify(full));
    };
    window.verityStalls = () => records.slice();
    return { note };
  })();

  // The network watch, while the game runs: trouble is
  // - silence: no server message for longer than the connection's usual quiet (twice the longest of nine in
  //   ten gaps of the last minute, at least SILENCE_MIN_MS) and, wherever the game is, past the server's keep-alive
  //   (every 20 s: KEEPALIVE_DUE_MS);
  // - an asset request of the game's that has had nothing for TROUBLE_MS, or one that stalled or failed in the last
  //   ASSET_TROUBLE_MS with none completed since.
  // After TROUBLE_MS of it a note shows over the page ("Network unstable..."), and goes after HEALTHY_MS without it.
  // While the game reconnects (Module.verityReconnecting, Resume.cpp) its own "Reconnecting" box says so instead. A
  // hidden page is not watched (the browser holds its timers, and the server's messages wait for it): the watch starts
  // again TROUBLE_MS after the page is shown.
  const SILENCE_MIN_MS = 5000;
  const KEEPALIVE_DUE_MS = 25000;
  const TROUBLE_MS = 3000;
  const HEALTHY_MS = 2000;
  const ASSET_TROUBLE_MS = 10000;
  const GAPS_WINDOW_MS = 60000;
  function netWatch() {
    const gaps = []; // [arrival time, gap before it]
    let messages = Module.verityMessages || 0;
    let lastMessageAt = performance.now();
    let troubleSince = 0;
    let healthySince = 0;
    let shownAt = 0;
    let episode = null;
    let shownAgainAt = performance.now();
    let loopSlow = null; // the pass of the loop running over STALL_RECORD_MS
    let note = null;
    const showNote = (on) => {
      if (on && !note) {
        note = document.createElement('div');
        note.id = 'network';
        note.setAttribute('role', 'status');
        note.textContent = 'Network unstable, waiting for the server…';
        document.body.appendChild(note);
      }
      if (note) note.hidden = !on;
    };
    window.verityNetworkNote = () => Boolean(note && !note.hidden);
    document.addEventListener('visibilitychange', () => {
      if (!document.hidden) shownAgainAt = performance.now();
    });
    const tick = () => {
      const now = performance.now();
      const count = Module.verityMessages || 0;
      if (count !== messages) {
        gaps.push([now, now - lastMessageAt]);
        messages = count;
        lastMessageAt = now;
        while (gaps.length && gaps[0][0] < now - GAPS_WINDOW_MS) gaps.shift();
      }
      // The loop's passes.
      const loopAt = Module.verityLoopWaitAt ?? now;
      if (now - loopAt > STALL_RECORD_MS) {
        loopSlow ??= { since: loopAt, messages: count, hidden: document.hidden };
        loopSlow.hidden ||= document.hidden;
        loopSlow.waits = [...gameWaits].map((w) => `${w.label} ${Math.round(now - w.started)} ms`);
      } else if (loopSlow) {
        // A hidden page's waits last as long as the browser holds its timers: no stall of the game's.
        if (!loopSlow.hidden) {
          stallRecorder.note({ kind: 'loop stalled', ms: Math.round(loopAt - loopSlow.since),
            messages: count - loopSlow.messages, waited: loopSlow.waits });
        }
        loopSlow = null;
      }
      const online = Boolean(Module.verityOnline) && !Module.verityReconnecting;
      if (!online) lastMessageAt = Math.max(lastMessageAt, now - 1); // a new connection starts the count afresh
      const watched = online && !document.hidden && now - shownAgainAt >= TROUBLE_MS;
      const sorted = gaps.map(([, gap]) => gap).sort((a, b) => a - b);
      const usual = sorted.length >= 10 ? sorted[Math.floor(0.9 * (sorted.length - 1))] : KEEPALIVE_DUE_MS;
      const quiet = now - lastMessageAt;
      const silent = quiet > Math.max(SILENCE_MIN_MS, Math.min(2 * usual, KEEPALIVE_DUE_MS));
      const stuckRequest = [...requests].some((r) => r.cause === 'demand' && now - r.lastProgress >= TROUBLE_MS);
      const assetsFailing = assetHealth.stalledAt > assetHealth.completedAt
        && now - assetHealth.stalledAt < ASSET_TROUBLE_MS;
      const trouble = watched && (silent || stuckRequest || assetsFailing);
      if (trouble) {
        healthySince = 0;
        troubleSince ||= now;
        episode ??= { since: now, silentMs: 0, requests: 0, failing: false };
        episode.silentMs = Math.max(episode.silentMs, Math.round(quiet));
        if (stuckRequest) episode.requests += 1;
        episode.failing ||= assetsFailing;
        if (!shownAt && now - troubleSince >= TROUBLE_MS) shownAt = now;
      } else {
        troubleSince = 0;
        healthySince ||= now;
        if (episode && now - healthySince >= HEALTHY_MS) {
          stallRecorder.note({ kind: 'network unstable', ms: Math.round(healthySince - episode.since),
            shown: Boolean(shownAt), longestSilenceMs: episode.silentMs, stuckRequests: episode.requests > 0,
            assetsFailing: episode.failing, reconnected: !online });
          episode = null;
          shownAt = 0;
        }
      }
      showNote(Boolean(shownAt) && online && !document.hidden);
    };
    setInterval(tick, 250);
  }

  const urlOf = (entry) => `${ASSET_BASE}${entry.path.split('/').map(encodeURIComponent).join('/')}?v=${entry.hash}`;

  // One whole file's bytes: the content cache, else the network (then kept). Concurrent asks share one request.
  const inFlight = new Map();
  function getFile(entry, cause) {
    if (inFlight.has(entry.hash)) {
      if (cause === 'demand') inFlight.get(entry.hash).cause = 'demand';
      return inFlight.get(entry.hash).promise;
    }
    const job = { cause };
    job.promise = (async () => {
      const started = performance.now();
      // config/ belongs to the site (the server that hosts the page writes its own address into setup.ini), so it
      // may differ from the manifest: always fetched fresh, never checked against the size, never kept.
      if (entry.path.startsWith('config/')) {
        const response = await fetchBytes(`${ASSET_BASE}${entry.path}`, { cache: 'no-store' }, job.cause);
        if (!response.ok) throw new Error(`${entry.path}: HTTP ${response.status}`);
        const { buffer } = response;
        const ms = performance.now() - started;
        noteAsset({ path: entry.path, from: 'network', cause: job.cause, at: started, ms });
        return new Uint8Array(buffer);
      }
      const kept = await cache.get(entry.hash);
      if (kept instanceof ArrayBuffer && kept.byteLength === entry.size) {
        const ms = performance.now() - started;
        noteAsset({ path: entry.path, from: 'cache', cause: job.cause, at: started, ms });
        return new Uint8Array(kept);
      }
      const response = await fetchBytes(urlOf(entry), cause === 'prefetch' ? { priority: 'low' } : {}, job.cause);
      if (!response.ok) throw new Error(`${entry.path}: HTTP ${response.status}`);
      const { buffer } = response;
      if (buffer.byteLength !== entry.size) {
        throw new Error(`${entry.path}: ${buffer.byteLength} of ${entry.size} bytes`);
      }
      cache.put(entry.hash, buffer);
      const ms = performance.now() - started;
      noteAsset({ path: entry.path, from: 'network', cause: job.cause, at: started, ms });
      return new Uint8Array(buffer);
    })();
    inFlight.set(entry.hash, job);
    job.promise.finally(() => inFlight.delete(entry.hash)).catch(() => {});
    return job.promise;
  }

  function exists(path) {
    try {
      Module.FS.stat(path);
      return true;
    } catch {
      return false;
    }
  }

  function makeTree(path) {
    const FS = Module.FS;
    let at = '';
    for (const part of path.split('/').filter(Boolean)) {
      at += '/' + part;
      if (!exists(at)) FS.mkdir(at);
    }
  }

  // What the game needs before main, from the moment the page opens: the manifest, the files the game reads itself
  // and the start-up stage's pack. Nothing here needs the wasm runtime.
  async function download() {
    const manifest = await (await fetch(ASSET_BASE + 'verity/manifest.json', { cache: 'no-cache' })).json();
    const byPath = new Map(manifest.files.map((file) => [file.path, file]));
    const stagePack = (name) => {
      const stage = manifest.startup && manifest.startup[name];
      const entry = stage && byPath.get(stage.pack);
      return entry ? { entry, items: stage.entries } : null;
    };
    const menu = stagePack('menu');
    const menuBytes = menu ? getFile(menu.entry, 'start') : null;
    const eager = manifest.files.filter((file) => (!file.lazy || SKIN_INI.test(file.path)) && !file.pack
      && !file.index);
    const total = eager.reduce((sum, file) => sum + file.size, 0);
    let done = 0;
    const kept = new Map();
    // A few at a time: the files are small, the round trips dominate.
    const queue = eager.slice();
    const worker = async () => {
      while (queue.length) {
        const file = queue.shift();
        kept.set(file.path, await getFile(file, 'start'));
        done += file.size;
        say(`Loading game data: ${Math.floor((100 * done) / Math.max(total, 1))}%`);
      }
    };
    await Promise.all([worker(), worker(), worker(), worker(), worker(), worker()]);
    publishSkins(byPath, kept);
    if (menu) menu.bytes = await menuBytes;
    return { manifest, kept, menu, game: stagePack('game') };
  }

  // A theme's ini file (gfx/themes/NAME000.ini): its colours and name are read by the game with the C library
  // (FileThemes::ReadThemeFile), so it comes with the eager files although gfx/ is lazy; its two libraries
  // (NAME001.egf and NAME002.egf, in place of gfx001 and gfx002) are fetched whole when the game opens them.
  const SKIN_INI = /^gfx\/themes\/([^/]{4,})000\.ini$/i;

  // The site's themes for a client that reads them: { file, name } each, the name the theme's own ThemeName= (the
  // file's when it has none), for the settings' theme item (verity-settings.js: window.verityClientSkins and the
  // event verity-client-skins). A theme missing one of its libraries is not offered: the game would refuse it.
  function publishSkins(byPath, kept) {
    if (!CLIENTS[CLIENT_VERSION] || !CLIENTS[CLIENT_VERSION].skins) return;
    const skins = [];
    for (const [path, bytes] of kept) {
      const match = SKIN_INI.exec(path);
      if (!match) continue;
      const base = path.slice(0, -'000.ini'.length);
      if (!byPath.has(`${base}001.egf`) || !byPath.has(`${base}002.egf`)) continue;
      const text = Array.from(bytes, (byte) => String.fromCharCode(byte)).join('');
      const named = /^[ \t]*ThemeName[ \t]*=(.*)$/im.exec(text);
      const name = (named && named[1].trim()) || match[1];
      skins.push({ file: path.slice('gfx/themes/'.length), name });
    }
    // by file, so a theme's variants follow it (synchro, synchromodern)
    skins.sort((a, b) => a.file.localeCompare(b.file));
    window.verityClientSkins = skins;
    window.dispatchEvent(new CustomEvent('verity-client-skins', { detail: { skins } }));
  }

  // The files the game reads itself into /game; placeholders for the rest.
  function placeFiles(manifest, kept) {
    const FS = Module.FS;
    const write = (path, bytes) => {
      const target = `${GAME}/${path}`;
      makeTree(target.slice(0, target.lastIndexOf('/')));
      FS.writeFile(target, bytes);
    };
    for (const [path, bytes] of kept) write(path, bytes);
    for (const file of manifest.files) {
      if (file.lazy && !kept.has(file.path)) write(file.path, new Uint8Array(0));
    }
    // The program file the original sat beside its data (Application->ExeName is .\Endless.exe). The start-up check
    // (FileController::VerifyFiles) looks for it first; without it the check stops there and passes, as when the
    // original was started from another folder, so no missing file would be reported. Only its name is checked.
    write('Endless.exe', new Uint8Array(0));
  }

  // Bytes compressed with deflate-raw (a bitmap in a pack), inflated by the browser. They are written straight into
  // the decompressor: a Blob's stream reads its bytes back through the browser's blob store, which took 0.5 ms a
  // bitmap and up to 25 ms against 0.1 ms written (Chrome, 200 armour bitmaps one after another). A failure surfaces
  // from the reading side.
  async function inflate(bytes) {
    const stream = new DecompressionStream('deflate-raw');
    const writer = stream.writable.getWriter();
    writer.write(bytes).catch(() => {});
    writer.close().catch(() => {});
    return new Uint8Array(await new Response(stream.readable).arrayBuffer());
  }

  // The platform's side (platform/src/asset/Assets.cpp).
  let demandCount = 0;
  let lastDemandAt = 0;
  function installAssetStore(manifest, egfIndex) {
    const lazy = new Map();
    const byPath = new Map();
    for (const file of manifest.files) {
      byPath.set(file.path, file);
      if (file.lazy) lazy.set(`${GAME}/${file.path}`.toLowerCase(), file);
    }
    // compat::ResolvePath keeps a relative path relative (to the working folder, /game).
    const absolute = (path) => {
      const parts = [];
      const full = path.startsWith('/') ? path : `${Module.FS.cwd()}/${path}`;
      for (const part of full.split('/')) {
        if (part === '..') parts.pop();
        else if (part && part !== '.') parts.push(part);
      }
      return `/${parts.join('/')}`.toLowerCase();
    };
    // Per library: its pack's manifest entry and bitmap id -> [offset, size, raw size] in the pack (built on first
    // use); per pack: the whole pack once the game uses the library and it is here, and the bitmaps fetched alone
    // (compressed) before that.
    const libraries = new Map();
    const whole = new Map();
    const wholeChecked = new Set();
    const single = new Map();
    // What came in a start-up pack (plain bytes; the HTTP transfer was compressed): bitmaps by library path and id,
    // lazy files by path. A lazy file is taken once; a bitmap is kept for the visit (bitmap()).
    const fromStartup = new Map();
    // The lazy files the game read (read()), held for the visit up to READ_HELD_BYTES, the least recently read let go
    // first: the game reads a sound again each time it plays it once its own copy is freed (a warp's sound on every
    // warp), and IndexedDB answers a read only after every write queued before it (a map's prefetch keeps each
    // bitmap it fetched: up to 352 ms measured for the warp sound on arrival).
    const READ_HELD_BYTES = 16 * 1024 * 1024;
    const readHeld = new Map();
    let readHeldBytes = 0;
    // `evict` false (the idle prefetch's sounds): held only while there is room, so a file the game read stays.
    const holdRead = (hash, bytes, evict = true) => {
      if (bytes.length > READ_HELD_BYTES / 4) return;
      if (!evict && !readHeld.has(hash) && readHeldBytes + bytes.length > READ_HELD_BYTES) return;
      if (readHeld.has(hash)) {
        readHeld.delete(hash);
        readHeldBytes -= bytes.length;
      }
      readHeld.set(hash, bytes);
      readHeldBytes += bytes.length;
      for (const [oldest, old] of readHeld) {
        if (readHeldBytes <= READ_HELD_BYTES) break;
        readHeld.delete(oldest);
        readHeldBytes -= old.length;
      }
    };
    // The background fetches by path: { bytes } (undefined while coming), handed over once.
    const backgrounds = new Map();
    const libraryOf = (entry) => {
      if (!libraries.has(entry.path)) {
        const indexed = egfIndex[entry.path];
        const pack = indexed && byPath.get(indexed.pack);
        const table = new Map();
        const flat = pack ? indexed.bitmaps : [];
        for (let i = 0; i + 3 < flat.length; i += 4) table.set(flat[i], [flat[i + 1], flat[i + 2], flat[i + 3]]);
        libraries.set(entry.path, { pack, table });
      }
      return libraries.get(entry.path);
    };
    const waiting = async (work) => {
      demandCount += 1;
      try {
        return await work();
      } catch (error) {
        console.error('asset', error);
        return undefined;
      } finally {
        demandCount -= 1;
        lastDemandAt = performance.now();
      }
    };

    // The map prefetch: the listed bitmaps of a library here before the game draws them. Those kept from an earlier
    // visit come from the content cache; the others from the network, high priority, bitmaps that lie close together
    // in the pack in one Range request, a few requests at a time. A failure is only reported: the game's own read
    // asks again.
    const SPAN_GAP = 16 * 1024;
    const SPAN_BYTES = 2 * 1024 * 1024;
    const SPANS_AT_ONCE = 6;
    const BACKGROUND_SPAN_BYTES = 256 * 1024;
    let mapFetches = [];
    async function fetchBitmaps(entry, library, ids, priority = 'high') {
      const { pack, table } = library;
      if (whole.has(pack.hash)) return;
      if (!wholeChecked.has(pack.hash)) {
        wholeChecked.add(pack.hash);
        if (await cache.has(pack.hash)) {
          whole.set(pack.hash, await getFile(pack, 'demand'));
          return;
        }
      }
      const wanted = [];
      for (const id of new Set(ids)) {
        const place = table.get(id);
        const key = `${pack.hash}:${id}`;
        if (place && !single.has(key) && !fromStartup.has(`${entry.path}#${id}`)) wanted.push({ id, key, place });
      }
      const kept = await Promise.all(wanted.map(({ key }) => cache.get(key)));
      const missing = wanted.filter(({ key, place }, at) => {
        if (!(kept[at] instanceof ArrayBuffer) || kept[at].byteLength !== place[1]) return true;
        single.set(key, new Uint8Array(kept[at]));
        return false;
      });
      missing.sort((a, b) => a.place[0] - b.place[0]);
      // In the background (the maps a warp leads to), small requests on one connection: the game's own reads find
      // the others free, and wait behind at most one small one.
      const background = priority !== 'high';
      const spanBytes = background ? BACKGROUND_SPAN_BYTES : SPAN_BYTES;
      const spans = [];
      for (const bitmap of missing) {
        const [offset, size] = bitmap.place;
        const last = spans[spans.length - 1];
        if (last && offset - last.end <= SPAN_GAP && offset + size - last.start <= spanBytes) {
          last.end = Math.max(last.end, offset + size);
          last.bitmaps.push(bitmap);
        } else {
          spans.push({ start: offset, end: offset + size, bitmaps: [bitmap] });
        }
      }
      const fetchSpan = async (span) => {
        const started = performance.now();
        const response = await fetchBytes(urlOf(pack),
          { headers: { Range: `bytes=${span.start}-${span.end - 1}` }, priority },
          priority === 'high' ? 'map' : 'prefetch');
        const { buffer } = response;
        if (response.status === 200 && buffer.byteLength === pack.size) {
          cache.put(pack.hash, buffer);
          whole.set(pack.hash, new Uint8Array(buffer));
          return;
        }
        if (response.status !== 206 || buffer.byteLength !== span.end - span.start) {
          const got = `HTTP ${response.status}, ${buffer.byteLength} bytes`;
          throw new Error(`${pack.path} ${span.start}-${span.end}: ${got}`);
        }
        for (const { key, place } of span.bitmaps) {
          const bytes = buffer.slice(place[0] - span.start, place[0] - span.start + place[1]);
          single.set(key, new Uint8Array(bytes));
          cache.put(key, bytes);
        }
        noteAsset({ path: `${entry.path}#${span.bitmaps.length}`, from: 'range',
          cause: priority === 'high' ? 'map' : 'neighbour', at: started, ms: performance.now() - started });
      };
      const queue = spans.slice();
      const worker = async () => {
        while (queue.length) {
          const span = queue.shift();
          try {
            await fetchSpan(span);
          } catch (error) {
            console.warn('map prefetch', error);
          }
        }
      };
      await Promise.all(Array.from({ length: Math.min(background ? 1 : SPANS_AT_ONCE, spans.length) }, worker));
    }

    // The maps the current one warps to: their bitmaps by library from the map index (verity-assets
    // --map-index; none without it), one map after another at low priority, each only while the game is not waiting
    // for a read of its own. The npcs and items there are the server's and not known until the player arrives.
    const indexEntry = manifest.files.find((file) => file.index);
    let mapIndex = null;
    const neighboursAsked = new Set();
    let neighbourChain = Promise.resolve();
    const libraryPath = (number) => `${GAME}/gfx/gfx${String(number).padStart(3, '0')}.egf`;
    function fetchNeighbours(maps) {
      if (!indexEntry) return;
      mapIndex ??= getFile(indexEntry, 'prefetch').then((bytes) => JSON.parse(new TextDecoder().decode(bytes)))
        .catch((error) => {
          console.warn('map index', error);
          return {};
        });
      for (const map of maps) {
        if (neighboursAsked.has(map)) continue;
        neighboursAsked.add(map);
        neighbourChain = neighbourChain.then(async () => {
          const bitmaps = (await mapIndex)[map]?.bitmaps ?? {};
          for (const [number, ids] of Object.entries(bitmaps)) {
            while (demandCount > 0 || mapFetches.length > 0) await pause(100);
            const entry = lazy.get(libraryPath(number));
            const library = entry && libraryOf(entry);
            if (!library || !library.pack) continue;
            try {
              await fetchBitmaps(entry, library, ids, 'low');
            } catch (error) {
              console.warn('neighbour prefetch', error);
            }
          }
        });
      }
    }

    // A whole library for the idle prefetch (WHOLE_LIBRARIES): its pack, kept in IndexedDB as one record under its
    // hash (one low-priority request the first time, one read on a later visit), held in memory for this visit, so
    // the game's draws of its bitmaps wait for neither the network nor IndexedDB. The bitmaps of it kept alone
    // before are dropped once the game runs (forgetOldFiles).
    async function holdWholeLibrary(path) {
      const entry = lazy.get(`${GAME}/${path}`.toLowerCase());
      const library = entry && libraryOf(entry);
      if (!library || !library.pack) return;
      const { pack } = library;
      if (whole.has(pack.hash)) return;
      const bytes = await getFile(pack, 'prefetch');
      whole.set(pack.hash, bytes);
      wholeChecked.add(pack.hash);
    }

    Module.verityAssets = {
      // A whole lazy file (sounds, music, fonts, a library outside the index); null for any other path (the file
      // system has it), undefined when it could not be fetched.
      async read(path) {
        const entry = lazy.get(absolute(path));
        if (!entry) return null;
        noteAsked([entry.path, null, performance.now()]);
        const early = fromStartup.get(entry.path);
        if (early) {
          fromStartup.delete(entry.path);
          if (early.length === entry.size) return early;
        }
        const held = readHeld.get(entry.hash);
        if (held) {
          holdRead(entry.hash, held);
          return held;
        }
        return forThePass(waiting(async () => {
          const bytes = await getFile(entry, 'demand');
          holdRead(entry.hash, bytes);
          return bytes;
        }), entry.path);
      },
      // A lazy file got without the game waiting (platform/src/legacy/DirectMusic.cpp: the music bank, when music
      // first plays): background() starts it, fetched() is its bytes once here, undefined while coming, false when
      // it could not be got, null for a path that is not lazy (the file system has it). A file already taken can be
      // started again (the music going back from the player's gm.dls to the bank); it comes from the content cache.
      background(path) {
        const entry = lazy.get(absolute(path));
        if (!entry || (backgrounds.has(entry.path) && !backgrounds.get(entry.path).taken)) return;
        const job = { bytes: undefined };
        backgrounds.set(entry.path, job);
        getFile(entry, 'background').then((bytes) => { job.bytes = bytes; }, (error) => {
          console.error('asset', error);
          job.bytes = false;
        });
      },
      fetched(path) {
        const entry = lazy.get(absolute(path));
        if (!entry) return null;
        const job = backgrounds.get(entry.path);
        if (!job) return false;
        if (job.bytes) backgrounds.set(entry.path, { bytes: false, taken: true });
        return job.bytes;
      },
      isBitmapLibrary(path) {
        const entry = lazy.get(absolute(path));
        return Boolean(entry && libraryOf(entry).pack);
      },
      // One bitmap of an indexed library, inflated from its pack: the whole pack when it is here (memory, then
      // IndexedDB), else the bitmap alone with a Range request. null when the library has no such bitmap, undefined
      // when it could not be fetched.
      async bitmap(path, id) {
        const entry = lazy.get(absolute(path));
        const library = entry && libraryOf(entry);
        const place = library && library.table.get(id);
        if (!place) return null;
        noteAsked([entry.path, id, performance.now()]);
        // Kept, not taken once: a map's prefetch asks again for the tiles the start-up set brought (on a later refresh
        // of the map, or the warp back to it), and the game reads a tile again after it freed one not drawn for a
        // while; taken, each was a Range request the game waited on. The set's bytes stay held as long as any of its
        // bitmaps is untaken anyway (one buffer).
        const early = fromStartup.get(`${entry.path}#${id}`);
        if (early && early.length === place[2]) return early;
        const { pack } = library;
        const [offset, size, rawSize] = place;
        const check = (bytes) => {
          if (bytes.length !== rawSize) {
            throw new Error(`${entry.path} bitmap ${id}: ${bytes.length} of ${rawSize} bytes`);
          }
          return bytes;
        };
        const held = whole.get(pack.hash);
        if (held) return inflate(held.subarray(offset, offset + size)).then(check);
        const key = `${pack.hash}:${id}`;
        if (single.has(key)) return inflate(single.get(key)).then(check);
        return forThePass(waiting(async () => {
          const started = performance.now();
          if (!wholeChecked.has(pack.hash)) {
            wholeChecked.add(pack.hash);
            // A whole pack an earlier version of the page kept (it downloaded packs in the background).
            if (await cache.has(pack.hash)) {
              const bytes = await getFile(pack, 'demand');
              whole.set(pack.hash, bytes);
              return check(await inflate(bytes.subarray(offset, offset + size)));
            }
          }
          const kept = await cache.get(key);
          if (kept instanceof ArrayBuffer && kept.byteLength === size) {
            single.set(key, new Uint8Array(kept));
            return check(await inflate(single.get(key)));
          }
          const response = await fetchBytes(urlOf(pack),
            { headers: { Range: `bytes=${offset}-${offset + size - 1}` } }, 'demand');
          const { buffer } = response;
          let bytes;
          if (response.status === 200 && buffer.byteLength === pack.size) {
            // A server without ranges sent the whole pack: keep it.
            cache.put(pack.hash, buffer);
            whole.set(pack.hash, new Uint8Array(buffer));
            bytes = new Uint8Array(buffer, offset, size);
          } else if (response.status === 206 && buffer.byteLength === size) {
            bytes = new Uint8Array(buffer);
            single.set(key, bytes);
            cache.put(key, buffer);
          } else {
            const got = `HTTP ${response.status}, ${buffer.byteLength} of ${size} bytes`;
            throw new Error(`${pack.path} bitmap ${id}: ${got}`);
          }
          const inflated = check(await inflate(bytes));
          const ms = performance.now() - started;
          noteAsset({ path: `${entry.path}#${id}`, from: 'range', cause: 'demand', at: started, ms });
          return inflated;
        }), `${entry.path}#${id}`);
      },
      // client/adapt/MapPrefetch.cpp: starts getting a library's bitmaps here; prefetched() waits for all started.
      prefetch(path, ids) {
        const entry = lazy.get(absolute(path));
        const library = entry && libraryOf(entry);
        if (!library || !library.pack) return;
        mapFetches.push(waiting(() => fetchBitmaps(entry, library, ids)));
      },
      async prefetched() {
        const started = performance.now();
        await forThePass(Promise.all(mapFetches), 'map prefetch', MAP_PREFETCH_MS);
        mapFetches = [];
        if (testHooks) (window.verityMapPrefetches ??= []).push({ at: started, ms: performance.now() - started });
      },
      // The maps the current one warps to: their bitmaps next, at low priority (fetchNeighbours).
      neighbours(maps) {
        fetchNeighbours(maps);
      },
      // A start-up pack arrived: its bitmaps and files are answered from it.
      addStartup(items, bytes) {
        for (const [path, id, offset, size] of items) {
          fromStartup.set(id < 0 ? path : `${path}#${id}`, bytes.subarray(offset, offset + size));
        }
      },
    };
    // The game's reads are one at a time (its call waits), so the row a read added is the last one.
    for (const name of testHooks ? ['read', 'bitmap'] : []) {
      const answer = Module.verityAssets[name];
      Module.verityAssets[name] = async (...args) => {
        const before = askedLog.length;
        const result = await answer(...args);
        if (askedLog.length > before) askedLog[askedLog.length - 1][3] = performance.now();
        return result;
      };
    }
    // Single bitmaps of a library that is not fetched whole, for the idle prefetch (WINDOW_BITMAPS): kept and held as
    // a map's are.
    async function holdBitmaps(path, ids) {
      const entry = lazy.get(`${GAME}/${path}`.toLowerCase());
      const library = entry && libraryOf(entry);
      if (library && library.pack) await fetchBitmaps(entry, library, ids, 'low');
    }
    // A lazy file the idle prefetch got (a sound): held as one the game read, while there is room (holdRead).
    const holdFile = (entry, bytes) => holdRead(entry.hash, bytes, false);
    return { wholeLibrary: holdWholeLibrary, bitmaps: holdBitmaps, file: holdFile };
  }

  // The idle prefetch: first the graphics libraries no map holds, whole (WHOLE_LIBRARIES), then the sounds and music
  // (a whole file each; the game's own read of one would wait for the network while it plays), one at a time, low
  // priority, only while the game is not waiting for a read, so it never competes with a first use. The map
  // libraries are never downloaded whole: a map's bitmaps come with the map, those of the maps it warps to after it
  // (the author's decision, docs/client/ARCHITECTURE.md, asset loading). The order of the files: the client's
  // soundsFirst (CLIENTS), then the rest. Each is held in memory once here (while it fits under READ_HELD_BYTES), so
  // the game's first play of it reads neither the network nor IndexedDB.
  // The libraries the game draws from whenever something new comes into view, in the order a player meets them: a
  // player who warps in or walks into view (the bodies, then the male and female hair, boots, armour, hats, weapons
  // and shields: Players::LoadPendingGraphics builds every sprite sheet of a new figure in one pass of the loop), the
  // items (a locker, shop, chest or trade window full of unseen items draws them all at once), the npcs (a kind the
  // map's prefetch did not see), the spell and warp effects, the shadows, the map icons, the visual documents, and
  // the in-game interface (each window's art, the first time it opens). Read one at a time, each bitmap cost the game
  // a round trip it waited on (about 43 ms to a server across the country), a new figure a dozen of them at once.
  // 6.2 MB in all for 0.3.29K's data, fetched once and kept. Last the menu's interface (gfx001, 2.3 MB for 0.3.29K),
  // for the next visit: the menu draws a background and artwork picked at random each visit and changed while it
  // shows (both clients' Gfx_menu.cpp and Gfxprotection.cpp: random(7) + 130, random(4) + 141, random(8) + 161),
  // and the start-up set holds only those of the session it was measured in, so the others were a round trip each
  // before the game, on every visit (968 ms measured).
  const WHOLE_LIBRARIES = [8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 23, 21, 24, 22, 25, 26, 2, 1]
    .map((number) => `gfx/gfx${String(number).padStart(3, '0')}.egf`);
  // Window art kept in a map library: the item slot's frame, bitmap 100 of the map tiles (TileBitmap_ItemSlot, both
  // clients' Gfxprotection.cpp: the shop, trade, chest and crafter windows load it as they open). It came with no
  // map, so it was a round trip the first time a locker or shop opened.
  const WINDOW_BITMAPS = [['gfx/gfx003.egf', [100]]];
  const MUSIC_BANK_FOLDER = 'verity/music/';
  function prefetchOrder(entries) {
    const rank = (path) => {
      const at = SOUNDS_FIRST.findIndex((prefix) => path.startsWith(prefix));
      return at < 0 ? SOUNDS_FIRST.length : at;
    };
    return entries.slice().sort((a, b) => rank(a.path) - rank(b.path) || a.path.localeCompare(b.path));
  }

  function idle() {
    return new Promise((resolve) => {
      if (window.requestIdleCallback) requestIdleCallback(() => resolve(), { timeout: 1000 });
      else setTimeout(resolve, 50);
    });
  }

  // The prefetch waits for the game to go quiet: no read of its own for this long (start-up and a new screen read
  // in bursts), and steps aside while one is waiting.
  const QUIET_MS = 1500;
  const pause = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
  async function quiet() {
    for (;;) {
      if (demandCount === 0 && performance.now() - lastDemandAt >= QUIET_MS) return;
      await pause(demandCount > 0 ? 100 : Math.max(50, QUIET_MS - (performance.now() - lastDemandAt)));
    }
  }

  async function prefetch(manifest, store) {
    // The lazy files the platform reads whole: not the graphics libraries (packed: their bitmaps come one by one).
    const packed = new Set(Object.keys(manifest.egfIndex));
    // Nor the music synthesizer's bank: it comes when music first plays (background), never with music off.
    const queue = prefetchOrder(manifest.files.filter((file) => file.size > 0 && file.lazy && !packed.has(file.path)
      && !file.path.startsWith('gfx/') && !file.path.startsWith(MUSIC_BANK_FOLDER)));
    lastDemandAt = performance.now();
    for (const path of WHOLE_LIBRARIES) {
      await quiet();
      await idle();
      try {
        await store.wholeLibrary(path);
      } catch (error) {
        console.warn('prefetch', error);
      }
    }
    for (const [path, ids] of WINDOW_BITMAPS) {
      await quiet();
      await idle();
      await store.bitmaps(path, ids);
    }
    while (queue.length) {
      await quiet();
      await idle();
      const entry = queue.shift();
      try {
        // From IndexedDB when kept (a later visit), else the network; then held, so the game's first play of it
        // reads neither.
        store.file(entry, await getFile(entry, 'prefetch'));
      } catch (error) {
        console.warn('prefetch', error);
      }
    }
  }

  // Records of hashes no file has any more (an older manifest's), removed once the game runs.
  async function forgetOldFiles(manifest) {
    const wanted = new Set(manifest.files.map((file) => file.hash));
    const keys = (await cache.keys()) ?? [];
    const held = new Set(keys);
    for (const key of keys) {
      if (savedFiles.isOwnKey(key)) continue;
      const hash = String(key).split(':')[0];
      if (!wanted.has(hash) || (hash !== key && held.has(hash))) await cache.remove(key);
    }
  }

  // setup.ini is the site's, every line of it: the game only reads it (Config::LoadSettings) and never writes it. So
  // each visit takes the site's file (always fetched fresh) whole, and the game's own parser reads it as the original
  // did, whatever the case or spacing of its lines. A copy kept from an earlier visit could only be stale: a server
  // that moved (a new port, a new host) would never be found again from this browser (docs/client/SETUP_INI.md). The
  // settings the player changed in game (sound, music, filter...) are kept apart, in the browser's storage, and put
  // into it before the game reads it (verity-game-settings.js).
  const SITE_FILES = ['setup.ini'];
  const SETUP_INI = 'setup.ini';

  // config/ lives in /persist: the shipped files seed it once, then the client's own writes are kept (friends.ini and
  // ignore.ini, which the game writes); the site's files are replaced on every visit.
  function linkPersistentConfig() {
    const FS = Module.FS;
    const shipped = `${GAME}/config`;
    const kept = `${PERSIST}/config`;
    const playerSettings = window.verityGameSettings ? window.verityGameSettings.forClient(CLIENT_VERSION) : null;
    makeTree(kept);
    if (exists(shipped)) {
      for (const name of FS.readdir(shipped)) {
        if (name === '.' || name === '..') continue;
        const keptFile = `${kept}/${name}`;
        let shippedBytes = FS.readFile(`${shipped}/${name}`);
        if (playerSettings && name.toLowerCase() === SETUP_INI) {
          // A client that reads themes: the player's (verity-settings.js) goes in with the settings kept from the game.
          const skins = CLIENTS[CLIENT_VERSION] && CLIENTS[CLIENT_VERSION].skins;
          const theme = skins && window.verityTheme ? window.verityTheme.setupIni() : {};
          shippedBytes = playerSettings.apply(shippedBytes, theme);
        }
        if (!exists(keptFile) || SITE_FILES.includes(name.toLowerCase())) FS.writeFile(keptFile, shippedBytes);
        FS.unlink(`${shipped}/${name}`);
      }
      FS.rmdir(shipped);
    }
    FS.symlink(kept, shipped);
  }

  function syncPersist(populate) {
    return new Promise((resolve, reject) => {
      Module.FS.syncfs(populate, (error) => (error ? reject(error) : resolve()));
    });
  }

  // Browsers start an AudioContext suspended until the page has had a user gesture. SDL's audio keeps feeding the
  // mixer silently meanwhile (SDL_emscriptenaudio.c, its silence timer), so the music the original started at the
  // menu is at its own position when the sound comes on: the first pointer press, key or touch anywhere resumes the
  // context. The listener only resumes; the event goes on to the game as it would anyway (a first click on Play Game
  // opens the login form).
  function unlockSound() {
    const types = ['pointerdown', 'keydown', 'touchstart'];
    const unlock = () => {
      const context = Module.SDL3 && Module.SDL3.audioContext;
      if (!context) return;
      if (context.state !== 'running') context.resume().catch(() => {});
      for (const type of types) removeEventListener(type, unlock, true);
    };
    for (const type of types) addEventListener(type, unlock, { capture: true, passive: true });
  }

  // Ctrl+V pastes the clipboard into an empty chat line (Sys_keyboard.cpp reads the clipboard while it sees Ctrl and
  // V down). SDL's web port has no clipboard of its own and cancels a key with Ctrl, so the browser's paste never
  // comes. Instead a real Ctrl+V (or Cmd+V) is held back here: the page reads the clipboard (the browser may ask the
  // player once), keeps its text for the platform (Module.verityClipboardText, SdlHost::ClipboardText), and only then
  // passes V's press on to the game, with every key that came meanwhile after it in order. Without the clipboard API,
  // its permission or an answer within PASTE_WAIT_MS the text is empty and the game types nothing, as the original
  // did with an empty clipboard. The page cannot tell whether the game's chat line has the focus, so every Ctrl+V
  // reads the clipboard; the game itself pastes only into an empty chat line. The passed-on keys reach the platform
  // as one late batch, which KeyPacing spreads over the ticks in order like any input that arrives late.
  function bridgePaste() {
    const PASTE_WAIT_MS = 300;
    let clipboardText = '';
    Module.verityClipboardText = () => clipboardText;
    let held = null;
    const replay = (event) => {
      const copy = new KeyboardEvent(event.type, {
        key: event.key, code: event.code, location: event.location, repeat: event.repeat, ctrlKey: event.ctrlKey,
        shiftKey: event.shiftKey, altKey: event.altKey, metaKey: event.metaKey, bubbles: true, cancelable: true,
      });
      Object.defineProperty(copy, 'keyCode', { value: event.keyCode });
      Object.defineProperty(copy, 'which', { value: event.which });
      canvas.dispatchEvent(copy);
    };
    const onKey = (event) => {
      if (!event.isTrusted) return;
      if (held) {
        held.push(event);
        event.stopImmediatePropagation();
        event.preventDefault();
        return;
      }
      const paste = event.type === 'keydown' && event.code === 'KeyV' && !event.repeat &&
        (event.ctrlKey || event.metaKey) && navigator.clipboard && navigator.clipboard.readText;
      if (!paste) return;
      held = [event];
      event.stopImmediatePropagation();
      event.preventDefault();
      // The keys never wait longer than PASTE_WAIT_MS: a permission prompt or paste popup the player has not
      // answered, or a refusal, passes them on with an empty clipboard, and a late answer is dropped.
      let settled = false;
      const release = (text) => {
        if (settled) return;
        settled = true;
        clipboardText = text;
        const events = held;
        held = null;
        for (const each of events) replay(each);
      };
      setTimeout(() => release(''), PASTE_WAIT_MS);
      navigator.clipboard.readText().then((text) => release(String(text)), () => release(''));
    };
    addEventListener('keydown', onKey, true);
    addEventListener('keyup', onKey, true);
  }

  // The client's persistent folder. IDBFS names its IndexedDB database after the mount point, so each client mounts
  // its own: 0.0.28 at /persist, 1.0.0's database, and 0.3.29K at /persist-0.3.29k, linked from /persist. The program
  // and this loader only ever name /persist (platform/src/legacy/RegistryClipboard.cpp, linkPersistentConfig), and
  // the two pages on one site keep their settings, friends and registry apart.
  function mountPersist(FS, mountPoint) {
    makeTree(mountPoint);
    FS.mount(Module.IDBFS, {}, mountPoint);
    if (mountPoint !== PERSIST) FS.symlink(mountPoint, PERSIST);
  }

  async function start() {
    window.verityStartedAt = performance.now();
    netWatch();
    try {
      say('Loading the client...');
      await runtime;
      await buildKnown;
      // The site's path for the game server's WebSocket (verity-site.json "server.path", verity-site.js), read by
      // the platform on every connect (WebSocketTransport.cpp); "/" on a page without the site's settings.
      const site = window.veritySite ? await window.veritySite : null;
      Module.verityServerPath = site ? site.server.path : '/';
      // The 0.3.29K client's fixes (verity-site.json "fixes"), read by the game as it plays (client/adapt/Fixes.cpp);
      // every one off on a page without the site's settings.
      Module.verityFixes = site ? { ...site.fixes } : {};
      const FS = Module.FS;
      mountPersist(FS, (await chosen).persist);
      await syncPersist(true);
      const { manifest, kept, menu, game } = await downloading;
      placeFiles(manifest, kept);
      await savedFiles.restore(manifest).catch((error) => console.warn('saved files', error));
      const index = kept.get(EGF_INDEX);
      const egfIndex = index ? JSON.parse(new TextDecoder().decode(index)) : {};
      manifest.egfIndex = egfIndex;
      const store = installAssetStore(manifest, egfIndex);
      if (menu) Module.verityAssets.addStartup(menu.items, menu.bytes);
      if (game) {
        // The next stage's set, while the player is on the menu.
        getFile(game.entry, 'urgent')
          .then((bytes) => Module.verityAssets.addStartup(game.items, bytes))
          .catch((error) => console.warn('startup pack', error));
      }
      linkPersistentConfig();
      let syncing = false;
      const sync = () => {
        savedFiles.compare();
        if (syncing) return;
        syncing = true;
        syncPersist(false).catch((error) => console.error('persist', error)).finally(() => { syncing = false; });
      };
      setInterval(sync, SYNC_INTERVAL_MS);
      addEventListener('pagehide', sync);
      startPanel.hidden = true;
      canvas.focus();
      unlockSound();
      bridgePaste();
      // Under JSPI main returns a promise: a trap or an exception that leaves it rejects it.
      const running = Module.callMain([GAME]);
      if (running && typeof running.then === 'function') running.catch((error) => gameStopped('trap', error));
      if (PREFETCH) prefetch(manifest, store).then(() => forgetOldFiles(manifest));
      else forgetOldFiles(manifest);
    } catch (error) {
      say(`Could not start: ${error.message}`);
      console.error(error);
    }
  }

  // The game waits for the network and for its files inside its own calls, through WebAssembly's JavaScript Promise
  // Integration (JSPI): Chrome and Edge 137, Firefox 153 and Safari 27 on (Chrome, Edge and Firefox tested: e2e with
  // VERITY_BROWSER_ENGINE=firefox). A browser without it could not run the
  // program (it stopped on the loading screen), so it is told so before anything downloads; window.Module stays, with
  // no program behind it, for the page's other scripts. A feature test, not the browser's name: a browser that adds
  // JSPI later runs the game with no change here.
  const canRunGame = typeof WebAssembly === 'object' && typeof WebAssembly.Suspending === 'function'
    && typeof WebAssembly.promising === 'function';
  if (!canRunGame) {
    const heading = document.createElement('strong');
    heading.className = 'title';
    heading.textContent = "This browser can't run the game yet.";
    status.replaceChildren(heading, document.createElement('br'),
      'Please play in a current Chrome, Microsoft Edge or Firefox. Safari 27 or later also has what it needs.');
    startPanel.classList.add('stopped', 'unsupported');
    startPanel.hidden = false;
    return;
  }

  // The page, its scripts, the wasm and the manifest from a service worker's cache when the page is a secure context
  // (https or localhost; a LAN address over http is not one), so a second visit starts without the network.
  if (window.isSecureContext && 'serviceWorker' in navigator) {
    navigator.serviceWorker.register('verity-sw.js').catch((error) => console.warn('service worker', error));
  }

  // The site's client. verity-site.js comes after this script in the page, so its settings are there once the
  // document is parsed; they always arrive (the shipped ones when the file cannot be read).
  async function siteClient() {
    if (!window.veritySite && document.readyState === 'loading') {
      await new Promise((resolve) => document.addEventListener('DOMContentLoaded', resolve, { once: true }));
    }
    const site = window.veritySite ? await window.veritySite : null;
    const version = site && site.client ? site.client.version : null;
    const client = Object.hasOwn(CLIENTS, version ?? '') ? CLIENTS[version] : DEFAULT_CLIENT;
    ASSET_BASE = client.assets;
    CACHE_DB = client.cache;
    SOUNDS_FIRST = client.soundsFirst;
    CLIENT_VERSION = client === DEFAULT_CLIENT ? '0.0.28' : version;
    return client;
  }
  const chosen = siteClient();
  // The site's client's assets folder, for the check for a newer build (verity-update.js).
  window.verityAssetBase = chosen.then((client) => client.assets);
  const downloading = chosen.then(download);
  downloading.catch((error) => say(`Could not load the game data: ${error.message}`));
  start();
  chosen.then((client) => {
    const script = document.createElement('script');
    script.src = client.script;
    document.body.appendChild(script);
  });
})();
