// The site's settings file, verity-site.json (client/web/verity-site.js), read by the page in four cases, each a
// session of client.mjs against a game server of its own:
//   1. default classic: { "default": "classic", "playerChoice": true } and nothing saved draws Classic, with the gear's
//      item there; the session then saves a player's own choice, Classic, in the profile.
//   2. choice locked: { "default": "modern", "playerChoice": false } on that profile draws Modern although Classic is
//      saved, and the gear (whose only item is the drawing rate) is gone.
//   3. choice kept: the build's own file (the shipped one: Modern, the player may choose) on that profile draws the
//      player's saved Classic.
//   4. file missing: a 404 for the file on a fresh profile draws the shipped default, Modern, with the gear there, and
//      the console warns that the file was not read.
// Cases 1 to 3 share one browser profile and one page origin (--profile, --web-port), so the saved choice carries.
// docs/OPERATING.md "Site configuration"; docs/client/ADAPTATIONS.md "The site's settings file".
//
// Usage: node site.mjs <build dir>   (VERITY_SERVER_BIN names the server's binaries, as for client.mjs --server)
import { spawnSync } from 'node:child_process';
import { mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { provedFreePort } from './lib/gameserver.mjs';
import { profileFree } from './lib/session.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');
const OUT = join(REPO, 'out', 'e2e-site');
const RATE_KEY = 'verity-draw-rate'; // verity-settings.js
const SHIPPED = { drawing: { default: 'modern', playerChoice: true }, server: { path: '/' } };

// What the page shows after the game started: its drawing rate, whether the gear is there, the player's saved choice.
const STATE = 'eval:JSON.stringify({ rate: Module.verityDrawRate, '
  + "gear: !document.querySelector('[aria-label=Settings]').hidden, "
  + `saved: localStorage.getItem('${RATE_KEY}') })`;

// `site`: the settings to serve, 'missing' for a 404, or 'built' for the build's own verity-site.json.
function session(root, name, site, { profile, webPort, after = '' }) {
  const args = [join(HERE, 'client.mjs'), root, '--server', '--profile', profile, '--out', OUT, '--name', name,
    '--steps', [STATE, after].filter(Boolean).join(';')];
  if (site === 'missing') {
    args.push('--site', 'missing');
  } else if (site !== 'built') {
    const file = join(OUT, `${name}.json`);
    writeFileSync(file, `${JSON.stringify(site, null, 2)}\n`);
    args.push('--site', file);
  }
  if (webPort) args.push('--web-port', String(webPort));
  const run = spawnSync(process.execPath, args, { cwd: HERE, windowsHide: true, encoding: 'utf8',
    maxBuffer: 64 * 1024 * 1024 });
  process.stdout.write(run.stdout);
  process.stderr.write(run.stderr);
  if (run.status !== 0) throw new Error(`${name} failed (exit ${run.status})`);
  const line = /eval JSON\.stringify\(.*?\) = (".*")$/m.exec(run.stdout);
  if (!line) throw new Error(`${name}: the page's state was not printed`);
  return { state: JSON.parse(JSON.parse(line[1])), log: run.stdout };
}

function expect(failures, name, state, wanted) {
  console.log(`${name}: ${JSON.stringify(state)}`);
  for (const [key, value] of Object.entries(wanted)) {
    if (state[key] !== value) failures.push(`${name}: ${key} is ${JSON.stringify(state[key])}, not ${value}`);
  }
}

async function main() {
  const root = process.argv[2];
  if (!root || root.startsWith('--')) throw new Error('usage: node site.mjs <build dir>');
  mkdirSync(OUT, { recursive: true });
  const failures = [];
  // The build serves the shipped file: case 3 depends on it.
  const built = JSON.parse(readFileSync(join(root, 'verity-site.json'), 'utf8'));
  if (JSON.stringify(built) !== JSON.stringify(SHIPPED)) {
    failures.push(`the build's verity-site.json is ${JSON.stringify(built)}, not ${JSON.stringify(SHIPPED)}`);
  }
  const shared = join(OUT, 'profile-shared');
  const fresh = join(OUT, 'profile-fresh');
  rmSync(shared, { recursive: true, force: true });
  rmSync(fresh, { recursive: true, force: true });
  const webPort = await provedFreePort();

  const classic = session(root, 'site-default-classic', { drawing: { default: 'classic', playerChoice: true } },
    { profile: shared, webPort, after: `eval:localStorage.setItem('${RATE_KEY}', 'classic')` });
  expect(failures, 'default classic', classic.state, { rate: 'classic', gear: true, saved: null });

  await profileFree(shared);
  const locked = session(root, 'site-choice-locked', { drawing: { default: 'modern', playerChoice: false } },
    { profile: shared, webPort });
  expect(failures, 'choice locked', locked.state, { rate: 'modern', gear: false, saved: 'classic' });

  await profileFree(shared);
  const kept = session(root, 'site-choice-kept', 'built', { profile: shared, webPort });
  expect(failures, 'choice kept', kept.state, { rate: 'classic', gear: true, saved: 'classic' });

  const missing = session(root, 'site-file-missing', 'missing', { profile: fresh });
  expect(failures, 'file missing', missing.state, { rate: 'modern', gear: true, saved: null });
  if (!missing.log.includes('verity-site.json: not read (HTTP 404); the shipped settings apply')) {
    failures.push('file missing: no console warning');
  }

  for (const failure of failures) console.log(`FAIL ${failure}`);
  console.log(`SITE RESULT ${failures.length === 0 ? 'ok' : 'FAIL'}`);
  process.exitCode = failures.length === 0 ? 0 : 1;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
