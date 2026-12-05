// Runs the web client in headless Chrome (lib/session.mjs): serves the build with the user's assets/ beside it,
// waits for the game to start, plays a list of steps, and saves screenshots of the canvas in out/e2e/.
//
// Usage: node client.mjs <build dir> [--server] [--server-reuse] [--server-port N]
//                        [--server-setting section.key=value]...
//                        [--password-hash legacy|argon2id] [--wait-ms N] [--name NAME]
//                        [--steps-file FILE]... [--steps "step;step;..."] [--out DIR] [--ws-port N]
//                        [--seed FILE] [--query Q] [--throttle slow3g|fast3g|dsl|home] [--profile DIR]
//                        [--service-workers] [--web-port N] [--viewport WxH] [--soak MINUTES] [--soak-assert]
//                        [--perf-seconds S] [--perf-rates 1,4,6] [--cpu-seconds S] [--cpu-walk]
//                        [--cpu-throttle N] [--typing NAME] [--setup Key=value]... [--jitter-assert]
//                        [--site FILE|missing] [--tls DIR] [--host-map NAME] [--server-wss] [--ws-proxy PATH]
//                        [--swap-site DIR] [--device-scale-factor R]
//
// --server  starts the repository's verity-server (lib/gameserver.mjs) and serves a setup.ini whose Host=/Port=
//           point at its WebSocket listener; the run stops that PID, and only that PID, at the end.
//           --server-reuse keeps the last run's out/e2e/server-root and its database (the accounts and characters
//           an earlier flow made); without it every run starts from a fresh folder. --server-setting adds a key to a
//           section of its config/verity.ini; --password-hash is [security] password_hash (docs/server/CONFIG.md).
//           --server-port N: its WebSocket port (one a test bind shows free), so a --profile's second visit, whose
//           kept setup.ini names the first visit's server, reaches it.
// --site FILE  serves FILE as the page's verity-site.json (the site's settings); --site missing answers it with a 404.
// An operator's site (tests/e2e/operator.mjs; docs/OPERATING.md, "Site configuration"):
// --tls DIR    serves the page over https with DIR's self-signed certificate (lib/tls.mjs makes it), which the
//           browser takes; the game then dials wss://.
// --host-map NAME  the browser resolves NAME to 127.0.0.1 (nothing is looked up); the page is opened by it and the
//           served setup.ini names it as Host=, as a site with its own domain does.
// --server-wss  with --server and --tls: the game server's WebSocket listener is wss:// with that certificate.
// --ws-proxy PATH  with --server: a path-routing proxy (lib/proxy.mjs; TLS with --tls) forwards PATH to the game
//           server, whose ws_path is PATH; setup.ini's Port= is the proxy's. The site's "server.path" (--site) must
//           be PATH for the page to reach it.
// --seed FILE  with --server-reuse: sets columns of existing characters before the server starts (lib/seed.mjs).
//           The file is JSON, { "character": { "column": value } }; a string value is stored as text, a number as is,
//           e.g. { "heroine": { "privilege": 4, "invblob": "1:5000:21:1:EOF" } }.
// --query Q    appended to the page's URL (prefetch=0 turns the idle asset prefetch off).
// --throttle   a network profile for the page (lib/session.mjs THROTTLE). --profile DIR: a persistent browser profile
//           (its IndexedDB and HTTP caches kept: a second visit). --service-workers: let the page register its service
//           worker (blocked otherwise). --web-port N: serve the page on port N (one netstat shows free), so a
//           --profile's second visit has the same origin, and its caches; the browser may then keep what it is sent.
// --out     the folder for screenshots, logs and the server folder (default out/e2e), so two runs can go at once.
// --viewport WxH  the browser window (default 800x600). --device-scale-factor R: its devicePixelRatio (default 1;
//           1.25 or 1.5: a screen at 125% or 150%; a browser zoom multiplies it: 1.375 is 110% on a screen at 125%).
// --cpu-throttle N  Chrome's CPU throttling (4, 6: a slow phone) for the whole session. --typing NAME: how type: steps
//           press keys, one of lib/session.mjs TYPING (default human; fast = pressed and released within one frame,
//           late and lag500 = the keys reach the page late, in bursts).
// --soak MINUTES  the step call:soak plays that long in game (lib/soak.mjs), a sample a minute, written to
//           NAME-soak.json; --soak-assert fails the run when anything keeps growing (assertSteady).
// --perf-seconds S, --perf-rates R,R  the step call:perf walks S seconds (default 20) at each CPU throttle rate
//           (default 1,4,6) and writes the frame pacing and costs to NAME-perf.json (lib/perf.mjs).
// --cpu-seconds S, --cpu-walk  the step call:cpu profiles the main thread for S seconds (default 15), standing still
//           or walking, and writes the functions by self time to NAME-cpu.json (lib/profile.mjs).
// --jitter-assert  the step call:jitter (a 0.3.29K test build in game; lib/jitter.mjs) walks in Modern, idle and under
//           load, with and without key repeat, writes NAME-jitter.json, and fails the run on any frame that stalls,
//           steps back or unevenly, moves the own player, or puts the radar or overlay off their share of the view.
// --setup Key=value  sets that line of the served setup.ini (Music=on: the shipped file has the music off).
//           --setup-spelled: its Host= and Port= lines written " host = H" and "port =  P" (the original reads them
//           the same).
// --swap-site DIR  the page is served from a copy of the build's page files (OUT/site); the step call:site-swap puts
//           the page files of DIR (another build) in their place mid-session, as a deploy under an open page does.
// --ws-port N  instead of --server: a game server already running on 127.0.0.1:N that this session started.
//           --ws-host H: on that private LAN address of this machine instead (needs a --play-lan build).
// Steps:    see lib/session.mjs. A steps file has one step per line ('#' starts a comment); several --steps-file
//           run in order, then --steps.
// Prints "CLIENT RESULT ok" when the client started, every step ran, and no page error came.
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { startGameServer } from './lib/gameserver.mjs';
import { seedCharacters } from './lib/seed.mjs';
import { FORBIDDEN_PORT, LOOPBACK, checkBindHost } from './lib/servers.mjs';
import { startPathProxy } from './lib/proxy.mjs';
import { selfSignedCertificate } from './lib/tls.mjs';
import { TYPING, clientVersion, readSteps, runSession, setupIniFor } from './lib/session.mjs';
import { perf } from './lib/perf.mjs';
import { mapDrawHooks } from './lib/mapdraw.mjs';
import { musicHooks } from './lib/music.mjs';
import { drawRateHooks } from './lib/drawrate.mjs';
import { jitterHooks } from './lib/jitter.mjs';
import { consoleHooks, copySite, reconnectHooks, siteBuild } from './lib/reconnect.mjs';
import { profile } from './lib/profile.mjs';
import { assertSteady, soak } from './lib/soak.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

function options(name) {
  const values = [];
  process.argv.forEach((arg, at) => {
    if (arg === name && process.argv[at + 1]) values.push(process.argv[at + 1]);
  });
  return values;
}

async function main() {
  const build = process.argv[2];
  if (!build || build.startsWith('--')) throw new Error('usage: node client.mjs <build dir> [options]');
  const name = option('--name', 'client');
  const typing = TYPING[option('--typing', 'human')];
  if (!typing) throw new Error(`--typing is one of ${Object.keys(TYPING).join(', ')}`);
  const steps = readSteps(options('--steps-file'), option('--steps', ''));
  const outDir = resolve(option('--out', join(REPO, 'out', 'e2e')));
  mkdirSync(outDir, { recursive: true });
  // --swap-site DIR: the page is served from a copy of the build's page (OUT/site), which call:site-swap replaces
  // with DIR's (lib/reconnect.mjs).
  const swapTo = option('--swap-site', '');
  const root = swapTo ? join(outDir, 'site') : build;
  if (swapTo) {
    copySite(build, root);
    console.log(`page served from ${root} (build ${siteBuild(root)}); call:site-swap brings ${siteBuild(swapTo)}`);
  }

  let game = null;
  let proxy = null;
  const overrides = {};
  const hostMap = option('--host-map', '');
  const tlsDir = option('--tls', '');
  const certificate = tlsDir ? selfSignedCertificate(resolve(tlsDir), hostMap ? [hostMap] : []) : null;
  const wsProxyPath = option('--ws-proxy', '');
  if (process.argv.includes('--server')) {
    const settings = {};
    for (const pair of options('--server-setting')) {
      const match = /^(\w+)\.(\w+)=(.*)$/.exec(pair);
      if (!match) throw new Error(`--server-setting wants section.key=value, got ${pair}`);
      settings[match[1]] = { ...settings[match[1]], [match[2]]: match[3] };
    }
    if (process.argv.includes('--server-wss')) {
      if (!certificate) throw new Error('--server-wss needs --tls');
      settings.network = { ...settings.network, wss_enabled: 'on', cert_file: certificate.certFile,
        key_file: certificate.keyFile };
    }
    if (wsProxyPath) settings.network = { ...settings.network, ws_path: wsProxyPath };
    const passwordHash = option('--password-hash', '');
    if (passwordHash) settings.security = { ...settings.security, password_hash: passwordHash };
    const reuse = process.argv.includes('--server-reuse');
    const seed = option('--seed', '');
    if (seed) {
      if (!reuse) throw new Error('--seed changes the characters of an earlier run: it needs --server-reuse');
      console.log(`seeded ${seedCharacters(outDir, seed).join(', ')} from ${seed}`);
    }
    game = await startGameServer(outDir, settings, reuse, { port: Number(option('--server-port', '0')) });
    if (option('--server-port', '') && game.wsPort !== Number(option('--server-port', '0'))) {
      throw new Error(`--server-port ${option('--server-port', '')} is taken`);
    }
    console.log(`server pid ${game.pid}, ws ${LOOPBACK}:${game.wsPort}`);
    let port = game.wsPort;
    if (wsProxyPath) {
      proxy = await startPathProxy({ path: wsProxyPath, target: game.wsPort,
        tls: certificate && { key: certificate.key, cert: certificate.cert } });
      console.log(`proxy ${certificate ? 'wss' : 'ws'} ${LOOPBACK}:${proxy.port}${wsProxyPath} -> ws ${game.wsPort}`);
      port = proxy.port;
    }
    overrides['assets/config/setup.ini'] = setupIniFor(REPO, port, hostMap || LOOPBACK, clientVersion(root));
  } else if (option('--ws-port', '')) {
    // A game server this session started earlier (its PID is ours), on 127.0.0.1 (or --ws-host, a private LAN
    // address of this machine: the play session's server, with a play build) at this port.
    const port = Number(option('--ws-port', ''));
    if (!(port > 1024) || port === FORBIDDEN_PORT) throw new Error(`--ws-port ${port} is not allowed`);
    overrides['assets/config/setup.ini'] = setupIniFor(REPO, port, checkBindHost(option('--ws-host', LOOPBACK)),
      clientVersion(root));
  } else {
    throw new Error('--server or --ws-port is required: the shipped setup.ini names a live server');
  }
  if (wsProxyPath && !game) throw new Error('--ws-proxy needs --server');
  // --setup Key=value: a line of the served setup.ini (Music=on: the shipped file has the music off).
  for (const pair of options('--setup')) {
    const match = /^(\w+)=(.*)$/.exec(pair);
    if (!match) throw new Error(`--setup wants Key=value, got ${pair}`);
    const text = overrides['assets/config/setup.ini'].toString('latin1');
    const line = new RegExp(`^${match[1]}=[^\\r\\n]*`, 'm');
    if (!line.test(text)) throw new Error(`--setup: setup.ini has no ${match[1]}= line`);
    overrides['assets/config/setup.ini'] = Buffer.from(text.replace(line, `${match[1]}=${match[2]}`), 'latin1');
  }
  // --setup-spelled: the served Host= and Port= lines as " host = H" and "port =  P", which the original's parser
  // reads the same (Config::LoadSettings takes the spaces out and upper-cases each line).
  if (process.argv.includes('--setup-spelled')) {
    const text = overrides['assets/config/setup.ini'].toString('latin1')
      .replace(/^Host=([^\r\n]*)/m, (_, host) => ` host = ${host}`)
      .replace(/^Port=([^\r\n]*)/m, (_, port) => `port =  ${port}`);
    overrides['assets/config/setup.ini'] = Buffer.from(text, 'latin1');
  }
  const site = option('--site', '');
  if (site) overrides['verity-site.json'] = site === 'missing' ? null : readFileSync(resolve(site));
  const [viewWidth, viewHeight] = option('--viewport', '800x600').split('x').map(Number);
  let soakFailures = [];
  const soakHook = async (page) => {
    const rows = await soak(page, { minutes: Number(option('--soak', '5')) });
    writeFileSync(join(outDir, `${name}-soak.json`), JSON.stringify(rows, null, 1) + '\n');
    if (process.argv.includes('--soak-assert')) soakFailures = assertSteady(rows);
  };
  const perfHook = async (page) => {
    const rows = await perf(page, { seconds: Number(option('--perf-seconds', '20')),
      rates: option('--perf-rates', '1,4,6').split(',').map(Number) });
    writeFileSync(join(outDir, `${name}-perf.json`), JSON.stringify(rows, null, 1) + '\n');
  };
  const cpuHook = async (page) => {
    const summary = await profile(page, { seconds: Number(option('--cpu-seconds', '15')),
      walk: process.argv.includes('--cpu-walk') });
    writeFileSync(join(outDir, `${name}-cpu.json`), JSON.stringify(summary, null, 1) + '\n');
  };
  // The reconnect steps replace the game server (lib/reconnect.mjs): `holder.game` is the current one.
  const holder = { game, cleanup: [] };
  const serverLogs = [];
  const consoleFile = option('--console-file', '');
  const swap = swapTo ? { served: root, next: swapTo } : null;
  const reconnect = game ? reconnectHooks(holder, outDir, serverLogs, { site: swap })
    : consoleFile ? consoleHooks(consoleFile) : {};
  let result;
  try {
    result = await runSession({ repo: REPO, root, outDir, name, steps, overrides, typing,
      waitMs: Number(option('--wait-ms', '15000')),
      serverLog: game ? { some: (test) => holder.game.log.some(test) } : null,
      query: option('--query', ''), throttle: option('--throttle', null),
      serviceWorkers: process.argv.includes('--service-workers') ? 'allow' : 'block',
      profileDir: option('--profile', null) ? resolve(option('--profile', null)) : null,
      webPort: Number(option('--web-port', '0')), cpuThrottle: Number(option('--cpu-throttle', '1')),
      // call:server-stop: the game server goes away mid-session (the client must show the original's message).
      viewport: { width: viewWidth, height: viewHeight },
      deviceScaleFactor: Number(option('--device-scale-factor', '1')),
      tls: certificate && { key: certificate.key, cert: certificate.cert }, hostMap: hostMap || null,
      hooks: { 'server-stop': async () => holder.game && holder.game.stop(), soak: soakHook, perf: perfHook,
        cpu: cpuHook, ...reconnect, ...mapDrawHooks(outDir, name), ...musicHooks(outDir, name),
        ...drawRateHooks(outDir, name),
        ...jitterHooks(outDir, name, { assert: process.argv.includes('--jitter-assert') }) } });
  } finally {
    if (proxy) await new Promise((done) => proxy.server.close(done));
    if (holder.game) {
      await holder.game.stop();
      serverLogs.push(...holder.game.log);
      writeFileSync(join(outDir, `${name}-server.log`), serverLogs.join('\n') + '\n');
      console.log(`server pid ${holder.game.pid} stopped`);
      for (const undo of holder.cleanup) undo();
    }
  }
  const { errors, mainExit, consoleErrors } = result;
  // Counted, not failed on: a test that needs a quiet console reads these lines (game-settings.mjs).
  console.log(`console errors: ${consoleErrors.length}`);
  for (const text of consoleErrors) console.log(`[console error] ${text}`);
  if (soakFailures.length) console.log(`SOAK FAIL: ${soakFailures.join('; ')}`);
  const ok = errors.length === 0 && mainExit === null && soakFailures.length === 0;
  console.log(ok ? 'CLIENT RESULT ok'
    : `CLIENT RESULT FAIL: ${errors.join('; ') || (mainExit !== null ? `main exited ${mainExit}` : 'soak')}`);
  process.exitCode = ok ? 0 : 1;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
