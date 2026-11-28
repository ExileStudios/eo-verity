// An operator's private server, played through the operator release build (verity-clientdev build web --operator) on
// this machine only: the site has its own host name (game.verity.test, which the browser resolves to 127.0.0.1; nothing
// is looked up) and serves the page over https with a self-signed certificate (lib/tls.mjs, under out/). Three sessions
// of client.mjs, each with a game server of its own on a port the OS assigns:
//   1. wss direct: the game server's own TLS listener (wss_enabled, the same certificate), path "/". The page, being
//      https, dials wss://game.verity.test:PORT/ and enters the game.
//   2. proxy path: a path-routing proxy ending TLS (lib/proxy.mjs, as nginx or Caddy would) forwards /game to the
//      server's plain listener, whose ws_path is /game; the site's verity-site.json names "server.path": "/game".
//      The page dials wss://game.verity.test:PROXY/game and enters the game.
//   3. guard: the test build (loopback only) on the same site refuses to dial game.verity.test: no socket is opened.
// Each check reads NAME-packets.json: the socket URL the client built, and the server's replies (OP_PLAY AC_RESULT:
// in the game). Port 8078 is never used. docs/OPERATING.md "Site configuration"; docs/client/ADAPTATIONS.md
// "The operator release build".
//
// Usage: node operator.mjs <operator build dir> <test build dir>   (VERITY_SERVER_BIN as for client.mjs --server;
//        the server needs TLS, VERITY_WITH_TLS, as in the standard presets)
import { spawnSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');
const OUT = join(REPO, 'out', 'e2e');
const TLS_DIR = join(REPO, 'out', 'e2e-operator-tls');
const HOST = 'game.verity.test'; // .test is reserved (RFC 2606): never a real name
const PROXY_PATH = '/game';

function session(root, name, extra, steps) {
  const args = [join(HERE, 'client.mjs'), root, '--server', '--server-reuse', '--host-map', HOST, '--out', OUT,
    '--name', name, ...extra, ...steps];
  const run = spawnSync(process.execPath, args, { cwd: HERE, windowsHide: true, stdio: 'inherit' });
  const record = JSON.parse(readFileSync(join(OUT, `${name}-packets.json`), 'utf8'));
  return { ok: run.status === 0, sockets: record.sockets.map((socket) => socket.url), counts: record.counts };
}

function check(failures, name, result, wantedUrl, inGame) {
  console.log(`${name}: exit ${result.ok ? 'ok' : 'FAIL'}, sockets ${JSON.stringify(result.sockets)}, `
    + `in game ${result.counts['in OP_PLAY AC_RESULT'] ?? 0}`);
  if (!result.ok) failures.push(`${name}: the session failed`);
  if (wantedUrl === null) {
    if (result.sockets.length) failures.push(`${name}: a socket was opened (${result.sockets.join(', ')})`);
    return;
  }
  if (!result.sockets.length || result.sockets.some((url) => !wantedUrl.test(url))) {
    failures.push(`${name}: sockets ${JSON.stringify(result.sockets)}, wanted ${wantedUrl}`);
  }
  if (inGame && !(result.counts['in OP_PLAY AC_RESULT'] >= 2)) failures.push(`${name}: never in the game`);
}

function main() {
  const [operatorRoot, testRoot] = process.argv.slice(2);
  if (!operatorRoot || !testRoot) throw new Error('usage: node operator.mjs <operator build dir> <test build dir>');
  mkdirSync(OUT, { recursive: true });
  const failures = [];
  const enter = ['--steps-file', join(HERE, 'flows', 'enter-game.steps')];
  const escaped = HOST.replaceAll('.', '\\.');

  const direct = session(operatorRoot, 'operator-wss-direct', ['--tls', TLS_DIR, '--server-wss'], enter);
  check(failures, 'wss direct', direct, new RegExp(`^wss://${escaped}:\\d+/$`), true);

  const site = join(OUT, 'operator-site.json');
  writeFileSync(site, `${JSON.stringify({ server: { path: PROXY_PATH } }, null, 2)}\n`);
  const proxied = session(operatorRoot, 'operator-proxy-path',
    ['--tls', TLS_DIR, '--ws-proxy', PROXY_PATH, '--site', site], enter);
  check(failures, 'proxy path', proxied, new RegExp(`^wss://${escaped}:\\d+${PROXY_PATH}$`), true);

  // The test build's guard: Play Game asks for a connection to the mapped name, which it never dials.
  const guarded = session(testRoot, 'operator-guard', ['--tls', TLS_DIR],
    ['--steps', 'click:115,340;wait:3000;shot:guard-refused']);
  check(failures, 'guard', guarded, null, false);

  for (const failure of failures) console.log(`FAIL ${failure}`);
  console.log(`OPERATOR RESULT ${failures.length === 0 ? 'ok' : 'FAIL'}`);
  process.exitCode = failures.length === 0 ? 0 : 1;
}

try {
  main();
} catch (error) {
  console.error(error);
  process.exitCode = 1;
}
