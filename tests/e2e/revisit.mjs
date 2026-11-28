// Two visits from one browser profile to one page origin, each against a game server process of its own on a port the
// OS picks (client.mjs --profile, --web-port). The character is on the same map both times (flows/revisit.seed.json).
// The second visit must reach the second server: setup.ini is the site's, and every visit takes it whole. The second
// site's file names the server as " host = ..." and "port =  ...", which the original's parser reads as Host= and
// Port=, and changes another line (LogFile=); the setup.ini the browser keeps must then be the second site's. The
// second visit must also download none of the server's data files (no OP_PLAY AC_SYN1-3), which the browser kept from
// the first. docs/client/ADAPTATIONS.md, "The server's data files kept across visits" and "The game server's address
// in setup.ini"; docs/client/SETUP_INI.md.
//
// Usage: node revisit.mjs <build dir>   (VERITY_SERVER_BIN names the server's binaries, as for client.mjs --server)
import { spawnSync } from 'node:child_process';
import { readFileSync, rmSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { provedFreePort } from './lib/gameserver.mjs';
import { profileFree } from './lib/session.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');
const DOWNLOADS = ['in OP_PLAY AC_SYN1', 'in OP_PLAY AC_SYN2', 'in OP_PLAY AC_SYN3'];
// The setup.ini the browser keeps, printed by an eval: step after the game is entered.
const KEPT_SETUP = "new TextDecoder('latin1').decode(Module.FS.readFile('/persist/config/setup.ini'))";
const SECOND_LOG_FILE = 'REVISIT2.TXT';

function visit(root, number, webPort, outDir, profile, extra) {
  const name = `revisit-${number}`;
  const run = spawnSync(process.execPath, [join(HERE, 'client.mjs'), root, '--server', '--server-reuse',
    '--seed', join(HERE, 'flows', 'revisit.seed.json'), '--profile', profile, '--web-port', String(webPort),
    '--out', outDir, '--name', name, '--steps-file', join(HERE, 'flows', 'enter-game.steps'),
    '--steps', `eval:${KEPT_SETUP}`, ...extra],
  { cwd: HERE, windowsHide: true, encoding: 'latin1', maxBuffer: 64 * 1024 * 1024 });
  process.stdout.write(run.stdout);
  process.stderr.write(run.stderr);
  if (run.status !== 0) throw new Error(`visit ${number} failed (exit ${run.status})`);
  const counts = JSON.parse(readFileSync(join(outDir, `${name}-packets.json`), 'utf8')).counts;
  const log = readFileSync(join(outDir, `${name}-server.log`), 'utf8');
  const port = /listening: ws [\d.]+:(\d+)/.exec(log)?.[1];
  if (!port) throw new Error(`visit ${number}: no server port in ${name}-server.log`);
  const printed = run.stdout.split(/\r?\n/).find((line) => line.startsWith(`eval ${KEPT_SETUP} = `));
  if (!printed) throw new Error(`visit ${number}: the kept setup.ini was not printed`);
  const kept = JSON.parse(printed.slice(`eval ${KEPT_SETUP} = `.length));
  return { downloads: DOWNLOADS.reduce((sum, key) => sum + (counts[key] ?? 0), 0), port, kept };
}

async function main() {
  const root = process.argv[2];
  if (!root || root.startsWith('--')) throw new Error('usage: node revisit.mjs <build dir>');
  const outDir = join(REPO, 'out', 'e2e');
  const profile = join(REPO, 'out', 'e2e-revisit-profile');
  rmSync(profile, { recursive: true, force: true });
  const webPort = await provedFreePort();
  const first = visit(root, 1, webPort, outDir, profile, []);
  await profileFree(profile);
  const second = visit(root, 2, webPort, outDir, profile,
    ['--setup-spelled', '--setup', `LogFile=${SECOND_LOG_FILE}`]);
  console.log(`visit 1: server port ${first.port}, ${first.downloads} file parts downloaded`);
  console.log(`visit 2: server port ${second.port}, ${second.downloads} file parts downloaded`);
  const failures = [];
  if (second.port === first.port) failures.push('both servers had one port');
  if (second.downloads !== 0) failures.push('the second visit downloaded the server data again');
  if (!/^Port=/m.test(first.kept)) failures.push('the first kept setup.ini has no Port= line');
  if (!second.kept.includes(`port =  ${second.port}`)) failures.push('the kept setup.ini is not the second site\'s');
  if (/^Port=/m.test(second.kept)) failures.push('the kept setup.ini still has the first Port= line');
  if (!second.kept.includes(`LogFile=${SECOND_LOG_FILE}`)) failures.push('the kept setup.ini kept an old LogFile=');
  console.log(failures.length ? `REVISIT RESULT FAIL: ${failures.join('; ')}` : 'REVISIT RESULT ok');
  process.exitCode = failures.length ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
