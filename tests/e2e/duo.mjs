// Two players at once against one game server: each plays its own steps in its own headless browser, at the
// same time, so the features that need another player (seeing them, private messages, the player menu, trade,
// groups) can be walked. Coverage: node coverage.mjs ../../out/e2e-duo/*-packets.json
//
// Usage: node duo.mjs <build dir> --a FILE[,FILE...] --b FILE[,FILE...] [--out DIR] [--typing NAME]
//                     [--server-reuse] [--seed FILE]
// --server-reuse keeps the last run's server folder and database under --out (the characters an earlier duo made);
// without it the server starts fresh. --seed FILE (with --server-reuse) sets columns of those characters first, as
// client.mjs --seed does (lib/seed.mjs).
// Prints "DUO RESULT ok" when both sessions ran every step with no page error.
import { mkdirSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { startGameServer } from './lib/gameserver.mjs';
import { seedCharacters } from './lib/seed.mjs';
import { TYPING, readSteps, runSession, setupIniFor } from './lib/session.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

async function main() {
  const root = process.argv[2];
  if (!root || root.startsWith('--')) throw new Error('usage: node duo.mjs <build dir> --a FILES --b FILES');
  const outDir = resolve(option('--out', join(REPO, 'out', 'e2e-duo')));
  mkdirSync(outDir, { recursive: true });
  const typing = TYPING[option('--typing', 'human')];
  if (!typing) throw new Error(`--typing is one of ${Object.keys(TYPING).join(', ')}`);
  const stepsOf = (name) => readSteps(option(name, '').split(',').filter(Boolean).map((file) => resolve(file)));
  const reuse = process.argv.includes('--server-reuse');
  const seed = option('--seed', '');
  if (seed) {
    if (!reuse) throw new Error('--seed changes the characters of an earlier run: it needs --server-reuse');
    console.log(`seeded ${seedCharacters(outDir, seed).join(', ')} from ${seed}`);
  }
  const game = await startGameServer(outDir, {}, reuse);
  console.log(`server pid ${game.pid}, ws 127.0.0.1:${game.wsPort}`);
  const overrides = { 'assets/config/setup.ini': setupIniFor(REPO, game.wsPort) };
  let results;
  try {
    results = await Promise.all(['a', 'b'].map((who) => runSession({ repo: REPO, root, outDir, name: who,
      steps: stepsOf(`--${who}`), overrides, typing, serverLog: game.log,
      log: (line) => console.log(`[${who}] ${line}`) })
      .catch((error) => ({ errors: [error.message], mainExit: null }))));
  } finally {
    await game.stop();
    writeFileSync(join(outDir, 'duo-server.log'), game.log.join('\n') + '\n');
  }
  const problems = results.flatMap((result, i) => [
    ...result.errors.map((error) => `${'ab'[i]}: ${error}`),
    ...(result.mainExit !== null ? [`${'ab'[i]}: main exited ${result.mainExit}`] : []),
  ]);
  console.log(problems.length ? `DUO RESULT FAIL: ${problems.join('; ')}` : 'DUO RESULT ok');
  process.exitCode = problems.length ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
