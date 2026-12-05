// The touch controls (client/web/verity-controls.js) on the phone and tablet screens players have, in headless Chrome
// on the game's menu (no game server needed): for each size, with touch, a coarse pointer and the phone's own pixel
// ratio, that
//   - Attack is shown, at least 56 x 56 CSS pixels, inside the visible area, clear of the game picture and the corner
//     bar, and that a touch on it holds Ctrl down (a keydown reaching the game's canvas) until the finger lifts;
//   - the movement pad is shown, its arms at least 56 px, and every other control too, none over the picture or the
//     bar, none off screen, none over another;
//   - every page the main page opens (Spells or Hotkeys, Emote, 0.3.29K's More) shows whole or in parts that a Next
//     control steps through, a Back control on each of them; Back brings the main page again.
// The landscape sizes are phones' with the browser's address bar shown (280, 277, 330 tall) and hidden. A screenshot
// of each size's main page goes to --out.
//
// Usage: node controls.mjs <build dir> [--assets DIR] [--page DIR] [--out DIR] [--label NAME] [--only WxH,...]
// --assets: the game's assets for the build's client (default: VERITY_ASSETS, or the checkout's assets/ or
//   assets-0.3.29k/, lib/session.mjs); --page: a client/web folder whose verity-controls.js, verity-present.js and
//   index.html style for #controls and #overlay are served in place of the build's (a page change checked against an
//   earlier build, no rebuild); --label: the screenshots' prefix.
// Prints a table, one row per size, and "CONTROLS RESULT ok" when every check passed.
import { mkdirSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { chromium } from 'playwright-core';
import { BROWSER_ARGS, findBrowser } from './lib/browser.mjs';
import { startStaticServer } from './lib/servers.mjs';
import { assetsFolder, assetsPath, clientVersion, pageOverrides } from './lib/session.mjs';

const REPO = resolve(import.meta.dirname, '..', '..');
const START_TIMEOUT_MS = 120_000;
const CELL_MIN_PX = 56;
const ANDROID = 'Mozilla/5.0 (Linux; Android 14; Pixel 7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/137.0.0.0 '
  + 'Mobile Safari/537.36';
const IPAD = 'Mozilla/5.0 (iPad; CPU OS 18_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 '
  + 'Mobile/15E148 Safari/604.1';
// [width, height, device pixel ratio, user agent]
const SIZES = [
  // Phones on their side: the address bar shown (280, 277, 330 tall), then hidden.
  [740, 280, 2.625], [770, 277, 2.8125], [800, 330, 2.625], [844, 390, 3], [915, 412, 2.625], [932, 430, 3],
  // Upright phones and tablets both ways.
  [412, 915, 2.625], [390, 844, 3], [360, 740, 3], [1024, 768, 2, IPAD], [768, 1024, 2, IPAD], [1280, 800, 2],
  [800, 1280, 2],
];

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

// What the page shows now: the picture, the bar, the pad, and each control button with its box.
function readControls(page) {
  return page.evaluate(() => {
    const box = (element) => {
      const rect = element.getBoundingClientRect();
      return [rect.left, rect.top, rect.right, rect.bottom];
    };
    const shown = (element) => element && element.offsetParent !== null && !element.closest('[hidden]');
    const visible = window.visualViewport;
    const pad = document.querySelector('#controls .pad');
    const actions = document.querySelector('#controls .actions');
    return {
      area: [visible.offsetLeft, visible.offsetTop, visible.offsetLeft + visible.width,
        visible.offsetTop + visible.height],
      game: box(document.getElementById('canvas')),
      bar: box(document.getElementById('overlay')),
      page: actions?.dataset.page ?? null,
      pad: shown(pad) ? box(pad) : null,
      buttons: shown(actions) ? [...actions.children].filter(shown).map((element) => ({
        id: element.dataset.control, label: element.textContent, box: box(element) })) : [],
    };
  });
}

const apart = (a, z) => a[2] <= z[0] + 0.5 || a[0] >= z[2] - 0.5 || a[3] <= z[1] + 0.5 || a[1] >= z[3] - 0.5;
const inside = (a, z) => a[0] >= z[0] - 0.5 && a[1] >= z[1] - 0.5 && a[2] <= z[2] + 0.5 && a[3] <= z[3] + 0.5;
const size = (b) => `${(b[2] - b[0]).toFixed(0)}x${(b[3] - b[1]).toFixed(0)}`;

// The checks every page of controls must pass: each control big enough, on screen, clear of the picture, the bar and
// each other.
function checkShown(state, fail) {
  for (const button of state.buttons) {
    const [w, h] = [button.box[2] - button.box[0], button.box[3] - button.box[1]];
    if (w < CELL_MIN_PX - 0.5 || h < CELL_MIN_PX - 0.5) fail(`${button.id} is ${size(button.box)}`);
    if (!inside(button.box, state.area)) fail(`${button.id} leaves the screen`);
    if (!apart(button.box, state.game)) fail(`${button.id} covers the game picture`);
    if (!apart(button.box, state.bar)) fail(`${button.id} covers the corner bar`);
  }
  state.buttons.forEach((a, i) => state.buttons.slice(i + 1).forEach((b) => {
    if (!apart(a.box, b.box)) fail(`${a.id} overlaps ${b.id}`);
  }));
}

async function main() {
  const build = resolve(process.argv[2] ?? '');
  const outDir = resolve(option('--out', join(REPO, 'out', 'e2e-controls')));
  const label = option('--label', 'controls');
  const only = option('--only', '');
  mkdirSync(outDir, { recursive: true });
  const version = clientVersion(build);
  const assets = resolve(option('--assets', assetsFolder(REPO, version)));
  const page = option('--page', '');
  const web = await startStaticServer(build, { [assetsPath(version)]: assets },
    pageOverrides(build, page ? resolve(page) : ''));
  const browser = await chromium.launch({ executablePath: findBrowser(), headless: true, args: BROWSER_ARGS });
  const rows = [];
  const failures = [];
  try {
    for (const [width, height, ratio, agent = ANDROID] of SIZES) {
      if (only && !only.split(',').includes(`${width}x${height}`)) continue;
      const name = `${width}x${height}`;
      const fail = (what) => failures.push(`${version} ${name}: ${what}`);
      const context = await browser.newContext({ viewport: { width, height }, deviceScaleFactor: ratio,
        isMobile: true, hasTouch: true, userAgent: agent });
      const tab = await context.newPage();
      const errors = [];
      tab.on('pageerror', (error) => errors.push(error.message));
      // A file the assets lack (an older asset step's folder has no verity/manifest-id.json) is noted, not failed: the
      // console's own line for it says no more than the response.
      const missing = new Set();
      tab.on('response', (response) => {
        if (response.status() >= 400) missing.add(new URL(response.url()).pathname);
      });
      tab.on('console', (message) => {
        if (message.type() === 'error' && !message.text().startsWith('Failed to load resource')) {
          errors.push(`console: ${message.text()}`);
        }
      });
      await tab.goto(`${web.url}?prefetch=0`);
      await tab.waitForSelector('#start', { state: 'hidden', timeout: START_TIMEOUT_MS });
      await tab.waitForFunction(() => window.verityRegions?.()?.controls, null, { timeout: START_TIMEOUT_MS });
      await tab.evaluate(() => window.veritySite?.catch(() => {}));
      await tab.waitForTimeout(1500); // the site's settings applied (0.3.29K's More), the bar's counter shown
      const cdp = await context.newCDPSession(tab);
      const touchOn = async (selector, heldMs = 60, during = null) => {
        const target = await tab.locator(selector).boundingBox();
        if (!target) throw new Error(`${selector} is not shown`);
        const point = { x: target.x + target.width / 2, y: target.y + target.height / 2 };
        await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [point] });
        await tab.waitForTimeout(heldMs);
        const seen = during ? await during() : null;
        await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
        await tab.waitForTimeout(150);
        return seen;
      };

      const main = await readControls(tab);
      checkShown(main, fail);
      await tab.screenshot({ path: join(outDir, `${label}-${version}-${name}.png`) });
      const attack = main.buttons.find((button) => button.id === 'attack');
      if (!attack) fail('no Attack control on the main page');
      if (!main.pad) fail('no movement pad');
      else {
        if ((main.pad[2] - main.pad[0]) / 3 < CELL_MIN_PX - 1) fail(`the pad is ${size(main.pad)}`);
        if (!apart(main.pad, main.game) || !apart(main.pad, main.bar) || !inside(main.pad, main.area)) {
          fail('the pad covers the picture or the bar, or leaves the screen');
        }
        if (main.buttons.some((button) => !apart(button.box, main.pad))) fail('a button overlaps the pad');
      }

      // Attack holds Ctrl: a keydown for Control reaches the game's canvas on the touch, its keyup when it lifts.
      let ctrl = 'no Attack';
      if (attack) {
        await tab.evaluate(() => {
          window.controlsTestKeys = [];
          const canvas = document.getElementById('canvas');
          for (const type of ['keydown', 'keyup']) {
            canvas.addEventListener(type, (event) => {
              if (event.key === 'Control') window.controlsTestKeys.push(type);
            });
          }
        });
        const during = await touchOn('#controls [data-control="attack"]', 300,
          () => tab.evaluate(() => window.controlsTestKeys.slice()));
        const after = await tab.evaluate(() => window.controlsTestKeys.slice());
        ctrl = during.join(',') === 'keydown' && after.join(',') === 'keydown,keyup' ? 'held' : `${after.join(',')}`;
        if (ctrl !== 'held') fail(`Attack sent ${JSON.stringify(after)} (held: ${JSON.stringify(during)})`);
      }

      // Every page the main page opens, through each of its parts, then Back.
      const opened = [];
      const hasBack = async () => (await tab.locator('#controls [data-control="back"]').count()) > 0;
      const visit = async (opener) => {
        await touchOn(`#controls [data-control="${opener}"]`);
        let state = await readControls(tab);
        const pageName = state.page;
        const seen = new Set();
        let parts = 0;
        let back = false;
        for (let guard = 0; guard < 6; guard += 1) {
          parts += 1;
          checkShown(state, (what) => fail(`${pageName} page: ${what}`));
          if (!state.buttons.length) fail(`${pageName} page: nothing shown`);
          state.buttons.forEach((button) => seen.add(button.id));
          const hasBackHere = state.buttons.some((button) => button.id === 'back');
          const parted = state.buttons.some((button) => button.id === 'next');
          if (parted && !hasBackHere) fail(`${pageName} page: a part without Back`);
          back ||= hasBackHere;
          if (!parted) break;
          await touchOn('#controls [data-control="next"]');
          state = await readControls(tab);
          if (state.buttons.some((button) => seen.has(button.id) && button.id !== 'next' && button.id !== 'back')) {
            break; // round to the first part again
          }
        }
        opened.push(`${pageName}${parts > 1 ? `(${parts} parts)` : ''}`);
        if (!back) throw new Error('no Back on any part');
        // Back from whichever part holds it.
        for (let guard = 0; guard < 6 && !(await hasBack()); guard += 1) {
          await touchOn('#controls [data-control="next"]');
        }
        await touchOn('#controls [data-control="back"]');
        const again = await readControls(tab);
        if (again.page !== 'main') fail(`Back from ${pageName} shows ${again.page}`);
      };
      for (const opener of main.buttons.filter((button) => ['spells', 'emotes', 'more'].includes(button.id))) {
        try {
          await visit(opener.id);
        } catch (error) {
          fail(`the ${opener.id} page: ${error.message}`);
          break; // the main page may not come back
        }
      }
      const row = { version, size: name, ratio, attack: attack ? size(attack.box) : 'MISSING',
        pad: main.pad ? size(main.pad) : 'MISSING', main: main.buttons.map((button) => button.id).join(' '),
        ctrl, pages: opened.join(' '), clear: 'yes' };
      if (errors.length) fail(`page errors: ${errors.join('; ')}`);
      if (failures.some((line) => line.startsWith(`${version} ${name}:`))) row.clear = 'NO';
      rows.push(row);
      console.log(`${version} ${name}@${ratio}: attack ${row.attack}, pad ${row.pad}, ctrl ${ctrl}, `
        + `bar ${main.bar.map((v) => v.toFixed(0))}, game ${main.game.map((v) => v.toFixed(0))}, `
        + `main [${row.main}], pages ${row.pages}${missing.size ? `; not found: ${[...missing].join(' ')}` : ''}`);
      await context.close();
    }
  } finally {
    await browser.close();
    web.server.close();
  }
  writeFileSync(join(outDir, `${label}-${version}.json`), JSON.stringify(rows, null, 1) + '\n');
  if (failures.length) console.log(`CONTROLS RESULT FAIL\n${failures.join('\n')}`);
  else console.log('CONTROLS RESULT ok');
  process.exitCode = failures.length ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
