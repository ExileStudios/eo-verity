// Cold-start stress run: the new-player flow (flows/new-player.steps) N times, each against a fresh game server,
// across two start conditions and two typing speeds, judged by what the server stored.
//
// Usage: node stress.mjs <build dir> [--count N] [--offset K] [--out FILE] [--start cold|warm] [--typing NAME]
//                        [--load N]
//
// Run i (counting from --offset, so a long matrix can be split into jobs that each end on their own):
//   start:  even i cold: a fresh browser profile and a static server that forbids caching, so the wasm is
//           downloaded and compiled again and IndexedDB starts empty. Odd i warm: one persistent profile
//           (out/e2e/stress-profile) and a static server that lets the browser cache; it and the game server keep
//           their ports across runs and jobs (out/e2e/stress-ports.json), as a returning player's install sees.
//   typing: human (key held 120 ms, 120 ms apart) for i % 4 in {0, 1}, burst (36 ms, 24 ms apart) otherwise.
// --load N keeps N threads of the harness spinning through every run of the job (a busy machine; lib/load.mjs).
// --typing NAME types every run at one speed of lib/session.mjs TYPING (stalled: the page's thread held before each
// key-up). --start cold|warm runs only the runs of that start condition in the range (a diagnosis of one of them).
// A run whose trace shows the harness itself held a key past the original's 480 ms repeat delay (a starved harness
// process) is marked "harness": the original would have typed that key again too.
// Verdict per run, from the server's SQLite database after the server stopped: one account "tester" with real name
// "test user", location "home", email "me@example.com", and one character "heroine" on it. A Tab that moved focus
// twice, or a dropped or doubled key, shows up as a wrong field. Each result is appended to --out (JSON lines).
// Prints "STRESS RESULT ok n/n" or "STRESS RESULT FAIL k/n".
import { appendFileSync, existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import { fileURLToPath } from 'node:url';
import { provedFreePort, startGameServer } from './lib/gameserver.mjs';
import { startLoad } from './lib/load.mjs';
import { startStaticServer } from './lib/servers.mjs';
import { TYPING, readSteps, runSession, setupIniFor } from './lib/session.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');
const EXPECTED = { account: 'tester', realname: 'test user', location: 'home', email: 'me@example.com' };
const CHARACTER = 'heroine';

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

// The warm runs' ports, kept across jobs in out/e2e/stress-ports.json: { web, ws }. The browser caches by origin
// (the web port), and the warm profile keeps the setup.ini the client saved, which names the game server's port, as
// a returning player's install does; so both stay the same from run to run.
function readWarmPorts(outDir) {
  const file = join(outDir, 'stress-ports.json');
  return existsSync(file) ? JSON.parse(readFileSync(file, 'utf8')) : { web: 0, ws: 0 };
}

function saveWarmPorts(outDir, ports) {
  writeFileSync(join(outDir, 'stress-ports.json'), JSON.stringify(ports) + '\n');
}

/** The warm static server: on the kept port while it is free, else on a new proved-free one (then cold once). */
async function startWarmWeb(root, outDir, ports, overrides) {
  const mounts = { 'assets/': join(REPO, 'assets') };
  if (ports.web) {
    try {
      return await startStaticServer(root, mounts, overrides, { cache: true, port: ports.web });
    } catch {
      // Taken since: a new port below.
    }
  }
  ports.web = await provedFreePort();
  saveWarmPorts(outDir, ports);
  return startStaticServer(root, mounts, overrides, { cache: true, port: ports.web });
}

// The original repeats a held key after 40 ticks of the 12 ms multimedia timer.
const REPEAT_DELAY_MS = 40 * 12;

/**
 * From the page's trace (lib/session.mjs): how long each key was really held (key-up timeStamp minus key-down
 * timeStamp) and how late the page handled key events, or null without a trace.
 */
function keyTiming(file) {
  if (!existsSync(file)) return null;
  const { keys } = JSON.parse(readFileSync(file, 'utf8'));
  const downAt = new Map();
  const holds = [];
  for (const key of keys) {
    if (key.type === 'keydown' && !downAt.has(key.code)) downAt.set(key.code, key.stamp);
    if (key.type === 'keyup' && downAt.has(key.code)) {
      holds.push(key.stamp - downAt.get(key.code));
      downAt.delete(key.code);
    }
  }
  const late = keys.map((key) => key.late);
  return { events: keys.length, max_hold_ms: Math.max(0, ...holds), max_late_ms: Math.max(0, ...late) };
}

function verdict(root) {
  const db = new DatabaseSync(join(root, 'data', 'endless_db.sqlite'), { readOnly: true });
  try {
    const accounts = db.prepare('SELECT account, realname, location, email FROM endl_accounts').all();
    const characters = db.prepare('SELECT name, ident_account FROM endl_characters').all();
    const problems = [];
    if (accounts.length !== 1) problems.push(`${accounts.length} accounts`);
    const account = accounts[0] ?? {};
    for (const [field, value] of Object.entries(EXPECTED)) {
      if (account[field] !== value) problems.push(`${field} ${JSON.stringify(account[field])}`);
    }
    if (characters.length !== 1 || characters[0].name !== CHARACTER) {
      problems.push(`characters ${JSON.stringify(characters.map((row) => row.name))}`);
    }
    return { accounts, characters: characters.map((row) => row.name), problems };
  } finally {
    db.close();
  }
}

async function main() {
  const root = process.argv[2];
  if (!root || root.startsWith('--')) throw new Error('usage: node stress.mjs <build dir> [options]');
  const count = Number(option('--count', '20'));
  const only = option('--start', '');
  const typingOverride = option('--typing', '');
  const loadThreads = Number(option('--load', '0'));
  if (typingOverride && !TYPING[typingOverride]) {
    throw new Error(`--typing is one of ${Object.keys(TYPING).join(', ')}`);
  }
  const offset = Number(option('--offset', '0'));
  const outDir = join(REPO, 'out', 'e2e');
  const results = resolve(option('--out', join(outDir, 'stress.jsonl')));
  mkdirSync(outDir, { recursive: true });
  const steps = readSteps([join(HERE, 'flows', 'new-player.steps')]);
  const profileDir = join(outDir, 'stress-profile');
  const load = loadThreads > 0 ? startLoad(loadThreads) : null;
  let warm = null;
  const warmOverrides = {};
  const ports = readWarmPorts(outDir);
  let failures = 0;
  let ran = 0;
  try {
    for (let i = offset; i < offset + count; i += 1) {
      const start = i % 2 === 0 ? 'cold' : 'warm';
      if (only && start !== only) continue;
      const typingName = typingOverride || (i % 4 < 2 ? 'human' : 'burst');
      const name = `stress-${String(i).padStart(2, '0')}-${start}-${typingName}`;
      const began = Date.now();
      const lines = [];
      const log = (line) => {
        lines.push(`${((Date.now() - began) / 1000).toFixed(3)} ${line}`);
        console.log(`[${name}] ${line}`);
      };
      const game = await startGameServer(outDir, {}, false, { port: start === 'warm' ? ports.ws : 0 });
      // A warm profile seeded its setup.ini on its first run; a moved game server port would make the run fail
      // for the harness's sake, so the result says so.
      const wsMoved = start === 'warm' && ports.ws !== 0 && game.wsPort !== ports.ws;
      const overrides = { 'assets/config/setup.ini': setupIniFor(REPO, game.wsPort) };
      let web = null;
      if (start === 'warm') {
        if (ports.ws !== game.wsPort) {
          ports.ws = game.wsPort;
          saveWarmPorts(outDir, ports);
        }
        Object.assign(warmOverrides, overrides);
        if (!warm) warm = await startWarmWeb(root, outDir, ports, warmOverrides);
        web = warm;
      }
      let session = { errors: [], mainExit: null };
      let thrown = null;
      try {
        session = await runSession({ repo: REPO, root, outDir, name, steps, overrides, typing: TYPING[typingName],
          profileDir: start === 'warm' ? profileDir : null, serverLog: game.log, web, log });
      } catch (error) {
        thrown = error.message;
      } finally {
        await game.stop();
      }
      writeFileSync(join(outDir, `${name}.log`), lines.join('\n') + '\n');
      writeFileSync(join(outDir, `${name}-server.log`), game.log.join('\n') + '\n');
      const judged = verdict(game.root);
      const problems = [...judged.problems, ...session.errors, ...(thrown ? [thrown] : [])];
      if (session.mainExit !== null) problems.push(`main exited ${session.mainExit}`);
      const startedAt = lines.find((line) => line.endsWith(' started'));
      const keys = keyTiming(join(outDir, `${name}-trace.json`));
      // A key the harness itself held past the original's key repeat delay types again in the original too: such a
      // run says nothing about the client, and is reported as the harness's.
      const harness = keys && keys.max_hold_ms >= REPEAT_DELAY_MS ? `harness held a key ${keys.max_hold_ms} ms` : null;
      const result = { run: i, name, start, typing: typingName, load: loadThreads, ok: problems.length === 0, problems,
        harness,
        ws_moved: wsMoved, started_s: startedAt ? Number(startedAt.split(' ')[0]) : null,
        total_s: (Date.now() - began) / 1000, keys, account: judged.accounts[0] ?? null,
        characters: judged.characters };
      appendFileSync(results, JSON.stringify(result) + '\n');
      console.log(`[${name}] ${result.ok ? 'ok' : `FAIL ${problems.join('; ')}`}${harness ? ` (${harness})` : ''}`);
      if (!result.ok) failures += 1;
      ran += 1;
    }
  } finally {
    if (warm) warm.server.close();
    if (load) await load.stop();
  }
  console.log(failures ? `STRESS RESULT FAIL ${failures}/${ran}` : `STRESS RESULT ok ${ran}/${ran}`);
  process.exitCode = failures ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
