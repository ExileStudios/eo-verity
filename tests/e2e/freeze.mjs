// The receive-stall gate: one 0.3.29K player stands in game for a long while, near walking npcs, and every message
// the server sends is timed from its arrival on the page to the pass of the program's loop that reads it
// (lib/freeze.mjs), and every keep-alive (OP_SECURITY AC_SET in) to the client's answer (OP_SECURITY AC_SYN1 out).
// The author's page on eshost (Dec 8 2026): everything around him stopped, then came all at once, and the server
// closed his session for want of the keep-alive's answer.
//
// Usage: node freeze.mjs <0.3.29K build dir> [--out DIR] [--name NAME] [--minutes M] [--create] [--site FILE]
//                        [--seed FILE] [--gate-ms MS] [--hidden-at S] [--hidden-for S] [--net [--net-stall-ms MS]]
// --create  makes the account and character first (flows/k-new-player.steps) in a fresh server folder, then plays.
// --minutes M  how long she stands in game (default 5).
// --hidden-at S --hidden-for S  S seconds in, the page is hidden (a minimised or covered window, another tab in front)
//           for S seconds, then shown again: Chrome's throttling of a hidden page, emulated in the page (lib/freeze.mjs
//           hidePage; headless Chrome never hides a page): timers once a second, after five minutes once a minute.
// --gate-ms MS  fails when a message waited longer than MS for the loop (default 1000), or a keep-alive's answer took
//           longer than MS.
// --net  the network watch instead (flows/freeze-net.steps): the game's connection goes through a proxy that stops
//           it for --net-stall-ms (default 12000), then cuts it: the page's "Network unstable" note must show and go,
//           the stall recorder must have the episode, and the game must reconnect and resume.
// --asset-hang MS  the game enters the world while every asset Range request goes unanswered for MS
//           (flows/freeze-asset.steps): no pass of its loop may wait longer than the gate, nor any keep-alive go
//           unanswered (--gate-ms, by default 16000 here: the asset store's longest wait, a map prefetch's 15 s).
// Writes NAME-freeze.json under --out and prints "FREEZE RESULT ok" or "FREEZE RESULT FAIL".
// Needs VERITY_ASSETS (a 0.3.29K assets folder) and the server's data (VERITY_GAME_DATA or VERITY_SERVER_DATA).
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { hidePage, installFreezeProbe, readFreezeProbe, showPage } from './lib/freeze.mjs';
import { startGameServer } from './lib/gameserver.mjs';
import { seedCharacters } from './lib/seed.mjs';
import { startPathProxy } from './lib/proxy.mjs';
import { LOOPBACK } from './lib/servers.mjs';
import { clientVersion, readSteps, runSession, setupIniFor } from './lib/session.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');
const SETTINGS = { game: { clients: '0.3.29' } };

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

// Each keep-alive in, paired with the next answer out: how long the client took (the tap's times: when the browser's
// network layer saw each frame).
export function keepAliveAnswers(events) {
  const answers = [];
  let asked = null;
  for (const event of events) {
    if (event.dir === 'in' && event.name === 'OP_SECURITY AC_SET') asked = event.t;
    if (event.dir === 'out' && event.name === 'OP_SECURITY AC_SYN1' && asked !== null) {
      answers.push({ at: asked, ms: event.t - asked });
      asked = null;
    }
  }
  if (asked !== null) answers.push({ at: asked, ms: -1 }); // never answered
  return answers;
}

// `net`: the game's connection goes through a proxy on NET_PATH that the hooks can stall and cut (lib/proxy.mjs).
const NET_PATH = '/play';

async function session(build, outDir, name, steps, { reuse, site, hooks, net = null }) {
  const settings = net ? { ...SETTINGS, network: { ws_path: NET_PATH } } : SETTINGS;
  const game = await startGameServer(outDir, settings, reuse);
  console.log(`server pid ${game.pid}, ws ${LOOPBACK}:${game.wsPort}`);
  let port = game.wsPort;
  if (net) {
    net.proxy = await startPathProxy({ path: NET_PATH, target: game.wsPort });
    port = net.proxy.port;
    console.log(`proxy ws ${LOOPBACK}:${port}${NET_PATH} -> ws ${game.wsPort}`);
  }
  const overrides = { 'assets/config/setup.ini': setupIniFor(REPO, port, LOOPBACK, clientVersion(build)) };
  if (site) {
    const json = JSON.parse(readFileSync(resolve(site), 'utf8'));
    if (net) json.server = { ...json.server, path: NET_PATH };
    overrides['verity-site.json'] = Buffer.from(JSON.stringify(json));
  }
  try {
    return await runSession({ repo: REPO, root: build, outDir, name, steps, overrides, hooks,
      serverLog: { some: (test) => game.log.some(test) } });
  } finally {
    if (net) await new Promise((done) => net.proxy.server.close(done));
    await game.stop();
    writeFileSync(join(outDir, `${name}-server.log`), game.log.join('\n') + '\n');
    console.log(`server pid ${game.pid} stopped`);
  }
}

async function main() {
  const build = process.argv[2];
  if (!build || build.startsWith('--')) throw new Error('usage: node freeze.mjs <0.3.29K build dir> [options]');
  const outDir = resolve(option('--out', join(REPO, 'out', 'e2e', 'freeze')));
  const name = option('--name', 'freeze');
  const minutes = Number(option('--minutes', '5'));
  // With --asset-hang the loop may wait on assets up to the asset store's longest (a map prefetch: 15 s).
  const gateMs = Number(option('--gate-ms', process.argv.includes('--asset-hang') ? '16000' : '1000'));
  const hiddenAt = Number(option('--hidden-at', '0'));
  const hiddenFor = Number(option('--hidden-for', '0'));
  const site = option('--site', '');
  mkdirSync(outDir, { recursive: true });
  const flows = join(HERE, 'flows');
  if (process.argv.includes('--create')) {
    const made = await session(build, outDir, `${name}-create`, readSteps([join(flows, 'k-new-player.steps')]),
      { reuse: false, site, hooks: {} });
    if (made.errors.length) throw new Error(`--create: ${made.errors.join('; ')}`);
  }
  const seed = option('--seed', join(flows, 'freeze.seed.json'));
  console.log(`seeded ${seedCharacters(outDir, seed).join(', ')} from ${seed}`);
  let probe = null;
  const failures0 = [];
  const hooks = {
    'freeze-probe': installFreezeProbe,
    'freeze-stand': async (page) => {
      const started = Date.now();
      const end = started + minutes * 60_000;
      // Hidden: Chrome's throttling of a hidden page (lib/freeze.mjs hidePage), its timers at the browser's wake-ups
      // once a second, and after five minutes hidden once a minute (intensive wake-up throttling).
      let hiddenAlign = 0;
      while (Date.now() < end) {
        const s = (Date.now() - started) / 1000;
        const wanted = hiddenFor > 0 && s >= hiddenAt && s < hiddenAt + hiddenFor
          ? (s - hiddenAt < 300 ? 1000 : 60_000) : 0;
        if (wanted !== hiddenAlign) {
          if (wanted) await hidePage(page, wanted);
          else await showPage(page);
          hiddenAlign = wanted;
          console.log(`freeze ${Math.round(s)}s: page ${wanted ? `hidden, timers every ${wanted} ms` : 'shown'} `
            + `(${await page.evaluate(() => document.visibilityState)})`);
        }
        await page.waitForTimeout(5000);
        const now = await readFreezeProbe(page);
        if (now && Math.round(s) % 60 < 5) {
          console.log(`freeze ${now.seconds}s: ${now.messages} in, ${now.sends} out, ${now.waits} waits, waited `
            + `p50 ${now.waitedP50} p99 ${now.waitedP99} max ${now.waitedMax} ms, passes over 250 ms ${now.passCount}`);
        }
      }
      probe = await readFreezeProbe(page);
    },
  };
  // --net: the network watch (verity-loader.js netWatch). The connection stops for NET_STALL_MS: the page's note
  // shows, then goes once messages flow again; then the connection is cut: the game's "Reconnecting" box, and the
  // game resumes on a new connection.
  const net = process.argv.includes('--net') ? {} : null;
  const netChecks = [];
  const noteShown = (page) => page.evaluate(() => Boolean(window.verityNetworkNote && window.verityNetworkNote()));
  const waitFor = async (page, test, ms) => {
    const until = Date.now() + ms;
    while (Date.now() < until) {
      if (await test()) return Date.now() + ms - until;
      await page.waitForTimeout(250);
    }
    return -1;
  };
  if (net) {
    const stallMs = Number(option('--net-stall-ms', '12000'));
    hooks['net-stall'] = async (page) => {
      const before = await noteShown(page);
      net.proxy.stall(stallMs);
      const shownAfter = await waitFor(page, () => noteShown(page), stallMs);
      const goneAfter = shownAfter >= 0 ? await waitFor(page, async () => !(await noteShown(page)), 15_000) : -1;
      const stalls = await page.evaluate(() => (window.verityStalls ? window.verityStalls() : []));
      const episode = stalls.filter((r) => r.kind === 'network unstable').pop() ?? null;
      netChecks.push({ check: 'stall', stallMs, before, shownAfter, goneAfter, episode });
      console.log(`net-stall ${stallMs} ms: note before ${before}, shown after ${shownAfter} ms, gone ${goneAfter} ms `
        + `later; recorded ${JSON.stringify(episode)}`);
    };
    hooks['net-drop'] = async (page) => {
      net.proxy.drop();
      const reconnecting = await waitFor(page, () => page.evaluate(() => Boolean(Module.verityReconnecting)), 10_000);
      const back = () => page.evaluate(() => !Module.verityReconnecting && Module.verityOnline);
      const resumed = reconnecting >= 0 ? await waitFor(page, back, 60_000) : -1;
      const note = await noteShown(page);
      netChecks.push({ check: 'drop', reconnecting, resumed, note });
      console.log(`net-drop: reconnecting after ${reconnecting} ms, resumed ${resumed} ms later, note ${note}`);
    };
  }
  // --asset-hang MS: from call:asset-hang on, every asset request with a Range header (a bitmap from a pack, the
  // game's own read or a prefetch) gets no answer for MS, as from a dead connection the browser reused: the game
  // enters the world with every new bitmap held back (flows/freeze-asset.steps).
  const hangMs = Number(option('--asset-hang', '0'));
  let hung = 0;
  hooks['asset-hang'] = async (page) => {
    const until = Date.now() + hangMs;
    await page.route('**/*', async (route) => {
      const request = route.request();
      if (!request.headers().range || Date.now() >= until) return route.continue();
      hung += 1;
      await new Promise((done) => setTimeout(done, Math.max(0, until - Date.now())));
      // The page may have given the request up meanwhile.
      await route.continue().catch(() => {});
    });
    console.log(`asset-hang: Range requests get no answer for ${hangMs} ms`);
  };
  const flow = net ? 'freeze-net.steps' : hangMs ? 'freeze-asset.steps' : 'freeze.steps';
  const steps = readSteps([join(flows, flow)]);
  const result = await session(build, outDir, name, steps, { reuse: true, site, hooks, net });
  const answers = keepAliveAnswers(result.packets?.events ?? []);
  for (const check of netChecks) {
    if (check.check === 'stall') {
      if (check.before) failures0.push('the network note showed before the stall');
      if (check.shownAfter < 0) failures0.push(`the network note did not show in a ${check.stallMs} ms stall`);
      if (check.goneAfter < 0) failures0.push('the network note stayed after the stall');
      if (!check.episode) failures0.push('the stall recorder has no "network unstable" episode');
    } else if (check.reconnecting < 0 || check.resumed < 0) {
      failures0.push('a cut connection did not reconnect and resume');
    } else if (check.note) {
      failures0.push('the network note showed over the resumed game');
    }
  }
  if (net && netChecks.length < 2) failures0.push('the net- steps did not run');
  if (hangMs) {
    console.log(`asset-hang: ${hung} requests held`);
    if (!hung) failures0.push('asset-hang held no request: the game read nothing from the network');
  }
  const slowAnswers = answers.filter((a) => a.ms < 0 || a.ms > gateMs);
  const failures = [...result.errors, ...failures0];
  if (!probe) failures.push('the probe read nothing (the stand step did not run)');
  else {
    if (probe.waitedMax > gateMs) failures.push(`a message waited ${probe.waitedMax} ms for the loop (gate ${gateMs})`);
    if (probe.messages < minutes * 20) failures.push(`only ${probe.messages} messages in ${minutes} min`);
  }
  if (slowAnswers.length) failures.push(`${slowAnswers.length} keep-alive answers over ${gateMs} ms or missing`);
  // The server pings every 20 to 30 s (its tick, Packets::Game_Tick); only so many are expected.
  if (answers.length < Math.floor((minutes * 60) / 40)) {
    failures.push(`only ${answers.length} keep-alives answered`);
  }
  const { arrivals, waited, outs, ...summary } = probe ?? {};
  writeFileSync(join(outDir, `${name}-freeze.json`), JSON.stringify({ summary, answers, arrivals, waited, outs },
    null, 1) + '\n');
  console.log(`freeze summary ${JSON.stringify({ ...summary, hidden: undefined })}`);
  console.log(`keep-alive answers (ms): ${answers.map((a) => a.ms).join(' ')}`);
  for (const failure of failures) console.log(`FAIL ${failure}`);
  console.log(`FREEZE RESULT ${failures.length ? 'FAIL' : 'ok'}`);
  process.exitCode = failures.length ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  console.log('FREEZE RESULT FAIL');
  process.exitCode = 1;
});
