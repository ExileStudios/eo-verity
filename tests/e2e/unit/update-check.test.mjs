// Unit test of client/web/verity-update.js, the open page's check for a newer build of the site: the page's id
// (verity-version.json) and the assets' (verity/manifest-id.json) are read when the page opens, then every 5 minutes
// and when the tab is shown again, with one low-priority no-store request each; a changed id shows one note with a
// Reload button, which never reloads by itself; dismissed, it stays away for that id but comes back for a later one; a
// failing network shows nothing, says nothing and waits longer each time; a hidden tab asks nothing. The script runs
// in a node vm with a stub page (elements that keep their listeners, a document whose hidden flag the test sets) and
// a stub site whose two ids the test changes (a deploy), on a clock that moves only when the test says.
// Run: node --test "tests/e2e/unit/*.test.mjs"
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '../../..');
const SCRIPT = resolve(ROOT, 'client/web/verity-update.js');
const MINUTE = 60 * 1000;
const MESSAGE = "A new version of EO Verity is available. Reload when you're ready.";
const PAGE_ID = 'verity-version.json';
const BASE = 'assets-0.3.29k/'; // the 0.3.29K page's assets (the same script serves both clients' pages)
const ASSETS_ID = `${BASE}verity/manifest-id.json`;

// A page with verity-update.js loaded, on a site whose ids are `site.page` and `site.assets` (null: no such file),
// `site.down` (the network fails) and `site.status` (the server's answer, 200 by default).
async function page(opened = {}) {
  const source = readFileSync(SCRIPT, 'utf8');
  let now = 0;
  let nextTimer = 1;
  const timers = new Map(); // id -> { at, run }
  const site = { page: 'page-1', assets: 'assets-1', down: false, status: 200, ...opened };
  const requests = []; // { url, cache, priority, at }
  const logged = [];
  const appended = [];
  const docListeners = new Map();
  let reloads = 0;
  const element = (tag) => {
    const own = new Map();
    const attributes = new Map();
    let hidden = false;
    const made = {
      tag, children: [], textContent: '', shows: 0,
      get hidden() { return hidden; },
      set hidden(value) {
        if (hidden && !value) made.shows += 1;
        hidden = Boolean(value);
      },
      setAttribute: (name, value) => attributes.set(name, String(value)),
      getAttribute: (name) => attributes.get(name) ?? null,
      appendChild: (child) => made.children.push(child),
      addEventListener: (type, listener) => own.set(type, [...(own.get(type) ?? []), listener]),
      fire: (type, event = {}) => {
        for (const listener of own.get(type) ?? []) listener({ preventDefault() {}, ...event });
      },
    };
    return made;
  };
  const json = (body) => ({ ok: true, status: 200, json: () => Promise.resolve(body) });
  const context = {
    console: Object.fromEntries(['log', 'info', 'warn', 'error', 'debug'].map((name) =>
      [name, (...args) => logged.push([name, ...args])])),
    performance: { now: () => now },
    setTimeout: (run, ms = 0) => {
      const id = nextTimer++;
      timers.set(id, { at: now + ms, run });
      return id;
    },
    clearTimeout: (id) => timers.delete(id),
    location: { reload: () => { reloads += 1; } },
    fetch: (url, options = {}) => {
      requests.push({ url: String(url), cache: options.cache, priority: options.priority, at: now });
      if (site.down) return Promise.reject(new TypeError('Failed to fetch'));
      if (site.status !== 200) {
        return Promise.resolve({ ok: false, status: site.status, json: () => Promise.reject(new Error('no')) });
      }
      if (url === PAGE_ID) return Promise.resolve(json({ build: site.page, version: '1.3.0' }));
      if (url === ASSETS_ID && site.assets !== null) return Promise.resolve(json({ id: site.assets }));
      return Promise.resolve({ ok: false, status: 404, json: () => Promise.reject(new Error('not found')) });
    },
    document: {
      hidden: false,
      createElement: element,
      body: { appendChild: (child) => appended.push(child) },
      addEventListener: (type, listener) => docListeners.set(type, [...(docListeners.get(type) ?? []), listener]),
    },
  };
  context.window = context;
  context.self = context;
  context.verityAssetBase = Promise.resolve(BASE);
  vm.createContext(context);
  vm.runInContext(source, context);

  const settle = async () => {
    for (let turn = 0; turn < 20; turn += 1) await new Promise((done) => setImmediate(done));
  };
  await settle();
  const notes = () => appended.filter((made) => made.id === 'update');
  const note = () => notes()[0];
  const buttons = () => note().children.filter((child) => child.tag === 'button');
  return {
    site, requests, logged,
    notes,
    note,
    // The note on screen, with its text.
    shown: () => !note().hidden && note().children.some((child) => child.textContent === MESSAGE),
    reloads: () => reloads,
    clickReload: () => buttons().find((child) => child.textContent === 'Reload').fire('click'),
    clickDismiss: () => buttons().find((child) => child.getAttribute('aria-label') === 'Dismiss').fire('click'),
    pressEscape: () => note().fire('keydown', { key: 'Escape' }),
    // The clock moved on by `ms`, every timer due on the way run at its time.
    async advance(ms) {
      const end = now + ms;
      for (;;) {
        const due = [...timers].filter(([, timer]) => timer.at <= end).sort((a, b) => a[1].at - b[1].at)[0];
        if (!due) break;
        timers.delete(due[0]);
        now = Math.max(now, due[1].at);
        due[1].run();
        await settle();
      }
      now = end;
    },
    async setHidden(hidden) {
      context.document.hidden = hidden;
      for (const listener of docListeners.get('visibilitychange') ?? []) listener({});
      await settle();
    },
  };
}

const urls = (requests) => requests.map((request) => request.url).sort();

// A page that has read its own ids; its request log emptied.
async function p0() {
  const p = await page();
  p.requests.length = 0;
  return p;
}

test('the page reads both ids when it opens, with low-priority no-store requests', async () => {
  const p = await page();
  assert.deepEqual(urls(p.requests), [ASSETS_ID, PAGE_ID].sort());
  for (const request of p.requests) {
    assert.equal(request.cache, 'no-store');
    assert.equal(request.priority, 'low');
  }
  assert.equal(p.notes().length, 1);
  assert.equal(p.note().getAttribute('role'), 'status');
  assert.ok(p.note().hidden);
});

test('the same id: no note, a check every 5 minutes', async () => {
  const p = await p0();
  await p.advance(5 * MINUTE - 1);
  assert.equal(p.requests.length, 0);
  await p.advance(1);
  assert.deepEqual(urls(p.requests), [ASSETS_ID, PAGE_ID].sort());
  await p.advance(25 * MINUTE);
  assert.equal(p.requests.length, 12);
  assert.ok(!p.shown());
  assert.equal(p.note().shows, 0);
  assert.deepEqual(p.logged, []);
});

test('a new page build: exactly one note, and no reload until the player asks', async () => {
  const p = await p0();
  p.site.page = 'page-2';
  await p.advance(5 * MINUTE);
  assert.ok(p.shown());
  await p.advance(30 * MINUTE);
  p.site.page = 'page-3'; // a second deploy while the note is up: still one note
  await p.advance(10 * MINUTE);
  assert.ok(p.shown());
  assert.equal(p.notes().length, 1);
  assert.equal(p.note().shows, 1);
  assert.equal(p.reloads(), 0);
  p.clickReload();
  assert.equal(p.reloads(), 1);
});

test('new game data alone (the assets id) shows the note too', async () => {
  const p = await p0();
  p.site.assets = 'assets-2';
  await p.advance(5 * MINUTE);
  assert.ok(p.shown());
  assert.equal(p.note().shows, 1);
});

test('dismissed: not again for that id, but again for a later one', async () => {
  const p = await p0();
  p.site.page = 'page-2';
  await p.advance(5 * MINUTE);
  assert.ok(p.shown());
  p.clickDismiss();
  assert.ok(!p.shown());
  await p.advance(60 * MINUTE);
  await p.setHidden(true);
  await p.setHidden(false);
  assert.ok(!p.shown());
  assert.equal(p.note().shows, 1);
  p.site.assets = 'assets-2'; // a later deploy
  await p.advance(5 * MINUTE);
  assert.ok(p.shown());
  assert.equal(p.note().shows, 2);
  p.pressEscape(); // the keyboard's dismiss
  assert.ok(!p.shown());
  await p.advance(30 * MINUTE);
  assert.ok(!p.shown());
  assert.equal(p.reloads(), 0);
});

test('offline or failing: no note, no console line, and a longer wait after each failure', async () => {
  const p = await p0();
  p.site.down = true;
  p.site.page = 'page-2'; // unseen while the network fails
  await p.advance(200 * MINUTE);
  const times = [...new Set(p.requests.map((request) => request.at / MINUTE))];
  // 5 minutes, then 10, 20, 40 and at most 60 after each failure.
  assert.deepEqual(times, [5, 15, 35, 75, 135, 195]);
  assert.ok(!p.shown());
  assert.deepEqual(p.logged, []);
  // Shown again during the wait: no early request while failing.
  const before = p.requests.length;
  await p.setHidden(true);
  await p.setHidden(false);
  assert.equal(p.requests.length, before);
  // A server error is a failure too.
  p.site.down = false;
  p.site.status = 503;
  await p.advance(60 * MINUTE);
  assert.ok(!p.shown());
  // Back: the next check sees the new build, and the checks are every 5 minutes again.
  p.site.status = 200;
  await p.advance(60 * MINUTE);
  assert.ok(p.shown());
  const count = p.requests.length;
  await p.advance(5 * MINUTE);
  assert.equal(p.requests.length, count + 2);
  assert.deepEqual(p.logged, []);
});

test('assets from before the id file: the empty id, the same at every check', async () => {
  const p = await page({ assets: null });
  await p.advance(30 * MINUTE);
  assert.ok(!p.shown());
  assert.equal(p.requests.length, 14);
  assert.deepEqual(p.logged, []);
  p.site.assets = 'assets-2'; // the data made again by a verity-assets that writes it
  await p.advance(5 * MINUTE);
  assert.ok(p.shown());
});

test('a hidden tab asks nothing; shown again it checks at once', async () => {
  const p = await p0();
  await p.setHidden(true);
  p.site.page = 'page-2';
  await p.advance(120 * MINUTE);
  assert.deepEqual(p.requests, []);
  assert.ok(!p.shown());
  await p.setHidden(false);
  assert.deepEqual(urls(p.requests), [ASSETS_ID, PAGE_ID].sort());
  assert.ok(p.shown());
  // Shown again within a minute of a check: no new request.
  await p.advance(30 * 1000);
  await p.setHidden(true);
  await p.setHidden(false);
  assert.equal(p.requests.length, 2);
});

test('the page loads the script, the loader gives it the assets folder, and the build id covers it', () => {
  const html = readFileSync(resolve(ROOT, 'client/web/index.html'), 'utf8');
  const scripts = [...html.matchAll(/<script src="([^"]+)"><\/script>/g)].map((match) => match[1]);
  assert.ok(scripts.indexOf('verity-update.js') > scripts.indexOf('verity-loader.js'), scripts.join(' '));
  const loader = readFileSync(resolve(ROOT, 'client/web/verity-loader.js'), 'utf8');
  assert.match(loader, /window\.verityAssetBase = chosen\.then\(\(client\) => client\.assets\);/);
  const cmake = readFileSync(resolve(ROOT, 'client/CMakeLists.txt'), 'utf8');
  const idLists = [...cmake.matchAll(/"-DFILES=([^"]+)"/g)].map((match) => match[1].split(','));
  assert.equal(idLists.length, 2);
  for (const list of idLists) assert.ok(list.includes('verity-update.js'), list.join(','));
});
