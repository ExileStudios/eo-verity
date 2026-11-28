// The 1.0.0 compatibility gate (docs/VERSIONS_PLAN.md 4.4, item 1): a site and server set up from the 1.0.0 release's
// packages, with no edits, runs on this build of the web page and server.
//
//   1. The packages: SHA256SUMS checked, the Windows server, web and tools packages unpacked.
//   2. Assets: the verity-assets of 1.0.0's tools package and this tree's make assets/ from the same 0.0.28 client
//      folder and the same free fonts (the tools package's fonts/, which a tools package of this tree draws again
//      from the same sources; in the source tree the step would otherwise draw the machine's own faces). The two
//      folders must be byte-identical (item 5 of the plan). The page is then served 1.0.0's.
//   3. Server settings: 1.0.0's verity.example.ini as verity.ini, on 1.0.0's verity-server and on this one. The
//      settings each reports at start-up must be the same lines; this server adds only "clients: 0.0.28" (a missing
//      [game] clients key means 0.0.28). Where it listens stays the harness's (lib/gameserver.mjs): 127.0.0.1, a
//      proved-free port, tcp off, 8078 forbidden; the example's own network lines name 0.0.0.0, 8078 and 8079.
//   4. Flows on this page and server with those settings, 1.0.0's verity-site.json and assets: new-player, then
//      enter-game with the drawing rate (draw-rate.steps), then enter-game with walks in every direction
//      (walk-sync.steps).
//   5. Caches and storage: one browser profile and one origin, service workers allowed, the 1.0.0 page first, then
//      this one, then this one again (a same-version revisit, printed for comparison). The second visit loads
//      verity_client.wasm (the 0.0.28 client's name; the service worker asks the network first) and reads assets/;
//      of what the first visit downloaded from assets/ it downloads nothing again but the manifest and config/ (the
//      site's own files, which every visit fetches fresh and never keeps: verity-loader.js); and the origin's storage
//      names (localStorage keys, IndexedDB databases, Cache Storage caches) are the same after it as after the
//      first.
//
// Usage: node compat-1.0.0.mjs <web Release build dir> [--release DIR] [--out DIR] [--only part,part]
//   --release: the folder holding eo-verity-1.0.0-*.zip and SHA256SUMS (default out/release).
//   --only: some of assets, settings, flows, caches (default all; flows and caches need the assets step's folder,
//   so a run without assets reuses the last one).
//   VERITY_GAME_DATA: a folder laid out as the 0.0.28 archive (its GameClient/src is the client folder the asset
//   step reads, GameServer/src the server's data). VERITY_SERVER_BIN: this tree's server (as client.mjs --server).
//   VERITY_MUSIC_BANK: a local GeneralUser-GS.sf2 for both asset steps (checked by their pinned hash); without it they
//   download it. VERITY_ASSETS_BIN: this tree's verity-assets (default: the windows-clang-release, then the
//   windows-clang, build's).
// Prints "COMPAT 1.0.0 ok" when every check passes; otherwise each failure, and exits 1.
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, readFileSync, readdirSync, rmSync, statSync } from 'node:fs';
import { dirname, join, relative, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { browserType, launchOptions, BROWSER_ARGS } from './lib/browser.mjs';
import { provedFreePort, startGameServer } from './lib/gameserver.mjs';
import { startStaticServer } from './lib/servers.mjs';
import { setupIniFor } from './lib/session.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');
const VERSION = '1.0.0';
const PACKAGES = ['server-windows-x64.zip', 'web.zip', 'tools-windows-x64.zip'];
// The harness's network keys (lib/gameserver.mjs): where the server listens is never the example's.
const HARNESS_NETWORK = ['tcp_enabled', 'tcp_bind', 'tcp_port', 'ws_enabled', 'ws_bind', 'ws_port', 'ws_path',
  'forbid_ports'];
const ADDED_STARTUP_LINES = ['clients: 0.0.28'];
const SETTLE_MS = 20000;

const option = (name, fallback) => {
  const at = process.argv.indexOf(name);
  return at > 0 ? process.argv[at + 1] : fallback;
};

function sha256(file) {
  return createHash('sha256').update(readFileSync(file)).digest('hex');
}

function unpack(release, pkg) {
  const sums = new Map(readFileSync(join(release, 'SHA256SUMS'), 'utf8').split(/\r?\n/).filter(Boolean)
    .map((line) => line.split(/\s+\*?/)).map(([hash, name]) => [name, hash]));
  rmSync(pkg, { recursive: true, force: true });
  mkdirSync(pkg, { recursive: true });
  const folders = {};
  for (const suffix of PACKAGES) {
    const name = `eo-verity-${VERSION}-${suffix}`;
    const file = join(release, name);
    if (!sums.has(name)) throw new Error(`SHA256SUMS lists no ${name}`);
    if (sha256(file) !== sums.get(name)) throw new Error(`${name} does not match SHA256SUMS`);
    // tar -xf: Windows' own tar.exe (bsdtar, which reads a zip). A tar earlier on PATH may be GNU tar, which reads
    // neither a zip nor C: (a remote host to it).
    const run = spawnSync(tarProgram(), ['-xf', file, '-C', pkg], { windowsHide: true, encoding: 'utf8' });
    if (run.status !== 0) throw new Error(`unpacking ${name}: ${run.stderr}`);
    folders[suffix.replace(/\.zip$/, '')] = join(pkg, name.replace(/\.zip$/, ''));
  }
  return folders;
}

// The tar that unpacks the packages: Windows' own (System32), else tar on PATH.
function tarProgram() {
  return process.platform === 'win32' ? join(process.env.SystemRoot || 'C:/Windows', 'System32', 'tar.exe') : 'tar';
}

// Runs an asset step: `program` (1.0.0's verity-assets, or this tree's) with the step's options.
function assetStep(program, out, source, log, extra = []) {
  const bank = process.env.VERITY_MUSIC_BANK;
  const args = ['--from', source, '--out', out, '--site-server', '127.0.0.1:443',
    ...(bank ? ['--music-bank', bank] : []), ...extra];
  rmSync(out, { recursive: true, force: true });
  const run = spawnSync(program, args,
    { windowsHide: true, encoding: 'utf8', maxBuffer: 64 * 1024 * 1024, cwd: REPO });
  const name = relative(REPO, program);
  log(`${name}: exit ${run.status}`);
  if (run.status !== 0) throw new Error(`${name} failed: ${(run.stdout + run.stderr).slice(-2000)}`);
}

// This tree's verity-assets.
function assetsProgram() {
  const exe = process.platform === 'win32' ? 'verity-assets.exe' : 'verity-assets';
  const candidates = [process.env.VERITY_ASSETS_BIN,
    ...['windows-clang-release', 'windows-clang', 'linux-gcc-release', 'linux-gcc'].map(
      (preset) => join(REPO, 'build', preset, 'client', 'tools', 'assets', exe))];
  const found = candidates.find((path) => path && existsSync(path));
  if (!found) throw new Error('no verity-assets built: build it, or set VERITY_ASSETS_BIN');
  return found;
}

function filesUnder(root) {
  const found = [];
  const walk = (dir) => {
    for (const entry of readdirSync(dir, { withFileTypes: true })) {
      const path = join(dir, entry.name);
      if (entry.isDirectory()) walk(path);
      else found.push(relative(root, path).replaceAll('\\', '/'));
    }
  };
  walk(root);
  return found.sort();
}

function compareTrees(a, b) {
  const left = filesUnder(a);
  const right = filesUnder(b);
  const differences = [];
  const rightSet = new Set(right);
  for (const file of left) {
    if (!rightSet.has(file)) differences.push(`only in 1.0.0: ${file}`);
    else if (statSync(join(a, file)).size !== statSync(join(b, file)).size
      || sha256(join(a, file)) !== sha256(join(b, file))) differences.push(`differs: ${file}`);
  }
  const leftSet = new Set(left);
  for (const file of right) if (!leftSet.has(file)) differences.push(`only in ${VERSION}+: ${file}`);
  return { count: left.length, differences };
}

// The example verity.ini as settings by section, without the harness's network keys.
function exampleSettings(file) {
  const settings = {};
  let section = null;
  for (const raw of readFileSync(file, 'utf8').split(/\r?\n/)) {
    const line = raw.trim();
    if (!line || line.startsWith(';') || line.startsWith('#')) continue;
    const header = /^\[(\w+)\]$/.exec(line);
    if (header) {
      section = header[1];
      settings[section] ??= {};
      continue;
    }
    const pair = /^(\w+)\s*=\s*(.*)$/.exec(line);
    if (!pair || !section) throw new Error(`${file}: cannot read "${line}"`);
    if (section === 'network' && HARNESS_NETWORK.includes(pair[1])) continue;
    settings[section][pair[1]] = pair[2];
  }
  return settings;
}

// The lines a server prints about its settings before it listens, with the port the harness chose taken out.
async function startupLines(bin, outDir, settings) {
  const before = process.env.VERITY_SERVER_BIN;
  process.env.VERITY_SERVER_BIN = bin;
  try {
    const game = await startGameServer(outDir, settings);
    await game.stop();
    const lines = [];
    for (const line of game.log) {
      lines.push(line.replace(/^\[verity-server\]\s*/, '').replace(/:(\d+)\//, ':PORT/'));
      if (/listening: /.test(line)) break;
    }
    return lines;
  } finally {
    if (before === undefined) delete process.env.VERITY_SERVER_BIN;
    else process.env.VERITY_SERVER_BIN = before;
  }
}

function flow(root, name, outDir, args, env, log) {
  const run = spawnSync(process.execPath, [join(HERE, 'client.mjs'), root, '--out', outDir, '--name', name, ...args],
    { cwd: HERE, windowsHide: true, encoding: 'latin1', env, maxBuffer: 64 * 1024 * 1024 });
  const ok = run.status === 0 && /CLIENT RESULT ok/.test(run.stdout);
  log(`flow ${name}: ${ok ? 'ok' : `FAILED (exit ${run.status})`}`);
  if (!ok) log(`${run.stdout.split(/\r?\n/).slice(-15).join('\n')}\n${run.stderr.slice(-2000)}`);
  return ok;
}

// What the origin keeps, by name only.
async function storageNames(page) {
  return page.evaluate(async () => ({
    localStorage: Object.keys(localStorage).sort(),
    indexedDB: (await indexedDB.databases()).map((db) => db.name).sort(),
    caches: (await caches.keys()).sort(),
  }));
}

async function visit(context, siteRoot, assets, overrides, port, query, log) {
  const served = [];
  const web = await startStaticServer(siteRoot, { 'assets/': assets }, overrides, { cache: true, port, served });
  try {
    const page = await context.newPage();
    const errors = [];
    page.on('pageerror', (error) => errors.push(error.message));
    await page.goto(new URL(query, web.url).href);
    // The page hides its start box when the client runs (lib/session.mjs).
    await page.waitForSelector('#start', { state: 'hidden', timeout: 120_000 })
      .catch(() => errors.push('the client did not start'));
    await page.waitForTimeout(SETTLE_MS);
    const names = await storageNames(page);
    await page.close();
    const downloaded = served.filter((entry) => entry.status === 200 || entry.status === 206);
    log(`  ${served.length} files answered, ${downloaded.length} downloaded`);
    if (downloaded.length <= 40) {
      log(`  downloaded: ${downloaded.map((entry) => `${entry.path} ${entry.status}`).join(', ')}`);
    }
    return { served, names, errors };
  } finally {
    // The browser keeps its connections open (keep-alive, the service worker): end them, or close waits for them.
    const closed = new Promise((done) => web.server.close(done));
    web.server.closeAllConnections();
    await closed;
  }
}

async function cachesAndStorage(root, site100, assets, outDir, log) {
  const failures = [];
  const profile = join(outDir, 'profile');
  rmSync(profile, { recursive: true, force: true });
  const port = await provedFreePort();
  // No game server: the page stays at the menu; setup.ini names a free port, never a live server.
  const overrides = { 'assets/config/setup.ini': setupIniFor(REPO, await provedFreePort()) };
  const context = await browserType().launchPersistentContext(profile,
    { ...launchOptions(BROWSER_ARGS), serviceWorkers: 'allow', viewport: { width: 800, height: 600 } });
  try {
    log(`visit 1: the ${VERSION} page`);
    const first = await visit(context, site100, assets, overrides, port, '?prefetch=0', log);
    log('visit 2: this page');
    const second = await visit(context, root, assets, overrides, port, '?prefetch=0', log);
    for (const [label, result] of [['visit 1', first], ['visit 2', second]]) {
      if (result.errors.length) failures.push(`${label}: page errors: ${result.errors.join('; ')}`);
    }
    log('visit 3: this page again');
    const third = await visit(context, root, assets, overrides, port, '?prefetch=0', log);
    const fetched = (entry) => entry.status === 200 || entry.status === 206;
    // Each path a visit downloaded, with its answers (200 whole, 206 a byte range) and how many.
    const answers = (result) => {
      const byPath = new Map();
      for (const entry of result.served.filter(fetched)) {
        // A byte range is one bitmap of a pack (verity-loader.js): another range of the same pack is another file.
        const key = entry.range ? `${entry.path}#${entry.range}` : entry.path;
        const counts = byPath.get(key) ?? {};
        counts[entry.status] = (counts[entry.status] ?? 0) + 1;
        byPath.set(key, counts);
      }
      return byPath;
    };
    const describe = (counts) => Object.entries(counts).map(([status, n]) => `${status}x${n}`).join(' ');
    const fresh = (path) => path === '/assets/verity/manifest.json' || path.startsWith('/assets/config/');
    const [one, two, three] = [first, second, third].map(answers);
    const firstAssets = [...one.keys()].filter((path) => path.startsWith('/assets/'));
    if (!firstAssets.length) failures.push('visit 1 downloaded nothing from assets/');
    const again = firstAssets.filter((path) => two.has(path) && !fresh(path));
    if (again.length) {
      failures.push(`visit 2 downloaded again: ${again.map((path) =>
        `${path} (visit 1 ${describe(one.get(path))}, visit 2 ${describe(two.get(path))})`).join(', ')}`);
    }
    const revisit = [...three.keys()].filter((path) => path.startsWith('/assets/') && two.has(path) && !fresh(path));
    log(`  visit 3 downloaded again (for comparison): ${revisit.join(', ') || 'nothing'}`);
    const secondPaths = second.served.map((entry) => entry.path);
    if (!secondPaths.includes('/verity_client.wasm')) failures.push('visit 2 did not load verity_client.wasm');
    if (secondPaths.some((path) => /verity_client-|assets-0\.3/.test(path))) {
      failures.push(`visit 2 asked for another client's files: ${secondPaths.filter((path) => /-0\.3/.test(path))}`);
    }
    if (!secondPaths.some((path) => path.startsWith('/assets/'))) failures.push('visit 2 read nothing from assets/');
    for (const kind of ['localStorage', 'indexedDB', 'caches']) {
      const a = JSON.stringify(first.names[kind]);
      const b = JSON.stringify(second.names[kind]);
      log(`  ${kind}: ${a}${a === b ? '' : ` -> ${b}`}`);
      if (a !== b) failures.push(`${kind} names changed: ${a} -> ${b}`);
    }
  } finally {
    await context.close();
  }
  return failures;
}

async function main() {
  const root = process.argv[2];
  if (!root || root.startsWith('--')) {
    throw new Error('usage: node compat-1.0.0.mjs <web Release build dir> [--release DIR] [--out DIR] [--only ...]');
  }
  const only = option('--only', 'assets,settings,flows,caches').split(',');
  const release = resolve(option('--release', join(REPO, 'out', 'release')));
  const outDir = resolve(option('--out', join(REPO, 'out', 'compat-1.0.0')));
  const gameData = process.env.VERITY_GAME_DATA;
  if (!gameData) throw new Error('VERITY_GAME_DATA must name a folder laid out as the 0.0.28 archive');
  mkdirSync(outDir, { recursive: true });
  const failures = [];
  const log = (line) => console.log(line);

  log(`== packages (${release})`);
  const pkg = unpack(release, join(outDir, 'pkg'));

  log('== assets');
  const assets100 = join(outDir, `assets-${VERSION}`);
  const assetsNow = join(outDir, 'assets-now');
  const source = join(gameData, 'GameClient', 'src');
  if (only.includes('assets')) {
    const tools100 = pkg['tools-windows-x64'];
    assetStep(join(tools100, 'verity-assets.exe'), assets100, source, log);
    assetStep(assetsProgram(), assetsNow, source, log, ['--fonts', join(tools100, 'fonts')]);
    const trees = compareTrees(assets100, assetsNow);
    log(`  ${trees.count} files, ${trees.differences.length} differences`);
    for (const difference of trees.differences.slice(0, 20)) failures.push(`assets ${difference}`);
  } else if (!existsSync(join(assets100, 'verity', 'manifest.json'))) {
    throw new Error(`no ${assets100} from an earlier run: run with assets`);
  }

  const settings = exampleSettings(join(pkg['server-windows-x64'], 'config', 'verity.example.ini'));
  const thisBin = process.env.VERITY_SERVER_BIN ?? join(REPO, 'build', 'windows-clang', 'server');
  if (only.includes('settings')) {
    log('== server settings');
    const old = await startupLines(pkg['server-windows-x64'], join(outDir, 'server-1.0.0'), settings);
    const now = await startupLines(thisBin, join(outDir, 'server-now'), settings);
    log(`  ${VERSION}: ${old.join(' | ')}`);
    log(`  now:   ${now.join(' | ')}`);
    const nowKept = now.filter((line) => !ADDED_STARTUP_LINES.includes(line));
    if (JSON.stringify(old.slice(1)) !== JSON.stringify(nowKept.slice(1))) {
      failures.push('the start-up settings differ');
    }
    for (const line of ADDED_STARTUP_LINES) {
      if (!now.includes(line)) failures.push(`this server does not say "${line}"`);
    }
  }

  const site100 = join(pkg.web, 'site');
  const env = { ...process.env, VERITY_ASSETS: assets100, VERITY_SERVER_BIN: thisBin };
  const serverArgs = ['--server', ...Object.entries(settings).flatMap(([section, pairs]) =>
    Object.entries(pairs).flatMap(([key, value]) => ['--server-setting', `${section}.${key}=${value}`]))];
  const common = ['--site', join(site100, 'verity-site.json'), ...serverArgs];
  const flows = join(HERE, 'flows');
  const flowRuns = [
    ['compat-new-player', ['--steps-file', join(flows, 'new-player.steps')]],
    ['compat-draw-rate', ['--server-reuse', '--steps-file', join(flows, 'enter-game.steps'),
      '--steps-file', join(flows, 'draw-rate.steps')]],
    ['compat-walk', ['--server-reuse', '--seed', join(flows, 'hunt.seed.json'), '--steps-file',
      join(flows, 'enter-game.steps'), '--steps-file', join(flows, 'walk-sync.steps')]],
  ];
  if (only.includes('flows')) {
    log('== flows');
    for (const [name, args] of flowRuns) {
      const ok = flow(resolve(root), name, join(outDir, 'e2e'), [...common, ...args], env, log);
      if (!ok) failures.push(`flow ${name}`);
    }
  }

  if (only.includes('caches')) {
    log('== caches and storage');
    failures.push(...await cachesAndStorage(resolve(root), site100, assets100, outDir, log));
  }

  if (failures.length) {
    for (const failure of failures) console.log(`FAIL ${failure}`);
    process.exitCode = 1;
    return;
  }
  console.log(`COMPAT ${VERSION} ok`);
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
