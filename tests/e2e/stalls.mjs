// The stall gate: one 0.3.29K player walks while other players warp in beside her with gear she has not seen, then
// warps herself to a town full of npcs and to a bank locker, and every interval in which her game could not go on
// is measured and attributed (lib/stalls.mjs): an asset read it waited on (from the network or from the page's
// memory and IndexedDB) or a task that held the page's thread.
//
// Usage: node stalls.mjs <0.3.29K build dir> [--out DIR] [--name NAME] [--latency MS] [--gate-ms MS]
//                        [--profile DIR --web-port N] [--query Q] [--trace]
// The players: the observer heroine (account tester, admin level 4) and six others in their own headless browsers
// (PUPPETS). The first run under --out makes their accounts and characters through the game's own forms
// (flows/k-new-player.steps), once; every run then sets where each stands and what each wears (lib/seed.mjs) before
// the server starts. The observer's scenario (scenario()):
//   walk      she walks on map 1 alone (the control);
//   warp-in   she walks on map 1 while the four players with the most varied gear are brought in front of her ($t,
//             a warp, one every few seconds): their sprite sheets are built as they appear;
//   remap     the map she stands on changes under her: the server's map 1 file becomes another map's and $r map
//             sends it (OP_MAP AC_NEW, the original's "map mutation"); she walks on;
//   town      she warps to the scout in a town (map 5: its npcs, the map's own prefetch A013) and walks there;
//   locker    she warps to the keeper beside the lockers of map 84 and opens one.
// --latency MS  every request of the page waits MS more (Chrome's network emulation; 43: eshost's round trip).
// --profile DIR --web-port N: a persistent browser profile on a kept origin: a second run is a warm visit.
// --gate-ms MS  fails the run when the game waited MS or more on assets in the walk or warp-in window (default 16: one
//           display refresh at 60 Hz; a shorter wait delays at most one picture). Every window also fails on a read
//           the game waited on that came from the network (the map prefetch on a warp's loading screen aside). The
//           page's own tasks (the original's sprite sheets built in one go) are reported, against the walk window
//           before the warp-ins (the control), not gated: they follow the machine's load.
// --warm        the run is a later visit of a kept profile: it also fails on any asset the page downloaded from page
//           open to the end (graphics, the start-up sets, sounds, music; an HTTP-cache answer is not a download).
// --trace       Chrome's trace of each window: what each long task of the page's thread ran (it slows the page).
// Writes NAME-stalls.json (every window's stalls with their causes, the bytes per pack) under --out and prints
// "STALLS RESULT ok" or "STALLS RESULT FAIL".
// Needs VERITY_ASSETS (a 0.3.29K assets folder) and the server's data (VERITY_GAME_DATA or VERITY_SERVER_DATA).
import { copyFileSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { startGameServer } from './lib/gameserver.mjs';
import { seedCharacters } from './lib/seed.mjs';
import { TYPING, clientVersion, runSession, setupIniFor } from './lib/session.mjs';
import { analyseWindow, beginWindow, bytesByAsset, collectStalls, endWindow, installStallProbe, startTrace } from
  './lib/stalls.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');
const SERVER_SETTINGS = { game: { clients: '0.3.29' } };
// How long each browser waits on its menu before its first click (the intro, and the wasm compiled).
const START_WAIT_MS = 20_000;

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

// Every character after the observer: varied genders, skins, hair and gear (dat001.eif: armour by gender, hats,
// weapons, shields, boots), so each one that warps in needs bitmaps from every paperdoll library. Level 10: $t leaves
// a player under level 5 alone.
const PUPPETS = [
  { name: 'sylvia', gender: 0, skincolor: 0, hairmodal: 3, haircolor: 2, eq_armor: 137, eq_hat: 181, eq_weapon: 23,
    eq_shield: 53, eq_boots: 86 },
  { name: 'gareth', gender: 1, skincolor: 1, hairmodal: 7, haircolor: 4, eq_armor: 155, eq_hat: 196, eq_weapon: 37,
    eq_shield: 384, eq_boots: 100 },
  { name: 'marina', gender: 0, skincolor: 2, hairmodal: 12, haircolor: 6, eq_armor: 150, eq_hat: 310, eq_weapon: 225,
    eq_shield: 423, eq_boots: 108 },
  { name: 'tobias', gender: 1, skincolor: 3, hairmodal: 15, haircolor: 8, eq_armor: 158, eq_hat: 197, eq_weapon: 288,
    eq_shield: 445, eq_boots: 116 },
  // In a town with its npcs, facing down: a $w lands on the tile below.
  { name: 'scout', gender: 1, skincolor: 0, hairmodal: 2, haircolor: 1, nav_map: 5, nav_x: 12, nav_y: 45,
    nav_direction: 0 },
  // Below the observer's place beside the lockers of map 84 (flows/k-locker.seed.json), facing up: a $w lands there.
  { name: 'keeper', gender: 0, skincolor: 1, hairmodal: 5, haircolor: 3, nav_map: 84, nav_x: 14, nav_y: 3,
    nav_direction: 2 },
];
const WARP_INS = PUPPETS.slice(0, 4);

// Each run's places and looks, set on the stopped server.
function seedFile(outDir) {
  const seed = {
    heroine: { privilege: 4, level: 10, nav_map: 1, nav_x: 12, nav_y: 9, nav_direction: 3, invblob: '1:100:2:10:EOF',
      invblob3: 'EOF', hp_now: 10 },
  };
  for (const { name, ...columns } of PUPPETS) {
    seed[name] = { level: 10, nav_map: 5, nav_x: 14, nav_y: 45, nav_direction: 0, eq_armor: 0, eq_hat: 0,
      eq_weapon: 0, eq_shield: 0, eq_boots: 0, ...columns };
  }
  const file = join(outDir, 'stalls.seed.json');
  writeFileSync(file, JSON.stringify(seed, null, 1) + '\n');
  return file;
}

// The remap window's change: the server's file of map 1 becomes map 116's (far from map 1, its own tiles, larger), so
// the map the client is sent holds tiles it has not drawn; put back afterwards (and if the run fails).
const CHANGED_MAP = 1;
const NEW_MAP_CONTENT = 116;
const mapFile = (outDir, map) => join(outDir, 'server-root', 'maps', `${String(map).padStart(5, '0')}.emf`);
const keptMapFile = (outDir) => `${mapFile(outDir, CHANGED_MAP)}.kept`;
function changeMap(outDir) {
  if (!existsSync(keptMapFile(outDir))) copyFileSync(mapFile(outDir, CHANGED_MAP), keptMapFile(outDir));
  copyFileSync(mapFile(outDir, NEW_MAP_CONTENT), mapFile(outDir, CHANGED_MAP));
}
function restoreMap(outDir) {
  if (!existsSync(keptMapFile(outDir))) return;
  copyFileSync(keptMapFile(outDir), mapFile(outDir, CHANGED_MAP));
  rmSync(keptMapFile(outDir));
}

const stepsOf = (file, replace = {}) => readFileSync(join(HERE, 'flows', file), 'utf8').split(/\r?\n/)
  .map((line) => line.trim()).filter((line) => line && !line.startsWith('#'))
  .map((line) => replace[line] ?? line);

// The observer's scenario after it entered the game. A walk holds the arrow key; a warp-in is a chat command and its
// Enter, then the walk goes on while the player appears.
function scenario() {
  // The control: the same walk with nobody warping in (what the page's own work costs without anything new).
  const steps = ['ingame', 'wait:3000', 'call:begin-walk'];
  for (const at of WARP_INS.keys()) {
    steps.push(`key:${at % 2 ? 'ArrowLeft' : 'ArrowRight'}@1500`, `key:${at % 2 ? 'ArrowRight' : 'ArrowLeft'}@2500`,
      'key:ArrowUp@800', 'key:ArrowDown@800');
  }
  steps.push('wait:1000', 'call:end', 'call:begin-warp-in');
  for (const [at, puppet] of WARP_INS.entries()) {
    steps.push(`key:${at % 2 ? 'ArrowLeft' : 'ArrowRight'}@1500`, `type:$t ${puppet.name}`, 'key:Enter',
      `key:${at % 2 ? 'ArrowRight' : 'ArrowLeft'}@2500`, 'key:ArrowUp@800', 'key:ArrowDown@800');
  }
  // The map she stands on changes under her ($r map: the server reads its file again and sends it, OP_MAP AC_NEW).
  steps.push('wait:1000', 'call:end', 'call:begin-remap', 'call:change-map', 'type:$r map', 'key:Enter',
    'packet:in OP_MAP AC_NEW@20', 'wait:1500', 'key:ArrowRight@1500', 'key:ArrowLeft@1500', 'wait:1000', 'call:end',
    'call:restore-map');
  steps.push('call:begin-town', 'type:$w scout', 'key:Enter', 'packet:in OP_MAP@20',
    'wait:1500', 'key:ArrowDown@2000', 'key:ArrowLeft@2000', 'key:ArrowUp@2000', 'key:ArrowRight@2000', 'wait:1000',
    'call:end', 'call:begin-locker', 'type:$w keeper', 'key:Enter', 'packet:in OP_MAP@20', 'wait:2500',
    'click:344,142', 'packet:out OP_LOCKER AC_OPEN', 'packet:in OP_LOCKER AC_OPEN@15', 'wait:2000', 'shot:locker',
    'call:end', 'call:report');
  return steps;
}

async function main() {
  const build = process.argv[2];
  if (!build || build.startsWith('--')) throw new Error('usage: node stalls.mjs <0.3.29K build dir> [options]');
  const root = resolve(build);
  if (clientVersion(root) !== '0.3.29k') throw new Error(`${root} is not a 0.3.29K page (its verity-site.json)`);
  const outDir = resolve(option('--out', join(REPO, 'out', 'e2e-stalls')));
  mkdirSync(outDir, { recursive: true });
  const name = option('--name', 'stalls');
  const latency = Number(option('--latency', '0'));
  const gateMs = Number(option('--gate-ms', '16'));
  const profileDir = option('--profile', '') ? resolve(option('--profile', '')) : null;
  const webPort = Number(option('--web-port', '0'));
  const query = option('--query', '');
  const tracing = process.argv.includes('--trace');
  const warm = process.argv.includes('--warm');
  const log = (who) => (line) => console.log(`[${who}] ${line}`);

  // The accounts and characters, made once through the game's own forms against a fresh server.
  const made = existsSync(join(outDir, 'server-root', 'data', 'endless_db.sqlite'));
  if (!made) {
    const game = await startGameServer(outDir, SERVER_SETTINGS, false);
    try {
      const overrides = { 'assets/config/setup.ini': setupIniFor(REPO, game.wsPort, undefined, '0.3.29k') };
      for (const character of ['heroine', ...PUPPETS.map((puppet) => puppet.name)]) {
        const account = character === 'heroine' ? 'tester' : character;
        const steps = stepsOf('k-new-player.steps', { 'type:tester': `type:${account}`,
          'type:heroine': `type:${character}` });
        const result = await runSession({ repo: REPO, root, outDir, name: `make-${character}`, steps, overrides,
          serverLog: game.log, log: log(`make ${character}`) });
        if (result.errors.length) throw new Error(`making ${character}: ${result.errors.join('; ')}`);
      }
    } finally {
      await game.stop();
    }
  }
  restoreMap(outDir);
  console.log(`seeded ${seedCharacters(outDir, seedFile(outDir)).join(', ')}`);
  // Every browser connects from 127.0.0.1: the original's server.ini lets 2 connections share an address.
  const serverIni = join(outDir, 'server-root', 'config', 'server.ini');
  writeFileSync(serverIni, readFileSync(serverIni, 'latin1').replace(/^MaxClones\s*=.*$/m,
    `MaxClones = ${PUPPETS.length + 1}`), 'latin1');

  const game = await startGameServer(outDir, SERVER_SETTINGS, true);
  const overrides = { 'assets/config/setup.ini': setupIniFor(REPO, game.wsPort, undefined, '0.3.29k') };
  let observerDone;
  const done = new Promise((resolvePromise) => { observerDone = resolvePromise; });
  // The others enter one after another (each browser's start and login under the load of all the others missed the
  // menu's first click), and stay in the game until the observer is done. One that did not get in (its browser's
  // start on a loaded machine) is started once more; the measured player is the observer, never a puppet.
  const puppetSessions = [];
  const missing = [];
  for (const puppet of PUPPETS) {
    let entered = false;
    for (let attempt = 1; attempt <= 2 && !entered; attempt += 1) {
      let signal;
      const inGame = new Promise((resolvePromise) => { signal = resolvePromise; });
      const steps = [...stepsOf('k-enter-game.steps', { 'type:tester': `type:${puppet.name}` }), 'ingame',
        'call:ready', 'call:hold'];
      puppetSessions.push(runSession({ repo: REPO, root, outDir, name: `puppet-${puppet.name}`, steps, overrides,
        serverLog: game.log, log: log(puppet.name), waitMs: START_WAIT_MS,
        hooks: { ready: async () => signal(true), hold: async () => done } })
        .catch((error) => ({ errors: [error.message] }))
        .finally(() => signal(false)));
      entered = await inGame;
      if (!entered) console.log(`[${puppet.name}] not in the game (attempt ${attempt})`);
    }
    if (!entered) missing.push(puppet.name);
  }
  if (missing.length) {
    observerDone();
    await Promise.all(puppetSessions);
    await game.stop();
    throw new Error(`not in the game: ${missing.join(', ')}`);
  }

  let report = null;
  // With --trace each window is also traced (the long tasks' insides, lib/stalls.mjs traceLongTasks).
  const traces = {};
  let stopTrace = null;
  let open = null;
  const begin = (label) => async (page) => {
    await beginWindow(page, label);
    open = label;
    stopTrace = tracing ? await startTrace(page) : null;
  };
  const hooks = {
    install: (page) => installStallProbe(page),
    'begin-walk': begin('walk'),
    'begin-warp-in': begin('warp-in'),
    'begin-remap': begin('remap'),
    'change-map': async () => changeMap(outDir),
    'restore-map': async () => restoreMap(outDir),
    'begin-town': begin('town'),
    'begin-locker': begin('locker'),
    end: async (page) => {
      await endWindow(page);
      if (stopTrace) traces[open] = await stopTrace();
    },
    report: async (page) => {
      const data = await collectStalls(page);
      report = { name, latencyMs: latency, gateMs, windows: data.windows.map((window) => ({
        ...analyseWindow(data, window), longTasks: traces[window.name]?.slice(0, 30) ?? [] })),
      bytesByAsset: bytesByAsset(data), waits: data.waits, requests: data.requests, asked: data.asked };
    },
  };
  const steps = ['call:install', ...stepsOf('k-enter-game.steps'), ...scenario()];
  let observer;
  try {
    observer = await runSession({ repo: REPO, root, outDir, name, steps, overrides, serverLog: game.log,
      log: log('observer'), waitMs: START_WAIT_MS, hooks, profileDir, webPort, query, typing: TYPING.human,
      throttle: latency > 0 ? { latency, downloadThroughput: -1, uploadThroughput: -1 } : null })
      .catch((error) => ({ errors: [error.message] }));
  } finally {
    observerDone();
    await Promise.all(puppetSessions);
    await game.stop();
    restoreMap(outDir);
    writeFileSync(join(outDir, `${name}-server.log`), game.log.join('\n') + '\n');
  }
  const problems = [...observer.errors];
  if (!report) problems.push('no report: the scenario did not finish');
  if (report) {
    writeFileSync(join(outDir, `${name}-stalls.json`), JSON.stringify(report, null, 1) + '\n');
    for (const window of report.windows) {
      console.log(`window ${window.name}: longest stall ${window.longestStallMs} ms (waits ${window.longestWaitMs} ms, `
        + `one task ${window.longestBusyMs} ms), ${window.stallsOver8Ms} over 8 ms, ${window.reads} reads `
        + `(${window.networkReads} from the network), longest read ${window.longestReadMs} ms, `
        + `longest frame gap ${window.longestFrameGapMs} ms`);
      for (const stall of window.stalls.slice(0, 5)) {
        const causes = stall.causes.slice(0, 6).map((cause) => `${cause.what} ${cause.ms} ms ${cause.from ?? ''}`);
        console.log(`  ${stall.ms} ms ${stall.kind}: ${causes.join(', ')}${stall.causes.length > 6 ? ', ...' : ''}`);
      }
      for (const task of window.longTasks.slice(0, 5)) {
        console.log(`  task ${task.ms} ms: ${task.inside.map(([what, ms]) => `${what} ${ms}`).join(', ')}`);
      }
    }
    // The windows with no warp of the observer's own (no loading screen): every wait on assets under the gate, a map
    // prefetch's too (the same map's, as a refresh of what is in view runs it).
    for (const label of ['walk', 'warp-in']) {
      const window = report.windows.find((each) => each.name === label);
      if (!window) problems.push(`no ${label} window`);
      else if (window.longestWaitMs >= gateMs) {
        problems.push(`${label}: the game waited ${window.longestWaitMs} ms on assets, the gate is under ${gateMs} ms`);
      }
    }
    // Nothing the game waited on while it played came from the network (a map's own prefetch on its loading screen
    // aside): not a figure's bitmap, not the new map's tiles after a warp or a change of the map (A013), not a
    // window's art.
    for (const label of ['remap', 'town', 'locker']) {
      if (!report.windows.some((each) => each.name === label)) problems.push(`no ${label} window`);
    }
    for (const window of report.windows) {
      if (window.networkReads) problems.push(`${window.name}: ${window.networkReads} reads waited for the network`);
    }
    // A later visit downloads nothing: not the menu's art before the game, not a sound.
    const downloads = report.requests.filter((request) => request.transferred > 0);
    console.log(`asset downloads: ${downloads.length}, ${downloads.reduce((sum, request) => sum + request.bytes, 0)} `
      + `bytes${downloads.length ? `: ${downloads.slice(0, 8).map((request) => request.url).join(', ')}` : ''}`);
    if (warm && downloads.length) problems.push(`a warm visit downloaded ${downloads.length} assets`);
  }
  console.log(problems.length ? `STALLS RESULT FAIL: ${problems.join('; ')}` : 'STALLS RESULT ok');
  process.exitCode = problems.length ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
