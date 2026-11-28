// The repository's verity-server for the client e2e runs: a fresh server folder under out/e2e/, SQLite, the
// WebSocket listener only (tcp off) on 127.0.0.1 and a high port proved free, port 8078 forbidden. The harness
// starts the process, keeps its PID, and stops only that PID.
//
// VERITY_SERVER_BIN: the folder holding verity-server.exe and verity-dbtool.exe (default: this repository's
//   windows-clang build, build/windows-clang/server). The two programs are copied into out/e2e/server-bin first, so a
//   rebuild in that tree cannot change them under a run.
// VERITY_SERVER_DATA: the original server's data folder (config/, maps/, pub/, quests/ ...), copied, never changed;
//   default VERITY_GAME_DATA's GameServer/src (VERITY_GAME_DATA: a folder laid out as the 0.0.28 archive).
import { execFileSync, spawn } from 'node:child_process';
import { copyFileSync, cpSync, existsSync, mkdirSync, rmSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:net';
import { constants, setPriority } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { FORBIDDEN_PORT, LOOPBACK, checkBindHost, usablePort } from './servers.mjs';

const REPO = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..', '..');
const DEFAULT_BIN = join(REPO, 'build', 'windows-clang', 'server');
const DEFAULT_DATA = process.env.VERITY_GAME_DATA ? join(process.env.VERITY_GAME_DATA, 'GameServer', 'src') : null;
const DATA_FOLDERS = ['config', 'maps', 'pub', 'quests', 'cache', 'logs'];
const READY_TIMEOUT_MS = 60_000;

/** A loopback port the OS hands out, not 8078, and not listed by netstat (the proof the run relies on). */
export async function provedFreePort() {
  for (;;) {
    const port = await new Promise((resolvePromise, reject) => {
      const probe = createServer();
      probe.once('error', reject);
      probe.listen(0, LOOPBACK, () => {
        const { port: assigned } = probe.address();
        probe.close(() => resolvePromise(assigned));
      });
    });
    if (!usablePort(port)) continue;
    const listing = execFileSync('netstat', ['-ano', '-p', 'TCP'], { encoding: 'utf8', windowsHide: true });
    if (!new RegExp(`:${port}\\s`).test(listing)) return port;
  }
}

// A port an earlier run of ours used (a restarted server takes its predecessor's port): free when a test listener
// can bind it, as the server will, tried for up to 5 s. Counting the port's sockets in netstat waited on the last
// server's closing connections (TIME_WAIT, FIN_WAIT_2 while a browser still held its end), which stop no listener.
function bindsNow(port, host) {
  return new Promise((resolveBind) => {
    const probe = createServer();
    probe.once('error', () => resolveBind(false));
    probe.listen({ port, host, exclusive: true }, () => probe.close(() => resolveBind(true)));
  });
}

async function isFreeAgain(port, host) {
  for (let tries = 0; tries < 20; tries += 1) {
    if (await bindsNow(port, host)) return true;
    await new Promise((resolveWait) => setTimeout(resolveWait, 250));
  }
  return false;
}

function prepareFolder(outDir, reuse) {
  const bin = process.env.VERITY_SERVER_BIN ?? DEFAULT_BIN;
  const data = process.env.VERITY_SERVER_DATA ?? DEFAULT_DATA;
  if (!data || !existsSync(data)) {
    throw new Error(`the original server's data folder not found: ${data} (set VERITY_SERVER_DATA, or VERITY_GAME_DATA `
      + 'to a folder laid out as the 0.0.28 archive)');
  }
  const binDir = join(outDir, 'server-bin');
  const root = join(outDir, 'server-root');
  mkdirSync(binDir, { recursive: true });
  for (const exe of ['verity-server.exe', 'verity-dbtool.exe']) {
    if (!existsSync(join(bin, exe))) throw new Error(`${exe} not found in ${bin} (set VERITY_SERVER_BIN)`);
    copyFileSync(join(bin, exe), join(binDir, exe));
  }
  // `reuse` keeps the last run's folder and database (the accounts and characters an earlier flow made).
  if (reuse && existsSync(join(root, 'data', 'endless_db.sqlite'))) return { binDir, root, reused: true };
  rmSync(root, { recursive: true, force: true });
  for (const folder of DATA_FOLDERS) {
    if (existsSync(join(data, folder))) cpSync(join(data, folder), join(root, folder), { recursive: true });
  }
  mkdirSync(join(root, 'data'), { recursive: true });
  return { binDir, root, reused: false };
}

/**
 * Starts the server and resolves when it reports its listener. `settings` adds keys to config/verity.ini by section,
 * for example { security: { password_hash: 'argon2id' } }; argon2id also gets the database's password_hash column
 * (`verity-dbtool upgrade-schema`, docs/server/CONFIG.md). `reuse` keeps the previous run's server folder and database.
 * `port`: the WebSocket port to use when it is still free (a test bind), as a browser profile that kept its setup.ini
 * expects; otherwise, and by default, a new proved-free port. `host`: the WebSocket listener's address
 * (checkBindHost: 127.0.0.1 by default, or a private LAN address of this machine for the play session).
 */
export async function startGameServer(outDir, settings = {}, reuse = false, { port = 0, host = LOOPBACK } = {}) {
  checkBindHost(host);
  const { binDir, root, reused } = prepareFolder(outDir, reuse);
  const wsPort = port && port !== FORBIDDEN_PORT && (await isFreeAgain(port, host)) ? port : await provedFreePort();
  const linesOf = (section) => Object.entries(settings[section] ?? {}).map(([key, value]) => `${key} = ${value}`);
  // The harness's network lines, each unless the caller sets that key itself (ws_path behind a proxy, wss_enabled).
  // Where the server listens stays the harness's: a proved-free port on a checked address, never 8078.
  for (const key of ['ws_bind', 'ws_port', 'tcp_bind', 'tcp_port', 'forbid_ports']) {
    if (Object.hasOwn(settings.network ?? {}, key)) throw new Error(`network.${key} is the harness's to set`);
  }
  const network ={ tcp_enabled: 'off', ws_enabled: 'on', ws_bind: host, ws_port: wsPort, ws_path: '/' };
  const defaults = Object.entries(network).filter(([key]) => !Object.hasOwn(settings.network ?? {}, key));
  const known = ['server', 'network', 'database', 'security', 'game', 'v03'];
  // The 0.3 server's sections, written only when a caller sets them, so a 0.0.28 run's ini is unchanged.
  const optional = (section) => (settings[section] ? [`[${section}]`, ...linesOf(section)] : []);
  const unknown = Object.keys(settings).filter((section) => !known.includes(section));
  if (unknown.length) throw new Error(`unknown server setting section(s): ${unknown.join(', ')}`);
  writeFileSync(
    join(root, 'config', 'verity.ini'),
    [
      '[server]',
      ...linesOf('server'),
      '[security]',
      ...linesOf('security'),
      '[network]',
      ...defaults.map(([key, value]) => `${key} = ${value}`),
      `forbid_ports = ${FORBIDDEN_PORT}`,
      ...linesOf('network'),
      '[database]',
      'backend = sqlite',
      'sqlite_path = ./data/endless_db.sqlite',
      ...linesOf('database'),
      ...optional('game'),
      ...optional('v03'),
      '',
    ].join('\n'),
  );
  const dbtool = (...args) =>
    execFileSync(join(binDir, 'verity-dbtool.exe'), [...args, join(root, 'data', 'endless_db.sqlite')], {
      cwd: root,
      windowsHide: true,
      stdio: 'pipe',
    });
  if (!reused) dbtool('init');
  if (settings.security?.password_hash === 'argon2id') dbtool('upgrade-schema');
  const child = spawn(join(binDir, 'verity-server.exe'), ['--root', root, '--forbid-port', String(FORBIDDEN_PORT)], {
    cwd: root,
    windowsHide: true,
    stdio: ['pipe', 'pipe', 'pipe'],
  });
  try {
    setPriority(child.pid, constants.priority.PRIORITY_LOW);
  } catch {
    // Already below normal when the harness itself runs at Idle priority (children inherit it).
  }
  const log = [];
  const ready = new Promise((resolvePromise, reject) => {
    const late = () => reject(new Error(`server not listening after ${READY_TIMEOUT_MS} ms`));
    const timer = setTimeout(late, READY_TIMEOUT_MS);
    const onLine = (chunk) => {
      for (const line of chunk.toString().split(/\r?\n/).filter(Boolean)) {
        log.push(line);
        console.log(`[server] ${line}`);
        if (/listening: .*wss? /.test(line)) {
          clearTimeout(timer);
          resolvePromise();
        }
      }
    };
    child.stdout.on('data', onLine);
    child.stderr.on('data', onLine);
    child.once('exit', (code) => {
      clearTimeout(timer);
      reject(new Error(`server exited with ${code} before listening`));
    });
  });
  await ready;
  const exited = new Promise((resolvePromise) => child.once('exit', (code) => resolvePromise(code)));
  return {
    pid: child.pid,
    wsPort,
    root,
    log,
    settings,
    /** Resolves with the exit code when the process ends (null when it was killed). */
    exited,
    /** A line for the server's console (status, restart, shutdown: server/src/app/Console.cpp). */
    command(line) {
      child.stdin.write(`${line}\n`);
    },
    async stop() {
      // Exited already: a code when it ended by itself, a signal when it was killed (then exitCode stays null).
      if (child.exitCode !== null || child.signalCode !== null) return;
      const exited = new Promise((resolvePromise) => child.once('exit', resolvePromise));
      child.kill(); // this PID only
      await exited;
    },
  };
}
