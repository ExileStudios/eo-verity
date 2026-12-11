// Unit test of client/web/verity-game-settings.js: the settings a player changes in game, kept in the browser's
// storage and put into the site's setup.ini before the game reads it. The script runs in a node vm with a stub page: a
// localStorage (or one that throws, as private browsing's can), a console that records every call, and the window's
// events, through which the test plays the game's reports (client/web_hooks/GameSettings.cpp). The e2e proof with the
// game itself is tests/e2e/game-settings.mjs.
// Run: node --test tests/e2e/unit/game-settings.test.mjs
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

const WEB = resolve(dirname(fileURLToPath(import.meta.url)), '../../../client/web');
const SOURCE = readFileSync(resolve(WEB, 'verity-game-settings.js'), 'utf8');
const KEY = 'verity-game-settings-v1';
const latin1 = (text) => Uint8Array.from(Buffer.from(text, 'latin1'));
const text = (bytes) => Buffer.from(bytes).toString('latin1');
const copy = (value) => JSON.parse(JSON.stringify(value));

// The script on a page whose storage holds `stored` (an object: key -> string), or throws when `stored` is null.
function page(stored = {}) {
  const items = stored === null ? null : new Map(Object.entries(stored));
  const calls = [];
  const listeners = new Map();
  const storage = {
    getItem(key) {
      if (!items) throw new Error('SecurityError: storage is off');
      return items.has(key) ? items.get(key) : null;
    },
    setItem(key, value) {
      if (!items) throw new Error('QuotaExceededError');
      items.set(key, String(value));
    },
  };
  const record = (level) => (...args) => calls.push([level, args.map(String).join(' ')]);
  const context = {
    console: { log: record('log'), warn: record('warn'), error: record('error'), info: record('info') },
    localStorage: storage,
    addEventListener(type, listener) {
      if (!listeners.has(type)) listeners.set(type, []);
      listeners.get(type).push(listener);
    },
  };
  context.window = context;
  vm.createContext(context);
  vm.runInContext(SOURCE, context);
  const report = (lines) => {
    for (const listener of listeners.get('verity-game-settings') ?? []) listener({ detail: { lines } });
  };
  return { api: context.verityGameSettings, items, calls, report };
}

const K_START = ['Sound=100', 'Music=50', 'Keyboard=0', 'Language=0', 'HearWhisper=on', 'ShowBaloons=on',
  'ShowShadows=on', 'Filter=on', 'FilterAll=off', 'LogChat=off', 'Interaction=on', 'StatusWidget=0', 'MinimapMode=0',
  'MinimapIcons=on', 'MinimapGrid=off', 'AutoDropGamebarsDamage=on', 'AutoDropGamebarsRecover=on',
  'AutoDropGamebarsExp=off', 'ElementalIcons=on', 'ExtendedTooltip=on', 'ShowBaloonName=on', 'ShowGridCursor=on',
  'WasdKeys=off', 'AlwaysGhost=off'];
const reportOf = (lines) => lines.join('\n') + '\n';
const withLine = (lines, key, value) => lines.map((line) => (line.startsWith(`${key}=`) ? `${key}=${value}` : line));

const SITE = '[CONNECTION]\r\nHost=verity.example.org\r\nPort=443\r\n[SOUND]\r\nMusic=50\r\nSound=100\r\n'
  + '# caf\xe9: a byte that is not ASCII\r\n music = 50\r\nLogFile=chatlog.txt';

test('a fresh profile keeps nothing, and the site\'s setup.ini is used byte for byte', () => {
  const { api, calls } = page();
  const bytes = latin1(SITE);
  assert.equal(api.forClient('0.3.29k').apply(bytes), bytes);
  assert.deepEqual(copy(api.kept('0.3.29k')), {});
  assert.deepEqual(calls, []);
});

test('the first report is what the game read; a change after it is kept, and only that setting', () => {
  const { api, items, report, calls } = page();
  api.forClient('0.3.29k');
  report(reportOf(K_START));
  assert.equal(items.has(KEY), false, 'nothing the player changed yet');
  report(reportOf(withLine(K_START, 'Music', '0')));
  assert.deepEqual(JSON.parse(items.get(KEY)), { '0.3.29k': { Music: '0' } });
  report(reportOf(withLine(withLine(K_START, 'Music', '0'), 'MinimapGrid', 'on')));
  assert.deepEqual(JSON.parse(items.get(KEY)), { '0.3.29k': { Music: '0', MinimapGrid: 'on' } });
  // Turned back: kept as the player's choice too, whatever the site's file says later.
  report(reportOf(withLine(K_START, 'MinimapGrid', 'on')));
  assert.deepEqual(JSON.parse(items.get(KEY)), { '0.3.29k': { Music: '50', MinimapGrid: 'on' } });
  assert.deepEqual(calls, []);
});

test('every 0.3.29K setting is kept and comes back', () => {
  const { api, items, report } = page();
  api.forClient('0.3.29k');
  report(reportOf(K_START));
  const changed = ['Sound=50', 'Music=0', 'Keyboard=3', 'Language=2', 'HearWhisper=off', 'ShowBaloons=off',
    'ShowShadows=off', 'Filter=on', 'FilterAll=on', 'LogChat=on', 'Interaction=off', 'StatusWidget=3',
    'MinimapMode=2', 'MinimapIcons=off', 'MinimapGrid=on', 'AutoDropGamebarsDamage=off',
    'AutoDropGamebarsRecover=off', 'AutoDropGamebarsExp=on', 'ElementalIcons=off', 'ExtendedTooltip=off',
    'ShowBaloonName=off', 'ShowGridCursor=off', 'WasdKeys=on', 'AlwaysGhost=on'];
  report(reportOf(changed));
  const expected = Object.fromEntries(changed.filter((line) => line !== 'Filter=on').map((line) => line.split('=')));
  assert.deepEqual(JSON.parse(items.get(KEY))['0.3.29k'], expected);
  const next = page(Object.fromEntries(items));
  assert.deepEqual(copy(next.api.kept('0.3.29k')), expected);
});

test('the kept settings replace the site\'s lines for the same keys, however spelled; the rest is untouched', () => {
  const { api } = page({ [KEY]: JSON.stringify({ '0.3.29k': { Music: '0', MinimapGrid: 'on' } }) });
  const out = text(api.forClient('0.3.29k').apply(latin1(SITE)));
  assert.equal(out, '[CONNECTION]\r\nHost=verity.example.org\r\nPort=443\r\n[SOUND]\r\nSound=100\r\n'
    + '# caf\xe9: a byte that is not ASCII\r\nLogFile=chatlog.txt\n'
    + '# Kept by this browser: the settings the player changed in game (verity-game-settings.js)\n'
    + 'Music=0\nMinimapGrid=on\n');
});

test('the page\'s own choices (the theme) go in over the kept settings, with nothing kept too', () => {
  const site = '[THEME]\nThemeFile=default\n[SOUND]\nMusic=50\n';
  const bare = page({}).api.forClient('0.3.29k');
  assert.equal(text(bare.apply(latin1(site), { ThemeFile: 'everendless000.ini' })), '[THEME]\n[SOUND]\nMusic=50\n'
    + '# Kept by this browser: the settings the player changed in game (verity-game-settings.js)\n'
    + 'ThemeFile=everendless000.ini\n');
  assert.equal(text(bare.apply(latin1(site), {})), site); // no choice: the site's file byte for byte
  const { api } = page({ [KEY]: JSON.stringify({ '0.3.29k': { Music: '0' } }) });
  assert.match(text(api.forClient('0.3.29k').apply(latin1(site), { ThemeFile: 'default' })),
    /\nMusic=0\nThemeFile=default\n$/);
});

test('0.0.28: a kept Music=on takes out the site\'s Music=off, which its parser would otherwise keep', () => {
  const { api } = page({ [KEY]: JSON.stringify({ '0.0.28': { Music: 'on', Filter: 'on' } }) });
  const site = '[SETTINGS]\nMusic=off\nSound=on\n[CHAT]\nFilter=off\nFilterAll=off\n';
  const out = text(api.forClient('0.0.28').apply(latin1(site)));
  assert.equal(out, '[SETTINGS]\nSound=on\n[CHAT]\nFilterAll=off\n'
    + '# Kept by this browser: the settings the player changed in game (verity-game-settings.js)\n'
    + 'Music=on\nFilter=on\n');
});

test('each client version keeps its own settings', () => {
  const { api, items, report } = page({ [KEY]: JSON.stringify({ '0.0.28': { Music: 'off' } }) });
  api.forClient('0.3.29k');
  report(reportOf(K_START));
  report(reportOf(withLine(K_START, 'Sound', '0')));
  assert.deepEqual(JSON.parse(items.get(KEY)), { '0.0.28': { Music: 'off' }, '0.3.29k': { Sound: '0' } });
  assert.deepEqual(copy(api.kept('0.0.28')), { Music: 'off' });
  const later = page(Object.fromEntries(items)).api;
  assert.match(text(later.forClient('0.0.28').apply(latin1('Music=on\n'))), /\nMusic=off\n$/);
  assert.match(text(later.forClient('0.3.29k').apply(latin1('Sound=100\n'))), /\nSound=0\n$/);
});

test('corrupt or foreign storage gives the site\'s file, with nothing on the console', () => {
  for (const stored of ['{not json', '[1,2]', '"text"', 'null', '42', JSON.stringify({ '0.3.29k': 'Music=0' }),
    JSON.stringify({ '0.3.29k': ['Music', '0'] })]) {
    const { api, calls } = page({ [KEY]: stored });
    const bytes = latin1(SITE);
    assert.equal(api.forClient('0.3.29k').apply(bytes), bytes, stored);
    assert.deepEqual(calls, [], stored);
  }
});

test('a kept value the game cannot hold, or a key that is not a setting, is ignored', () => {
  const stored = { Music: 'loud', Sound: '101', Language: '4', Keyboard: '-1', MinimapMode: '3', StatusWidget: '07',
    Filter: 'ON', LogChat: true, Host: 'evil.example.org', Port: '1', AutoAccountName: 'someone', Password: 'x',
    ShowShadows: 'off' };
  const { api } = page({ [KEY]: JSON.stringify({ '0.3.29k': stored }) });
  assert.deepEqual(copy(api.kept('0.3.29k')), { ShowShadows: 'off' });
  const zeroEight = page({ [KEY]: JSON.stringify({ '0.0.28': { Music: '50', Sound: 'off' } }) });
  assert.deepEqual(copy(zeroEight.api.kept('0.0.28')), { Sound: 'off' });
});

test('a reported value or key that is not a setting is never kept', () => {
  const { api, items, report } = page();
  api.forClient('0.0.28');
  report('Music=on\nSound=on\n');
  report('Music=50\nSound=on\nHost=elsewhere\nAutoAccountName=someone\n');
  assert.equal(items.has(KEY), false);
});

test('storage that cannot be read or written fails quietly: the site\'s file, and changes last for the visit', () => {
  const { api, report, calls } = page(null);
  const keeper = api.forClient('0.3.29k');
  const bytes = latin1(SITE);
  assert.equal(keeper.apply(bytes), bytes);
  report(reportOf(K_START));
  assert.doesNotThrow(() => report(reportOf(withLine(K_START, 'Music', '0'))));
  assert.deepEqual(copy(api.kept('0.3.29k')), {});
  assert.deepEqual(calls, []);
});

test('the page loads the script before the loader, and the build, the service worker and the id list name it', () => {
  const html = readFileSync(resolve(WEB, 'index.html'), 'utf8');
  const scripts = [...html.matchAll(/<script src="([^"]+)"/g)].map((match) => match[1]);
  assert.ok(scripts.indexOf('verity-game-settings.js') >= 0, scripts.join(' '));
  assert.ok(scripts.indexOf('verity-game-settings.js') < scripts.indexOf('verity-loader.js'), scripts.join(' '));
  const cmake = readFileSync(resolve(WEB, '..', 'CMakeLists.txt'), 'utf8');
  assert.equal(cmake.split('verity-game-settings.js verity-update.js').length - 1, 2, 'both clients\' page copies');
  assert.equal(cmake.split('verity-game-settings.js,verity-update.js').length - 1, 2, 'both build-id lists');
  assert.equal(cmake.split('web_hooks/GameSettings.cpp').length - 1, 2, 'both clients\' web hooks');
  assert.match(readFileSync(resolve(WEB, 'verity-sw.js'), 'utf8'), /verity-game-settings\\\\\.js/);
});
