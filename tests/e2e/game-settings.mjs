// The settings a player changes in game, kept by the browser (client/web/verity-game-settings.js, the game's report
// client/web_hooks/GameSettings.cpp; docs/client/SETUP_INI.md, "What the browser keeps"). Three visits from one
// browser profile to one page origin (client.mjs --profile, --web-port), a 0.3.29K test build, its own game server:
//   1. a fresh profile: the game starts with the site's setup.ini and the original's defaults, and nothing is kept;
//      every setting of the settings panel and the window menu is changed by real clicks and each one is kept; a
//      server restart the page resumes from leaves the game with the same settings and the stopped music silent
//      (flows/k-game-settings.steps);
//   2. a reload: the game starts with every kept setting, its music never started (Music=0), the login tells the
//      server private messages are off, and the setup.ini it read is the site's with the kept lines in place of the
//      site's own for those keys (flows/k-game-settings-menu.steps, k-enter-game.steps, k-game-settings-ingame.steps,
//      which then spoils the stored value);
//   3. corrupt storage: the defaults again, no kept lines in the setup.ini read, and no console error of its own.
//
// Usage: node game-settings.mjs <0.3.29K test build dir> [--out DIR]
//   (VERITY_SERVER_BIN and VERITY_ASSETS as for client.mjs)
import { spawnSync } from 'node:child_process';
import { readFileSync, rmSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { provedFreePort } from './lib/gameserver.mjs';
import { profileFree } from './lib/session.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');
const FLOWS = join(HERE, 'flows');
const KEY = 'verity-game-settings-v1';

// What the game holds with the test site's setup.ini (its Sound=on, Filter=off, FilterAll=off; Music=50 as the
// presets ship it) and 0.3.29K's own defaults for the keys the file leaves out (Configuration.cpp Config::Config).
const DEFAULTS = {
  Sound: '100', Music: '50', Keyboard: '0', Language: '0', HearWhisper: 'on', ShowBaloons: 'on', ShowShadows: 'on',
  Filter: 'off', FilterAll: 'off', LogChat: 'off', Interaction: 'on', StatusWidget: '0', MinimapMode: '0',
  MinimapIcons: 'on', MinimapGrid: 'off', AutoDropGamebarsDamage: 'on', AutoDropGamebarsRecover: 'on',
  AutoDropGamebarsExp: 'off', ElementalIcons: 'on', ExtendedTooltip: 'on', ShowBaloonName: 'on',
  ShowGridCursor: 'on', WasdKeys: 'off', AlwaysGhost: 'off',
};
// After flows/k-game-settings.steps: every one of them changed.
const CHANGED = {
  Sound: '0', Music: '0', Keyboard: '1', Language: '1', HearWhisper: 'off', ShowBaloons: 'off', ShowShadows: 'off',
  Filter: 'on', FilterAll: 'on', LogChat: 'on', Interaction: 'off', StatusWidget: '3', MinimapMode: '2',
  MinimapIcons: 'off', MinimapGrid: 'on', AutoDropGamebarsDamage: 'off', AutoDropGamebarsRecover: 'off',
  AutoDropGamebarsExp: 'on', ElementalIcons: 'off', ExtendedTooltip: 'off', ShowBaloonName: 'off',
  ShowGridCursor: 'off', WasdKeys: 'on', AlwaysGhost: 'on',
};
const SPOILT = '{"0.3.29k": {"Music": "0", ';

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

const evalsOf = (file) => readFileSync(join(FLOWS, file), 'utf8').split(/\r?\n/)
  .filter((line) => line.startsWith('eval:')).map((line) => line.slice('eval:'.length));

// One visit: client.mjs with the steps files in order; returns each eval's value in order and the console errors.
function visit(build, name, { reuse, webPort, profile, outDir }, files) {
  const args = [join(HERE, 'client.mjs'), build, '--server', ...(reuse ? ['--server-reuse'] : []),
    '--server-setting', 'game.clients=0.3.29', '--server-setting', 'server.activity_log=on', '--setup', 'Music=50',
    '--profile', profile, '--web-port', String(webPort), '--out', outDir, '--name', name,
    ...files.flatMap((file) => ['--steps-file', join(FLOWS, file)])];
  const run = spawnSync(process.execPath, args, { cwd: HERE, windowsHide: true, encoding: 'utf8',
    maxBuffer: 64 * 1024 * 1024 });
  process.stdout.write(run.stdout);
  process.stderr.write(run.stderr);
  if (run.status !== 0) throw new Error(`${name} failed (exit ${run.status})`);
  const lines = run.stdout.split(/\r?\n/);
  const values = [];
  let from = 0;
  for (const expression of files.flatMap(evalsOf)) {
    const prefix = `eval ${expression} = `;
    const at = lines.findIndex((line, index) => index >= from && line.startsWith(prefix));
    if (at < 0) throw new Error(`${name}: no value printed for ${expression}`);
    const printed = lines[at].slice(prefix.length);
    values.push(printed === 'undefined' ? undefined : JSON.parse(printed));
    from = at + 1;
  }
  const errors = lines.filter((line) => line.startsWith('[console error] '))
    .map((line) => line.slice('[console error] '.length));
  return { values, errors };
}

const settingsOf = (text) => Object.fromEntries(String(text).split('\n').filter(Boolean)
  .map((line) => [line.slice(0, line.indexOf('=')), line.slice(line.indexOf('=') + 1)]));
// Never started (null: no bank asked for) or not playing and below lib/music.mjs's audible floor (-40 dBFS): the tail
// of a tune faded out when the player switched the music off can leave a peak near -100 dBFS.
const AUDIBLE_PEAK = 0.01;
const silent = (music) => music === null || (!music.playing && music.peak < AUDIBLE_PEAK);

function compare(failures, what, got, want) {
  const wrong = Object.keys({ ...want, ...got }).filter((key) => got[key] !== want[key])
    .map((key) => `${key} ${got[key]} (want ${want[key]})`);
  if (wrong.length) failures.push(`${what}: ${wrong.join(', ')}`);
  else console.log(`${what}: all ${Object.keys(want).length} as expected`);
}

async function main() {
  const build = process.argv[2];
  if (!build || build.startsWith('--')) throw new Error('usage: node game-settings.mjs <0.3.29K test build dir>');
  const outDir = resolve(option('--out', join(REPO, 'out', 'e2e-game-settings')));
  const profile = join(outDir, 'profile');
  rmSync(profile, { recursive: true, force: true });
  const run = { webPort: await provedFreePort(), profile, outDir };
  const failures = [];

  // 1. A fresh profile, every setting changed, a restart resumed.
  const first = visit(build, 'settings-1', { ...run, reuse: false }, ['k-new-player.steps', 'k-game-settings.steps']);
  const [start, storedAtStart, changed, stored, , resumed, storedAfterResume, musicAfterResume] = first.values;
  compare(failures, 'fresh profile, what the game read', settingsOf(start), DEFAULTS);
  if (storedAtStart !== null) failures.push(`a fresh profile has ${KEY} before any change: ${storedAtStart}`);
  compare(failures, 'after the clicks, the game', settingsOf(changed), CHANGED);
  compare(failures, 'after the clicks, kept', JSON.parse(stored ?? '{}')['0.3.29k'] ?? {}, CHANGED);
  compare(failures, 'after the resume, the game', settingsOf(resumed), CHANGED);
  if (storedAfterResume !== stored) failures.push('the kept settings changed across the resume');
  if (!silent(musicAfterResume)) failures.push(`music heard after the resume: ${JSON.stringify(musicAfterResume)}`);
  await profileFree(profile);

  // 2. A reload: the kept settings from the start, the music never started.
  const second = visit(build, 'settings-2', { ...run, reuse: true },
    ['k-game-settings-menu.steps', 'k-enter-game.steps', 'k-game-settings-ingame.steps']);
  const [atMenu, storedAtMenu, musicAtMenu, setupRead, inGame, musicInGame] = second.values;
  compare(failures, 'reloaded, what the game read', settingsOf(atMenu), CHANGED);
  if (storedAtMenu !== stored) failures.push('the kept settings changed on the reload');
  if (!silent(musicAtMenu)) failures.push(`music started on load with Music=0: ${JSON.stringify(musicAtMenu)}`);
  if (/^\s*music\s*=\s*50/im.test(setupRead)) failures.push('the setup.ini read still has the site\'s Music=50');
  if (!setupRead.includes('# Kept by this browser') || !/\nMusic=0\n/.test(setupRead)) {
    failures.push('the setup.ini read has no kept Music=0');
  }
  compare(failures, 'reloaded, in game', settingsOf(inGame), CHANGED);
  if (!silent(musicInGame)) failures.push(`music heard in game with Music=0: ${JSON.stringify(musicInGame)}`);
  await profileFree(profile);

  // 3. Corrupt storage: the defaults, the site's file, a quiet console.
  const third = visit(build, 'settings-3', { ...run, reuse: true }, ['k-game-settings-menu.steps']);
  const [corruptStart, corruptStored, , corruptSetup] = third.values;
  compare(failures, 'corrupt storage, what the game read', settingsOf(corruptStart), DEFAULTS);
  if (corruptStored !== SPOILT) failures.push(`the spoilt value was rewritten: ${corruptStored}`);
  if (corruptSetup.includes('# Kept by this browser')) failures.push('corrupt storage still added kept lines');
  // The page's own errors with good storage (the second visit's: the test site has no verity/manifest-id.json, a 404
  // verity-update.js logs) are the most the corrupt visit may show: nothing of its own.
  const extra = third.errors.filter((text) => !second.errors.includes(text));
  if (extra.length) failures.push(`corrupt storage: console error(s) ${JSON.stringify(extra)}`);
  console.log(`console errors: visit 1 ${first.errors.length}, visit 2 ${JSON.stringify(second.errors)}, `
    + `visit 3 ${JSON.stringify(third.errors)} (${extra.length} not in visit 2)`);

  console.log(failures.length ? `GAME SETTINGS RESULT FAIL: ${failures.join('; ')}` : 'GAME SETTINGS RESULT ok');
  process.exitCode = failures.length ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
