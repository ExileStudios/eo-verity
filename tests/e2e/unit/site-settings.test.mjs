// Unit test of the site's settings (client/web/verity-site.js: verity-site.json checked option by option) and the
// corner bar's gear (client/web/verity-settings.js: the drawing rate, the player's own choice against the site's
// default and lock, the storage key's move from the eoweb name, the theme, and 0.3.29K's window menu). Each script
// runs in a node vm with a stub page: a fetch that answers what the test says, a localStorage, and a corner bar whose
// buttons the test reads and presses. Values from the vm are compared as JSON copies (another realm's objects fail
// deepEqual).
// Run: node --test tests/e2e/unit/site-settings.test.mjs
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

const WEB = resolve(dirname(fileURLToPath(import.meta.url)), '../../../client/web');
const SITE_SOURCE = readFileSync(resolve(WEB, 'verity-site.js'), 'utf8');
const SETTINGS_SOURCE = readFileSync(resolve(WEB, 'verity-settings.js'), 'utf8');
const SHIPPED_FILE = JSON.parse(readFileSync(resolve(WEB, 'verity-site.json'), 'utf8'));
const NO_FIXES = { npcBalloonQueue: false, spellPopupGuard: false, discoverSpellTarget: false,
  fkeySpellFallback: false, spellIconUntilCast: false, systemTabWrap: false,
  warpClosesQuestDialog: false, actionTimerCountsDate: false, mapNameFull: false };
const SHIPPED = { client: { version: '0.0.28' }, drawing: { default: 'modern', playerChoice: true },
  fixes: NO_FIXES, server: { path: '/' } };
const copy = (value) => JSON.parse(JSON.stringify(value));

// verity-site.js on a page whose verity-site.json is `answer`: an object (the file's JSON), a string (a body that is
// not JSON), a number (an HTTP error status) or an Error (no answer at all).
async function siteOf(answer) {
  const warnings = [];
  const requests = [];
  const context = {
    console: { warn: (text) => warnings.push(String(text)) },
    fetch(url, options) {
      requests.push([String(url), options?.cache]);
      if (answer instanceof Error) return Promise.reject(answer);
      // An error page whose body happens to be JSON settings: still not the site's file.
      const errorBody = () => Promise.resolve({ drawing: { default: 'classic' } });
      if (typeof answer === 'number') return Promise.resolve({ ok: false, status: answer, json: errorBody });
      const json = () => (typeof answer === 'string' ? Promise.reject(new SyntaxError('not JSON'))
        : Promise.resolve(answer));
      return Promise.resolve({ ok: true, status: 200, json });
    },
  };
  context.window = context;
  vm.createContext(context);
  vm.runInContext(SITE_SOURCE, context);
  const shipped = copy(context.veritySiteShipped); // there at once, before the file is read
  const settings = copy(await context.veritySite);
  return { settings, shipped, warnings, requests };
}

test('the shipped verity-site.json reads as the shipped settings, with no warning, fetched with no-store', async () => {
  const site = await siteOf(SHIPPED_FILE);
  assert.deepEqual(site.settings, SHIPPED);
  assert.deepEqual(site.shipped, SHIPPED);
  assert.deepEqual(site.warnings, []);
  assert.deepEqual(site.requests, [['verity-site.json', 'no-store']]);
});

test('every valid value is taken', async () => {
  const file = { client: { version: '0.3.29k' }, drawing: { default: 'classic', playerChoice: false },
    fixes: { npcBalloonQueue: true, spellPopupGuard: true, discoverSpellTarget: true, fkeySpellFallback: true,
      spellIconUntilCast: true, systemTabWrap: true, warpClosesQuestDialog: true, actionTimerCountsDate: true,
      mapNameFull: true },
    server: { path: '/game/' } };
  const site = await siteOf(file);
  assert.deepEqual(site.settings, file);
  assert.deepEqual(site.warnings, []);
});

test('a wrong value keeps that option shipped, with a warning naming it; the others are taken', async () => {
  const site = await siteOf({ client: { version: '0.2.29' }, drawing: { default: 'fast', playerChoice: 'no' },
    server: { path: '/game' } });
  assert.deepEqual(site.settings, { ...SHIPPED, server: { path: '/game' } });
  assert.equal(site.warnings.length, 3);
  assert.match(site.warnings[0], /"client\.version" must be one of \["0\.0\.28","0\.3\.29k"\], not "0\.2\.29"/);
  assert.match(site.warnings[1], /"drawing\.default"/);
  assert.match(site.warnings[2], /"drawing\.playerChoice" .* not "no"; true applies/);
});

test('the fixes: each true or false and off as shipped; a fix the file leaves out stays off', async () => {
  const site = await siteOf({ fixes: { discoverSpellTarget: true, spellIconUntilCast: 'yes', unknownFix: true } });
  assert.deepEqual(site.settings.fixes, { ...NO_FIXES, discoverSpellTarget: true });
  assert.equal(site.warnings.length, 2);
  assert.match(site.warnings[0], /"fixes\.spellIconUntilCast" must be one of \[true,false\], not "yes"; false applies/);
  assert.match(site.warnings[1], /unknown option "fixes\.unknownFix"/);
});

test('a WebSocket path: "/" or plain segments, as the client checks it', async () => {
  const good = ['/', '/game', '/game/', '/a/b-c/d.e_f~g', '/%2Fx', `/${'a'.repeat(255)}`];
  const bad = ['', 'game', '//', '/a//b', '/./x', '/x/..', '/%zz', '/a b', '/a?b', '/a#b', `/${'a'.repeat(256)}`, 7,
    null];
  for (const path of good) {
    const site = await siteOf({ server: { path } });
    assert.equal(site.settings.server.path, path, `taken: ${path}`);
  }
  for (const path of bad) {
    const site = await siteOf({ server: { path } });
    assert.equal(site.settings.server.path, '/', `refused: ${JSON.stringify(path)}`);
    assert.equal(site.warnings.length, 1);
  }
});

test('unknown sections and options are ignored with a warning; a section that is no object keeps its own', async () => {
  const site = await siteOf({ sound: { volume: 3 }, drawing: { default: 'classic', smooth: true }, server: '/game' });
  assert.deepEqual(site.settings, { ...SHIPPED, drawing: { default: 'classic', playerChoice: true } });
  assert.equal(site.warnings.length, 3);
  assert.match(site.warnings[0], /unknown section "sound"/);
  assert.match(site.warnings[1], /unknown option "drawing\.smooth"/);
  assert.match(site.warnings[2], /"server" is not an object/);
});

test('a file that is missing, not JSON, not an object or not answered keeps every shipped value', async () => {
  for (const answer of [404, 'not json', [1, 2], null, 'x', new Error('offline')]) {
    const site = await siteOf(answer);
    assert.deepEqual(site.settings, SHIPPED, `answer ${JSON.stringify(answer)}`);
    assert.equal(site.warnings.length, 1);
  }
});

// verity-settings.js on a page: `stored` is localStorage's content (null: storage that throws), `site` what
// window.veritySite gives (it resolves when the test calls settle()).
function settingsPage(stored, site = SHIPPED) {
  const buttons = [];
  const intervals = [];
  const deleted = [];
  const store = stored === null ? null : new Map(Object.entries(stored));
  const storage = {
    getItem(key) {
      if (!store) throw new Error('SecurityError');
      return store.has(key) ? store.get(key) : null;
    },
    setItem(key, value) {
      if (!store) throw new Error('SecurityError');
      store.set(key, String(value));
    },
    removeItem(key) {
      if (!store) throw new Error('SecurityError');
      store.delete(key);
    },
  };
  let settle;
  const siteRead = new Promise((done) => { settle = done; });
  const listeners = new Map();
  const root = { dataset: {} };
  const themeColour = { content: '#0B1230' };
  let reloads = 0;
  const context = {
    addEventListener(type, listener) {
      if (!listeners.has(type)) listeners.set(type, []);
      listeners.get(type).push(listener);
    },
    document: {
      documentElement: root,
      querySelector: (selector) => (selector === 'meta[name="theme-color"]' ? themeColour : null),
    },
    location: { reload: () => { reloads += 1; } },
    indexedDB: { deleteDatabase: (name) => deleted.push(name) },
    localStorage: storage,
    setInterval: (run) => intervals.push(run),
    Module: {},
    veritySiteShipped: copy(SHIPPED),
    veritySite: siteRead,
    verityOverlay: {
      add(label, onClick) {
        const attributes = new Map();
        const button = {
          textContent: label, hidden: false, title: '', dataset: {},
          setAttribute: (name, value) => attributes.set(name, String(value)),
          getAttribute: (name) => (attributes.has(name) ? attributes.get(name) : null),
          press: () => onClick(),
          remove: () => buttons.splice(buttons.indexOf(button), 1),
        };
        buttons.push(button);
        return button;
      },
    },
    JSON,
  };
  context.window = context;
  vm.createContext(context);
  vm.runInContext(SETTINGS_SOURCE, context);
  const [gear, rate, theme, reload] = buttons;
  return {
    context, gear, rate, theme, reload, buttons, deleted, root, themeColour,
    reloads: () => reloads,
    // The loader's report of the site's game interface themes (verity-loader.js publishSkins).
    skins(skins) {
      for (const listener of listeners.get('verity-client-skins') ?? []) listener({ detail: { skins } });
    },
    stored: () => (store ? Object.fromEntries(store) : null),
    async settle() {
      settle(copy(site));
      await new Promise((done) => setImmediate(done));
    },
    tick: () => intervals.forEach((run) => run()),
    shown: () => buttons.filter((button) => !button.hidden).map((button) => button.textContent),
  };
}

test('no choice kept: the shipped Modern until the site is read, then the site default', async () => {
  const page = settingsPage({}, { ...SHIPPED, drawing: { default: 'classic', playerChoice: true } });
  assert.equal(page.context.Module.verityDrawRate, 'modern');
  assert.equal(page.rate.textContent, 'Drawing: Modern (smooth)');
  await page.settle();
  assert.equal(page.context.Module.verityDrawRate, 'classic');
  assert.equal(page.rate.textContent, 'Drawing: Classic (original)');
  assert.equal(page.rate.getAttribute('aria-pressed'), 'false');
  assert.deepEqual(page.deleted, ['eoweb-settings']);
});

test("the player's own choice wins over the site default while the site lets players choose", async () => {
  const page = settingsPage({ 'verity-draw-rate': 'classic' });
  await page.settle();
  assert.equal(page.context.Module.verityDrawRate, 'classic');
  assert.equal(page.gear.hidden, false);
});

test('a site that locks the rate draws at its default whatever was kept, and has no item or gear', async () => {
  const page = settingsPage({ 'verity-draw-rate': 'classic' },
    { ...SHIPPED, drawing: { default: 'modern', playerChoice: false } });
  await page.settle();
  assert.equal(page.context.Module.verityDrawRate, 'modern');
  assert.equal(page.rate.hidden, true);
  assert.equal(page.gear.hidden, true);
  page.skins([{ file: 'synchro000.ini', name: 'Synchro: Original' }]); // a site with themes: the gear holds the theme
  assert.equal(page.gear.hidden, false);
  page.gear.press();
  assert.equal(page.rate.hidden, true);
  assert.equal(page.theme.hidden, false);
  assert.deepEqual(page.stored(), { 'verity-draw-rate': 'classic' }); // the choice stays for when the site unlocks
});

test('the gear shows and hides its item; pressing the item switches the rate and keeps it', async () => {
  const page = settingsPage({});
  await page.settle();
  assert.equal(page.rate.hidden, true);
  page.gear.press();
  assert.equal(page.gear.getAttribute('aria-expanded'), 'true');
  assert.equal(page.rate.hidden, false);
  page.rate.press();
  assert.equal(page.context.Module.verityDrawRate, 'classic');
  assert.deepEqual(page.stored(), { 'verity-draw-rate': 'classic' });
  page.rate.press();
  assert.equal(page.context.Module.verityDrawRate, 'modern');
  assert.deepEqual(page.stored(), { 'verity-draw-rate': 'modern' });
  page.gear.press();
  assert.equal(page.rate.hidden, true);
});

test("the eoweb-draw-rate key moves to verity-draw-rate once; a kept new one is not overwritten", async () => {
  const moved = settingsPage({ 'eoweb-draw-rate': 'classic' });
  assert.deepEqual(moved.stored(), { 'verity-draw-rate': 'classic' });
  await moved.settle();
  assert.equal(moved.context.Module.verityDrawRate, 'classic');

  const both = settingsPage({ 'eoweb-draw-rate': 'classic', 'verity-draw-rate': 'modern' });
  assert.deepEqual(both.stored(), { 'verity-draw-rate': 'modern' });
});

test('a kept value that is no rate is ignored; storage that throws leaves the site default', async () => {
  const garbage = settingsPage({ 'verity-draw-rate': 'fast' },
    { ...SHIPPED, drawing: { default: 'classic', playerChoice: true } });
  await garbage.settle();
  assert.equal(garbage.context.Module.verityDrawRate, 'classic');

  const blocked = settingsPage(null, { ...SHIPPED, drawing: { default: 'classic', playerChoice: true } });
  await blocked.settle();
  assert.equal(blocked.context.Module.verityDrawRate, 'classic');
  blocked.rate.press(); // not kept, but chosen for the session
  assert.equal(blocked.context.Module.verityDrawRate, 'modern');
});

test("0.3.29K's window menu: a corner button once the program hands over its table, a submenu at a time", async () => {
  const page = settingsPage({});
  await page.settle();
  const menu = page.buttons[4];
  assert.equal(menu.textContent, '☰');
  const base = 5; // the menu's items come after the gear, the rate, the theme, the theme's reload and the menu button
  page.tick();
  assert.equal(menu.hidden, true); // 0.0.28: no table, no button
  page.context.Module.veritySystemMenu = JSON.stringify([
    { id: 61728, text: '&Restore', checked: false, radio: false },
    { text: 'Size', items: [{ id: 170, text: 'Scale: 1x', checked: false, radio: true },
      { id: 171, text: 'Scale: 2x', checked: true, radio: true }] },
    { text: 'Game', items: [{ id: 184, text: 'Drop bars', checked: true, radio: false }, { separator: true },
      { id: 192, text: 'Refresh (F12)', checked: false, radio: false }] },
  ]);
  page.tick();
  assert.equal(menu.hidden, false);
  menu.press();
  assert.equal(menu.getAttribute('aria-expanded'), 'true');
  const heads = page.buttons.slice(base).map((button) => button.textContent);
  assert.deepEqual(heads, ['Size ▸', 'Game ▸']);
  page.buttons[base + 1].press(); // Game
  assert.deepEqual(page.buttons.slice(base).map((button) => button.textContent),
    ['Size ▸', 'Game ▾', '✓ Drop bars', 'Refresh (F12)']);
  page.buttons[base].press(); // Size: Game closes
  const items = page.buttons.slice(base);
  assert.deepEqual(items.map((button) => button.textContent),
    ['Size ▾', 'Scale: 1x', '● Scale: 2x', 'Game ▸']);
  assert.equal(items[2].getAttribute('role'), 'menuitemradio');
  assert.equal(items[2].getAttribute('aria-checked'), 'true');
  items[1].press();
  items[2].press();
  assert.deepEqual(Array.from(page.context.Module.veritySystemCommands), [170, 171]);
  menu.press();
  assert.equal(page.buttons.length, base); // closed: only the bar's own buttons
});

test('a client without interface themes (0.0.28) has no theme item and never touches setup.ini', async () => {
  const page = settingsPage({ 'verity-theme': 'skin:synchro000.ini' });
  await page.settle();
  page.gear.press();
  assert.deepEqual(page.shown(), ['⚙', 'Drawing: Modern (smooth)']);
  assert.equal(page.theme.textContent, 'Theme: Default'); // the kept theme is not this site's
  assert.equal(page.root.dataset.theme, undefined);
  assert.equal(page.themeColour.content, '#0B1230');
});

test("0.3.29K's themes: Default, Ever Endless, Synchro's three, written as ThemeFile=, a reload to change", () => {
  const SKINS = [{ file: 'everendless000.ini', name: 'ever endless' },
    { file: 'synchro000.ini', name: 'Synchro: Original' }, { file: 'synchromodern000.ini', name: 'Synchro: Modern' },
    { file: 'synchromono000.ini', name: 'Synchro: Mono' }];
  const page = settingsPage({ 'verity-theme': 'skin:everendless000.ini' });
  page.skins(SKINS);
  assert.equal(page.theme.textContent, 'Theme: Ever Endless');
  assert.deepEqual(copy(page.context.verityTheme.setupIni()), { ThemeFile: 'everendless000.ini' });
  page.gear.press();
  assert.deepEqual(page.shown(), ['⚙', 'Drawing: Modern (smooth)', 'Theme: Ever Endless']);
  page.theme.press();
  assert.equal(page.theme.textContent, 'Theme: Synchro: Original');
  assert.equal(page.stored()['verity-theme'], 'skin:synchro000.ini');
  assert.equal(page.reload.hidden, false); // the game still runs Ever Endless
  assert.equal(page.root.dataset.theme, undefined); // the page around the game keeps its look
  page.gear.press();
  assert.equal(page.reload.hidden, true);
  page.gear.press();
  page.reload.press();
  assert.equal(page.reloads(), 1);
  page.theme.press();
  assert.equal(page.theme.textContent, 'Theme: Synchro: Modern');
  assert.equal(page.stored()['verity-theme'], 'skin:synchromodern000.ini');
  page.theme.press();
  assert.equal(page.theme.textContent, 'Theme: Synchro: Mono');
  assert.equal(page.stored()['verity-theme'], 'skin:synchromono000.ini');
  page.theme.press();
  assert.equal(page.theme.textContent, 'Theme: Default');
  assert.equal(page.stored()['verity-theme'], 'default');
  page.theme.press();
  assert.equal(page.theme.textContent, 'Theme: Ever Endless');
  assert.equal(page.reload.hidden, true);

  const synchro = settingsPage({ 'verity-theme': 'skin:synchromono000.ini' });
  synchro.skins(SKINS);
  assert.deepEqual(copy(synchro.context.verityTheme.setupIni()), { ThemeFile: 'synchromono000.ini' });
  assert.deepEqual(copy(settingsPage({ 'verity-theme': 'default' }).context.verityTheme.setupIni()),
    { ThemeFile: 'default' });
  // never chosen: the site's setup.ini decides; a pick then needs a reload
  const fresh = settingsPage({});
  fresh.skins(SKINS);
  assert.deepEqual(copy(fresh.context.verityTheme.setupIni()), {});
  fresh.gear.press();
  fresh.theme.press();
  assert.equal(fresh.theme.textContent, 'Theme: Ever Endless');
  assert.equal(fresh.reload.hidden, false);
  // storage that throws: chosen for the visit
  const blocked = settingsPage(null);
  blocked.skins(SKINS);
  blocked.theme.press();
  assert.equal(blocked.theme.textContent, 'Theme: Ever Endless');
});
