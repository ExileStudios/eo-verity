// The game server is not there: setup.ini points at a loopback port proved free, with nothing listening, and the
// player clicks Play Game, then fills in and sends the account form. The original shows its connection message each
// time and stays on the menu; the run fails on any page error.
//
// Usage: node refused.mjs <build dir> [--name NAME]
import { mkdirSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { provedFreePort } from './lib/gameserver.mjs';
import { readSteps, runSession, setupIniFor } from './lib/session.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');

async function main() {
  const root = process.argv[2];
  if (!root || root.startsWith('--')) throw new Error('usage: node refused.mjs <build dir> [--name NAME]');
  const at = process.argv.indexOf('--name');
  const name = at > 0 ? process.argv[at + 1] : 'refused';
  const outDir = join(REPO, 'out', 'e2e');
  mkdirSync(outDir, { recursive: true });
  const port = await provedFreePort();
  // Play Game, then the new player's whole account form up to its Create button; no server replies, so none of
  // its waits for one.
  const form = readSteps([join(HERE, 'flows', 'new-player.steps')]).filter((step) => !step.startsWith('packet:'));
  const steps = ['click:115,340', 'wait:3000', 'shot:refused', ...form.slice(0, form.indexOf('click:417,435') + 1),
    'wait:3000', 'shot:refused-create'];
  const { errors, mainExit } = await runSession({ repo: REPO, root, outDir, name, steps,
    overrides: { 'assets/config/setup.ini': setupIniFor(REPO, port) } });
  const ok = errors.length === 0 && mainExit === null;
  console.log(ok ? 'CLIENT RESULT ok' : `CLIENT RESULT FAIL: ${errors.join('; ') || `main exited ${mainExit}`}`);
  process.exitCode = ok ? 0 : 1;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
