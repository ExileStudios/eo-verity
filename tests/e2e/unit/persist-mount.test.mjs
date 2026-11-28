// Unit test of client/web/verity-loader.js's persistent folder (mountPersist): IDBFS names its IndexedDB database
// after the mount point, so each client must mount its own. The 0.0.28 client mounts /persist, 1.0.0's database,
// with no link; the 0.3.29K client mounts /persist-0.3.29k and links /persist to it, so the program's /persist paths
// (registry.txt, config/) land in its own database; a missing or unknown client.version is 0.0.28. The same choice
// picks the program the page loads and the assets folder it downloads from (CLIENTS). The script runs in a node vm
// with a stub page and a stub file system that records what the loader mounts and links; the loader is let run until
// it has mounted and read the folder (syncfs), and is not taken further.
// Run: node --test tests/e2e/unit/persist-mount.test.mjs
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

const SCRIPT = resolve(dirname(fileURLToPath(import.meta.url)), '../../../client/web/verity-loader.js');
const SOURCE = readFileSync(SCRIPT, 'utf8');

// The loader on a page whose verity-site.json gives `version` (undefined: none), up to its first syncfs: what it
// mounted and linked, the program script it added to the page and the URLs it fetched.
async function loaderOf(version) {
  const element = () => ({
    style: {}, classList: { add() {}, remove() {} }, hidden: true, textContent: '', appendChild() {},
    replaceChildren() {}, addEventListener() {}, setAttribute() {},
  });
  const calls = [];
  const scripts = [];
  const fetched = [];
  const dirs = new Set(['/']);
  let synced;
  const syncedOnce = new Promise((done) => { synced = done; });
  const FS = {
    stat(path) {
      if (!dirs.has(path)) throw new Error(`ENOENT ${path}`);
      return {};
    },
    mkdir(path) {
      calls.push(['mkdir', path]);
      dirs.add(path);
    },
    mount(type, options, path) {
      calls.push(['mount', type.name, path]);
    },
    symlink(target, path) {
      calls.push(['symlink', target, path]);
      dirs.add(path);
    },
    syncfs(populate, done) {
      calls.push(['syncfs', populate]);
      synced();
      done(null);
    },
  };
  const json = (body) => Promise.resolve({ ok: true, json: () => Promise.resolve(body) });
  const context = {
    console: { log() {}, warn() {}, error() {} },
    location: { search: '', pathname: '/' },
    URLSearchParams,
    TextDecoder,
    performance: { now: () => 0 },
    setTimeout: () => 0,
    clearTimeout() {},
    setInterval: () => 0,
    navigator: { userAgent: 'node' },
    WebAssembly: { Suspending: function Suspending() {}, promising: () => {} },
    CustomEvent: class { constructor(type, init) { Object.assign(this, init, { type }); } },
    fetch: (url) => {
      fetched.push(String(url));
      return String(url).includes('verity-version.json') ? json({ build: 'test', version: '0' })
        : Promise.reject(new Error(`no network in this test: ${url}`));
    },
    document: {
      readyState: 'complete', getElementById: element, createElement: element,
      body: { appendChild: (child) => scripts.push(child.src) },
      addEventListener() {},
    },
    addEventListener() {},
    dispatchEvent() {},
    isSecureContext: false,
  };
  context.window = context;
  context.self = context;
  context.veritySite = Promise.resolve({ client: version === undefined ? {} : { version }, server: { path: '/' } });
  vm.createContext(context);
  vm.runInContext(SOURCE, context);
  context.Module.FS = FS;
  context.Module.IDBFS = { name: 'IDBFS' };
  context.Module.onRuntimeInitialized();
  await syncedOnce;
  await new Promise((done) => setImmediate(done)); // the program script goes in once the client is chosen
  return { mounts: calls.filter(([kind]) => kind === 'mount' || kind === 'symlink'), scripts, fetched };
}

const persistOf = async (version) => (await loaderOf(version)).mounts;

test("0.0.28 mounts /persist, 1.0.0's database, with no link", async () => {
  assert.deepEqual(await persistOf('0.0.28'), [['mount', 'IDBFS', '/persist']]);
});

test('0.3.29K mounts its own folder and links /persist to it', async () => {
  assert.deepEqual(await persistOf('0.3.29k'),
    [['mount', 'IDBFS', '/persist-0.3.29k'], ['symlink', '/persist-0.3.29k', '/persist']]);
});

test('a site with no client.version, or an unknown one, is 0.0.28', async () => {
  assert.deepEqual(await persistOf(undefined), [['mount', 'IDBFS', '/persist']]);
  assert.deepEqual(await persistOf('0.2.29'), [['mount', 'IDBFS', '/persist']]);
});

// A loader that never mounts would leave the test waiting: it fails at the timeout instead.
const WAIT = { timeout: 20000 };

test("each client's program and assets folder: 0.0.28's are 1.0.0's, 0.3.29K's its own", WAIT, async () => {
  const old = await loaderOf('0.0.28');
  assert.deepEqual(Array.from(old.scripts), ['verity_client.js']);
  assert.ok(old.fetched.includes('assets/verity/manifest.json'), old.fetched.join(' '));
  const k = await loaderOf('0.3.29k');
  assert.deepEqual(Array.from(k.scripts), ['verity_client-0.3.29k.js']);
  assert.ok(k.fetched.includes('assets-0.3.29k/verity/manifest.json'), k.fetched.join(' '));
  assert.ok(!k.fetched.some((url) => url.startsWith('assets/')), k.fetched.join(' '));
  // No version, an unknown one, or a name every object has: 0.0.28.
  for (const version of [undefined, '0.2.29', 'toString']) {
    const other = await loaderOf(version);
    assert.deepEqual(Array.from(other.scripts), ['verity_client.js'], String(version));
    assert.ok(other.fetched.includes('assets/verity/manifest.json'), String(version));
  }
});
