// A data file is missing: the page is served a manifest without one sound file, so the game's start-up check
// (FileController::VerifyFiles) does not find it. The original shows its file protection error, naming the file, and
// ends; the run passes when that message box is shown (the page's alert) and main returns without a fault.
//
// Usage: node missing-file.mjs <build dir> [--name NAME] [--file PATH]   (PATH under assets/, default sfx/sfx072.wav)
import { mkdirSync, readFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { provedFreePort } from './lib/gameserver.mjs';
import { runSession, setupIniFor } from './lib/session.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 ? process.argv[at + 1] : fallback;
}

async function main() {
  const root = process.argv[2];
  if (!root || root.startsWith('--')) throw new Error('usage: node missing-file.mjs <build dir> [--name NAME]');
  const name = option('--name', 'missing-file');
  const missing = option('--file', 'sfx/sfx072.wav');
  const outDir = join(REPO, 'out', 'e2e');
  mkdirSync(outDir, { recursive: true });
  const manifest = JSON.parse(readFileSync(join(REPO, 'assets', 'verity', 'manifest.json'), 'utf8'));
  const files = manifest.files.filter((file) => file.path !== missing);
  if (files.length !== manifest.files.length - 1) throw new Error(`the manifest has no ${missing}`);
  const lines = [];
  const log = (line) => {
    lines.push(line);
    console.log(line);
  };
  const { errors, mainExit } = await runSession({ repo: REPO, root, outDir, name, log, steps: [], waitMs: 1000,
    endsAtStart: true, overrides: {
      'assets/config/setup.ini': setupIniFor(REPO, await provedFreePort()),
      'assets/verity/manifest.json': Buffer.from(JSON.stringify({ ...manifest, files })),
    } });
  // The message names the file as the game asks for it (Fileprotection.cpp: "Corrupt file : " and its path).
  const file = missing.split('/').pop();
  const shown = lines.some((line) => line.startsWith('[dialog]') && line.includes('Endless File Protection Error') &&
    line.includes(file));
  // Then the program ends as the original did, not on a fault (the page's "the game stopped" report).
  const crashed = lines.some((line) => line.includes('verity: the game stopped'));
  const ok = shown && !crashed && mainExit !== null && errors.length === 0;
  console.log(ok ? 'CLIENT RESULT ok'
    : `CLIENT RESULT FAIL: ${shown ? '' : 'no file protection message; '}${crashed ? 'the game faulted; ' : ''}` +
      `main exit ${mainExit}; ${errors.join('; ')}`);
  process.exitCode = ok ? 0 : 1;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
