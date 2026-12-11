// Unit test of client/web/verity-loader.js's idle prefetch of whole graphics libraries: once the game runs, the
// libraries a figure, a window or an effect draws from as it first appears (the characters' bodies and paperdoll
// gear, the items, the npcs, the effects, the in-game interface and the rest that no map holds) come whole, each pack
// in one low-priority request, in that order, before any sound, and each is kept in IndexedDB as one record. A
// player who warps in with gear not seen before, an npc of a new kind, a spell's effect or a locker full of unseen
// items is then drawn from the page's memory: no round trip, and no IndexedDB read, while the game waits. The map
// libraries are never fetched whole (they come with their map, ADAPTATIONS A013); of them only the item slot the
// shop, trade, chest and crafter windows draw (gfx003 #100) comes after the libraries, alone. A second visit fetches
// no pack and reads each library once from IndexedDB; a map's prefetch asks IndexedDB for nothing it never kept (a
// read waits behind every write before it). The loader runs in a node vm with a stub page, a stub file system, an
// in-memory IndexedDB and a network that answers from the test's own synthetic assets, under a fake clock (a timer
// fires at once and moves the page's clock on by its delay), as far as the end of its idle prefetch.
// Run: node --test tests/e2e/unit/library-prefetch.test.mjs
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';
import { deflateRawSync } from 'node:zlib';

const SCRIPT = resolve(dirname(fileURLToPath(import.meta.url)), '../../../client/web/verity-loader.js');
const SOURCE = readFileSync(SCRIPT, 'utf8');

// Libraries of two bitmaps each, packed as verity-assets packs them (each bitmap raw deflate on its own), and a
// sound: the assets of a 0.0.28 site.
function bitmap(id) {
  return Uint8Array.from({ length: 300 + id }, (_, at) => (id * 7 + at) % 251);
}
function library(number, ids = [101, 102]) {
  const padded = String(number).padStart(3, '0');
  const parts = ids.map((id) => ({ id, raw: bitmap(id), packed: deflateRawSync(bitmap(id)) }));
  const pack = Buffer.concat(parts.map((part) => part.packed));
  const flat = [];
  let offset = 0;
  for (const part of parts) {
    flat.push(part.id, offset, part.packed.length, part.raw.length);
    offset += part.packed.length;
  }
  return { number, path: `gfx/gfx${padded}.egf`, packPath: `verity/egf/gfx${padded}.pack`, pack, flat,
    hash: `pack${number}` };
}
// The order the prefetch takes them in: what a player warping in draws (the bodies, then the male and female hair,
// boots, armour, hats, weapons and shields), the items, the npcs, the effects, the shadows, the map icons, the visual
// documents, the in-game interface (its windows' art), and last the menu's (its art picked at random each visit).
const WHOLE = [8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 23, 21, 24, 22, 25, 26, 2, 1].map((n) => library(n));
// The map libraries: never whole. The map tiles hold the item slot's frame (bitmap 100), which the shop, trade, chest
// and locker windows draw: it comes alone, after the whole libraries.
const NEVER = [3, 4, 5, 6, 7].map((n) => library(n, n === 3 ? [100, 101, 102] : [101, 102]));
const LIBRARIES = [...WHOLE, ...NEVER];
const byNumber = (n) => LIBRARIES.find((lib) => lib.number === n);
const SOUND = Buffer.from('RIFF a sound');
const EGF_INDEX = Buffer.from(JSON.stringify(Object.fromEntries(LIBRARIES.map((lib) =>
  [lib.path, { pack: lib.packPath, bitmaps: lib.flat }]))));
// A site's files with the sounds `sounds` (paths, each its own bytes): the files served and the manifest.
function siteOf(sounds) {
  const served = new Map([
    ['verity/egf-index.json', { bytes: EGF_INDEX, hash: 'index' }],
    ...LIBRARIES.map((lib) => [lib.packPath, { bytes: lib.pack, hash: lib.hash, pack: true }]),
    ...LIBRARIES.map((lib) => [lib.path, { bytes: Buffer.alloc(4000), hash: `library${lib.number}`, lazy: true }]),
    ...sounds.map((path) => [path, { bytes: path === SOUND_PATH ? SOUND : Buffer.from(`RIFF ${path}`),
      hash: `sound ${path}`, lazy: true }]),
  ]);
  const manifest = {
    files: [...served].map(([path, file]) => ({ path, size: file.bytes.length, hash: file.hash,
      ...(file.lazy ? { lazy: true } : {}), ...(file.pack ? { pack: true } : {}) })),
  };
  return { served, manifest };
}
const SOUND_PATH = 'sfx/sfx002.wav';

// An in-memory IndexedDB with what the loader uses: open (with its upgrade), one object store, get, count, put,
// getAllKeys and delete. Its databases outlive a page, as a browser's do, and a record read is the page's own copy
// (`copy`), as a browser's structured clone is. `reads` counts every get.
function fakeIndexedDB(databases, copy, reads) {
  const later = (request, result) => setImmediate(() => {
    request.result = result;
    request.onsuccess?.();
  });
  const storeOf = (records) => ({
    get: (key) => {
      reads.count += 1;
      const request = {};
      later(request, copy(records.get(key)));
      return request;
    },
    count: (key) => {
      const request = {};
      later(request, key === undefined ? records.size : Number(records.has(key)));
      return request;
    },
    put: (value, key) => { const request = {}; records.set(key, value); later(request, key); return request; },
    getAllKeys: () => { const request = {}; later(request, [...records.keys()]); return request; },
    delete: (key) => { const request = {}; records.delete(key); later(request, undefined); return request; },
  });
  const databaseOf = (records) => ({
    transaction: () => ({ objectStore: () => storeOf(records) }),
    createObjectStore() {},
    close() {},
  });
  return {
    open(name) {
      const request = {};
      setImmediate(() => {
        if (!databases.has(name)) {
          let aborted = false;
          request.result = databaseOf(new Map());
          request.transaction = { abort: () => { aborted = true; } };
          request.onupgradeneeded?.();
          if (aborted) {
            request.onerror?.();
            return;
          }
          databases.set(name, new Map());
        }
        request.result = databaseOf(databases.get(name));
        request.onsuccess?.();
      });
      return request;
    },
    deleteDatabase: (name) => databases.delete(name),
  };
}

// The loader on a page with the assets above and the IndexedDB `databases`, until its idle prefetch has fetched the
// sound (the last thing it fetches): every request it made, [url, Range header, priority], in order, the page's
// Module for the asset store's own calls, and the count of IndexedDB reads so far.
// `version`: the site's client (0.0.28 by default); `sounds`: its sound files (one, SOUND, by default).
async function loaderOf(databases, { version = '0.0.28', sounds = [SOUND_PATH] } = {}) {
  const { served: SERVED, manifest: MANIFEST } = siteOf(sounds);
  const element = () => ({
    style: {}, classList: { add() {}, remove() {} }, hidden: true, textContent: '', appendChild() {},
    replaceChildren() {}, addEventListener() {}, setAttribute() {}, focus() {},
  });
  const requests = [];
  const reads = { count: 0 };
  const dirs = new Set(['/']);
  const files = new Map();
  let now = 0;
  const FS = {
    cwd: () => '/game',
    stat(path) {
      if (!dirs.has(path) && !files.has(path)) throw new Error(`ENOENT ${path}`);
      return {};
    },
    mkdir: (path) => dirs.add(path),
    mount() {},
    symlink: (target, path) => dirs.add(path),
    syncfs: (populate, done) => done(null),
    writeFile: (path, bytes) => files.set(path, bytes),
    readdir: () => [],
  };
  const context = {
    console: { log() {}, warn() {}, error() {} },
    location: { search: '', pathname: '/' },
    URLSearchParams, TextDecoder, Blob, Response, DecompressionStream, AbortController,
    performance: { now: () => now },
    // The fake clock: a timer fires at once, the page's clock moved on by its delay.
    setTimeout: (callback, ms = 0) => setImmediate(() => { now += ms; callback(); }),
    clearTimeout() {},
    setInterval: () => 0,
    navigator: { userAgent: 'node' },
    WebAssembly: { Suspending: function Suspending() {}, promising: () => {} },
    CustomEvent: class { constructor(type, init) { Object.assign(this, init, { type }); } },
    document: {
      readyState: 'complete', getElementById: element, createElement: element, body: { appendChild() {} },
      addEventListener() {},
    },
    addEventListener() {},
    dispatchEvent() {},
    isSecureContext: false,
  };
  context.window = context;
  context.self = context;
  context.veritySite = Promise.resolve({ client: { version }, server: { path: '/' }, fixes: {} });
  vm.createContext(context);
  // The page's own ArrayBuffer, as a browser's fetch gives it (the loader checks instanceof ArrayBuffer).
  const PageArrayBuffer = vm.runInContext('ArrayBuffer', context);
  const bufferOf = (bytes) => {
    const buffer = new PageArrayBuffer(bytes.length);
    new Uint8Array(buffer).set(bytes);
    return buffer;
  };
  const isBuffer = (value) => Object.prototype.toString.call(value) === '[object ArrayBuffer]';
  context.indexedDB = fakeIndexedDB(databases, (value) => (isBuffer(value) ? bufferOf(new Uint8Array(value)) : value),
    reads);
  context.fetch = (url, options = {}) => {
    const text = String(url);
    const range = options.headers?.Range ?? null;
    requests.push([text.split('?')[0], range, options.priority ?? null]);
    const json = (body) => Promise.resolve({ ok: true, status: 200, json: () => Promise.resolve(body) });
    if (text === 'verity-version.json') return json({ build: 'test', version: '0' });
    if (/^assets[^/]*\/verity\/manifest\.json$/.test(text)) return json(MANIFEST);
    const file = SERVED.get(text.replace(/^assets[^/]*\//, '').split('?')[0]);
    if (!file) return Promise.resolve({ ok: false, status: 404, arrayBuffer: () => Promise.resolve(bufferOf([])) });
    if (range) {
      const [, first, last] = /bytes=(\d+)-(\d+)/.exec(range).map(Number);
      const part = file.bytes.subarray(first, last + 1);
      return Promise.resolve({ ok: true, status: 206, arrayBuffer: () => Promise.resolve(bufferOf(part)) });
    }
    return Promise.resolve({ ok: true, status: 200, arrayBuffer: () => Promise.resolve(bufferOf(file.bytes)) });
  };
  vm.runInContext(SOURCE, context);
  context.Module.FS = FS;
  context.Module.IDBFS = { name: 'IDBFS' };
  context.Module.callMain = () => new Promise(() => {});
  context.Module.onRuntimeInitialized();
  const fetchedAll = () => sounds.every((path) => requests.some(([url]) => url.endsWith(`/${path}`)));
  for (let turn = 0; turn < 40000 && !fetchedAll(); turn += 1) await new Promise((done) => setImmediate(done));
  // The sounds were the last fetches; their records and the end of the prefetch (forgetOldFiles) come a few turns
  // later.
  for (let turn = 0; turn < 200; turn += 1) await new Promise((done) => setImmediate(done));
  return { requests, Module: context.Module, reads };
}

const WAIT = { timeout: 60000 };
const packUrl = (lib) => `assets/${lib.packPath}`;
const gamePath = (lib) => `/game/${lib.path}`;
const packRequests = (requests) => requests.filter(([url]) => url.startsWith('assets/verity/egf/'))
  .map((request) => Array.from(request));

test('the figure, item, npc, effect and interface libraries come whole, in order, at low priority, before the sounds',
  WAIT, async () => {
    const databases = new Map();
    const { requests } = await loaderOf(databases);
    const urls = requests.map(([url]) => url);
    const sound = urls.indexOf('assets/sfx/sfx002.wav');
    assert.ok(sound >= 0, `the prefetch never reached the sound: ${urls.join(' ')}`);
    const tiles = byNumber(3);
    const [slotOffset, slotSize] = tiles.flat.slice(1, 3);
    assert.deepEqual(packRequests(requests), [...WHOLE.map((lib) => [packUrl(lib), null, 'low']),
      [packUrl(tiles), `bytes=${slotOffset}-${slotOffset + slotSize - 1}`, 'low']]);
    assert.ok(urls.lastIndexOf(packUrl(tiles)) < sound, urls.join(' '));
    assert.ok(databases.get('verity-assets').has(`${tiles.hash}:100`), 'the item slot was not kept');
    // Each kept as one record under its pack's hash; the others never.
    const kept = databases.get('verity-assets');
    for (const lib of WHOLE) {
      assert.ok(kept.has(lib.hash), `${lib.path} was not kept whole`);
      assert.deepEqual(new Uint8Array(kept.get(lib.hash)), new Uint8Array(lib.pack));
    }
    for (const lib of NEVER) assert.ok(!kept.has(lib.hash), `${lib.path} was kept whole`);
  });

test('a figure, an npc, an effect or an item first drawn waits for no network and no IndexedDB read', WAIT,
  async () => {
    const { requests, Module, reads } = await loaderOf(new Map());
    const before = requests.length;
    const readsBefore = reads.count;
    for (const lib of WHOLE) {
      for (const id of [101, 102]) {
        assert.deepEqual(new Uint8Array(await Module.verityAssets.bitmap(gamePath(lib), id)), bitmap(id), lib.path);
      }
    }
    // Nor does a window's item slot.
    const tiles = byNumber(3);
    assert.deepEqual(new Uint8Array(await Module.verityAssets.bitmap(gamePath(tiles), 100)), bitmap(100));
    assert.deepEqual(requests.slice(before), []);
    assert.equal(reads.count, readsBefore, 'a draw read IndexedDB');
    // A map library is not prefetched: its bitmap still comes alone (or with its map, A013).
    assert.deepEqual(new Uint8Array(await Module.verityAssets.bitmap(gamePath(tiles), 102)), bitmap(102));
    assert.deepEqual(requests.slice(before).map(([url, range]) => [url, range !== null]), [[packUrl(tiles), true]]);
  });

test('a second visit fetches no pack, reads each library once from IndexedDB, and draws from memory', WAIT,
  async () => {
    const databases = new Map();
    await loaderOf(databases);
    const { requests, Module, reads } = await loaderOf(databases);
    assert.deepEqual(packRequests(requests), []);
    const before = requests.length;
    const readsBefore = reads.count;
    for (const lib of WHOLE) {
      assert.deepEqual(new Uint8Array(await Module.verityAssets.bitmap(gamePath(lib), 101)), bitmap(101), lib.path);
    }
    assert.deepEqual(requests.slice(before), []);
    assert.equal(reads.count, readsBefore, 'a draw read IndexedDB');
  });

test('a bitmap kept alone from before its library came whole is dropped once the whole library is kept', WAIT,
  async () => {
    const databases = new Map();
    await loaderOf(databases);
    const kept = databases.get('verity-assets');
    const armour = byNumber(13);
    kept.set(`${armour.hash}:101`, new ArrayBuffer(8));
    await loaderOf(databases);
    assert.ok(!kept.has(`${armour.hash}:101`), 'the bitmap kept alone is still there');
    assert.ok(kept.has(armour.hash));
  });

test("a map's prefetch on a cold visit asks IndexedDB for nothing it never kept", WAIT, async () => {
  // IndexedDB runs a read after every write queued before it, so a read of a record that is not there still waited
  // for the prefetch's pack writes; the loader knows its keys and does not ask.
  const { requests, Module, reads } = await loaderOf(new Map());
  const before = requests.length;
  const readsBefore = reads.count;
  const tiles = byNumber(3);
  Module.verityAssets.prefetch(gamePath(tiles), [101, 102]);
  await Module.verityAssets.prefetched();
  assert.equal(reads.count, readsBefore, 'the prefetch read IndexedDB');
  assert.deepEqual(requests.slice(before).map(([url, range]) => [url, range !== null]), [[packUrl(tiles), true]]);
  assert.deepEqual(new Uint8Array(await Module.verityAssets.bitmap(gamePath(tiles), 101)), bitmap(101));
});

test('a sound the game reads again (a warp sound on every warp) comes from memory, not IndexedDB', WAIT, async () => {
  // IndexedDB answers a read after every write queued before it: on a warp, after the bitmaps the map's prefetch
  // just kept.
  const { requests, Module, reads } = await loaderOf(new Map());
  assert.deepEqual(new Uint8Array(await Module.verityAssets.read('/game/sfx/sfx002.wav')), new Uint8Array(SOUND));
  const before = requests.length;
  const readsBefore = reads.count;
  for (let again = 0; again < 3; again += 1) {
    assert.deepEqual(new Uint8Array(await Module.verityAssets.read('/game/sfx/sfx002.wav')), new Uint8Array(SOUND));
  }
  assert.equal(reads.count, readsBefore, 'a read of the sound again read IndexedDB');
  assert.deepEqual(requests.slice(before), []);
});

test("a tile the start-up set brought is not fetched again by a later map prefetch, nor by the game's next read", WAIT,
  async () => {
    // The game's set (game.pack) holds the first map's tiles; the game reads them as it enters, and the same map's
    // prefetch runs again on a refresh of what is in view (or the warp back): each was a Range request it waited on.
    const { requests, Module } = await loaderOf(new Map());
    const walls = byNumber(4);
    const raw = bitmap(101);
    Module.verityAssets.addStartup([[walls.path, 101, 0, raw.length]], raw);
    assert.deepEqual(new Uint8Array(await Module.verityAssets.bitmap(gamePath(walls), 101)), raw);
    const before = requests.length;
    Module.verityAssets.prefetch(gamePath(walls), [101]);
    await Module.verityAssets.prefetched();
    assert.deepEqual(new Uint8Array(await Module.verityAssets.bitmap(gamePath(walls), 101)), raw);
    assert.deepEqual(requests.slice(before), []);
  });

test('a sound the prefetch got is held: its first play reads neither the network nor IndexedDB, cold or warm', WAIT,
  async () => {
    const databases = new Map();
    for (const visit of ['cold', 'warm']) {
      const { requests, Module, reads } = await loaderOf(databases);
      const before = requests.length;
      const readsBefore = reads.count;
      assert.deepEqual(new Uint8Array(await Module.verityAssets.read(`/game/${SOUND_PATH}`)), new Uint8Array(SOUND));
      assert.equal(reads.count, readsBefore, `${visit}: the first play read IndexedDB`);
      assert.deepEqual(requests.slice(before), [], `${visit}: the first play fetched`);
    }
  });

test("a warm start draws the menu's art (gfx001, picked at random each visit) with no request", WAIT, async () => {
  const databases = new Map();
  await loaderOf(databases);
  const { requests, Module } = await loaderOf(databases);
  const menu = byNumber(1);
  for (const id of [101, 102]) {
    assert.deepEqual(new Uint8Array(await Module.verityAssets.bitmap(gamePath(menu), id)), bitmap(id));
  }
  assert.deepEqual(packRequests(requests), []);
});

test("0.3.29K's sounds come in its own order: the menu's, the warp, the attacks, the steps, then the rest", WAIT,
  async () => {
    // Its sounds are in folders (client/, ctrl/ with four variants of each attack, effect/), not 0.0.28's sfx/.
    const sounds = ['jbox/jbox001.mid', 'mfx/mfx001.mid', 'sfx/client/sfx001.wav', 'sfx/client/sfx002.wav',
      'sfx/client/sfx004.wav', 'sfx/client/sfx005.wav', 'sfx/client/sfx010.wav', 'sfx/client/sfx011.wav',
      'sfx/client/sfx030.wav', 'sfx/client/sfx032.wav', 'sfx/client/sfx033.wav', 'sfx/client/sfx062.wav',
      'sfx/ctrl/sfx001-1.wav', 'sfx/ctrl/sfx001-2.wav', 'sfx/ctrl/sfx002-1.wav', 'sfx/ctrl/sfx003-1.wav',
      'sfx/effect/efx001.wav', 'sfx/effect/efx002.wav', 'sfx/gui001.wav'];
    const { requests } = await loaderOf(new Map(), { version: '0.3.29k', sounds });
    const order = requests.map(([url]) => url.replace(/^assets[^/]*\//, '')).filter((path) => sounds.includes(path));
    assert.deepEqual(order, ['sfx/client/sfx002.wav', 'sfx/client/sfx004.wav', 'sfx/client/sfx005.wav',
      'sfx/effect/efx002.wav', 'sfx/ctrl/sfx001-1.wav', 'sfx/ctrl/sfx001-2.wav', 'sfx/ctrl/sfx002-1.wav',
      'sfx/client/sfx010.wav', 'sfx/client/sfx011.wav', 'sfx/client/sfx033.wav', 'sfx/client/sfx030.wav',
      'sfx/client/sfx032.wav', 'sfx/client/sfx062.wav', 'sfx/client/sfx001.wav', 'sfx/ctrl/sfx003-1.wav',
      'sfx/effect/efx001.wav', 'sfx/gui001.wav', 'mfx/mfx001.mid', 'jbox/jbox001.mid']);
  });
