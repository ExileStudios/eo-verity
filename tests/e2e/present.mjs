// The large-screen and phone presentation (client/web/verity-present.js), checked in headless Chrome on the game's
// menu (no game server needed): for each viewport and device pixel ratio, that
//   - the scale chosen is the one it should be (Pixel perfect unless that leaves more than 15% unused, then Fill);
//   - the picture is the game's frame: sampled game pixels read from the displayed picture equal SDL's canvas, exactly
//     where the scale is whole, within a blend elsewhere;
//   - input is exact: real mouse moves at the centres of a grid of game pixels reach the game as those pixels
//     (Module.verityPointerLog, what the platform delivered);
//   - the picture lies inside the viewport;
//   - the corner shows the frame counter and the settings button (verity-settings.js), and never covers the game;
// and on phone sizes (Android and iPhone, touch) that the page never scrolls, that the touch controls
// (verity-controls.js) lie in their published bands, clear of the game and the corner, that the keyboard (the viewport
// shrinking, as interactive-widget=resizes-content does) keeps the game's scale and lifts its bottom onto the
// keyboard's top, that closing it puts the game back, that turning the phone rescales, and that taps land exactly
// throughout. Records what drawing costs, and screenshots.
//
// Usage: node present.mjs <build dir> [--out DIR] [--quick] [--assets DIR] [--page DIR]
// --quick (the gate's present stage): the desktop sizes cut to 1920 x 1080 and 800 x 600, the phones in full.
// --assets: the 0.0.28 assets (default: the checkout's assets/); --page: a client/web folder whose controls and
// presentation are served over the build's (lib/session.mjs pageOverrides).
import { mkdirSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { chromium } from 'playwright-core';
import { BROWSER_ARGS, findBrowser } from './lib/browser.mjs';
import { startStaticServer } from './lib/servers.mjs';
import { pageOverrides } from './lib/session.mjs';

const REPO = resolve(import.meta.dirname, '..', '..');
const START_TIMEOUT_MS = 120_000;
// 800 x 600: the picture fills the window, so the page keeps a strip for the corner bar.
const DESKTOP_SIZES = [[1920, 1080], [1366, 768], [1024, 640], [800, 600]];
const RATIOS = [1, 1.25, 2];
const PHONES = [
  { name: 'android', width: 915, height: 412, ratio: 2.625,
    agent: 'Mozilla/5.0 (Linux; Android 14; Pixel 7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/137.0.0.0 '
      + 'Mobile Safari/537.36' },
  { name: 'iphone', width: 844, height: 390, ratio: 3,
    agent: 'Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) '
      + 'Version/18.0 Mobile/15E148 Safari/604.1' },
];
// Other landscape phone sizes, checked for where the controls sit.
// 740 x 280 and 770 x 277: a phone on its side with the browser's address bar shown.
const MORE_LANDSCAPES = [[932, 430], [740, 360], [740, 280], [770, 277]];
const CENTRE_PX = 2; // beside the picture the pad and the buttons centre on its middle within this
const MARGIN_PX = 6; // the controls' margin inside their band (verity-controls.js)
const KEYBOARD_PX = 260; // how much of the screen an on-screen keyboard takes in landscape

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

// The game pixels checked: the corners, the edges' middles, and a spread inside.
const GRID = [[0, 0], [639, 0], [0, 479], [639, 479], [320, 0], [320, 479], [0, 240], [639, 240]];
for (let i = 1; i <= 12; i += 1) GRID.push([(i * 53) % 640, (i * 37 + 11) % 480]);

async function openGame(browser, url, contextOptions, query) {
  const context = await browser.newContext(contextOptions);
  const page = await context.newPage();
  const errors = [];
  page.on('pageerror', (error) => errors.push(error.message));
  await page.goto(`${url}?${query}`);
  await page.waitForSelector('#start', { state: 'hidden', timeout: START_TIMEOUT_MS });
  await page.waitForFunction(() => window.verityPresent?.layout() && window.verityPresentStats.presented > 3,
    null, { timeout: START_TIMEOUT_MS });
  await page.waitForTimeout(1500); // the menu drawn
  return { context, page, errors };
}

// The corner: its buttons' labels and the frame counter's text, two full periods after the counter first shows (its
// first period may include the start-up).
async function corner(page) {
  await page.waitForFunction(() => /^\d+ fps$/.test(document.querySelector('#overlay .fps')?.textContent ?? ''),
    null, { timeout: 5000 }).catch(() => {});
  await page.waitForTimeout(2100);
  return page.evaluate(() => ({
    buttons: [...document.querySelectorAll('#overlay button')].filter((b) => !b.hidden).map((b) => b.textContent),
    fps: document.querySelector('#overlay .fps')?.textContent ?? '',
  }));
}

// Displayed picture against the game's frame, at the device pixel under each sampled game pixel's centre.
async function comparePicture(page) {
  return page.evaluate((grid) => {
    const layout = window.verityPresent.layout();
    const frame = window.verityPresent.frame();
    // SDL's canvas shown itself (a whole scale, nearest neighbour by CSS): what the page put into it.
    const shownCanvas = document.getElementById('canvas').getContext('2d').getImageData(0, 0, 640, 480).data;
    let exact = 0;
    let worst = 0;
    for (const [x, y] of grid) {
      const shown = window.verityPresent.readView(Math.floor((x + 0.5) * layout.scale),
        Math.floor((y + 0.5) * layout.scale)) ?? [...shownCanvas.subarray((y * 640 + x) * 4, (y * 640 + x) * 4 + 3)];
      const at = (y * 640 + x) * 4;
      const difference = Math.max(...[0, 1, 2].map((c) => Math.abs(shown[c] - frame[at + c])));
      if (difference === 0) exact += 1;
      worst = Math.max(worst, difference);
    }
    return { exact, of: grid.length, worst, shown: layout.shown,
      whole: Math.abs(layout.scale - Math.round(layout.scale)) < 1e-9 };
  }, GRID);
}

// Real mouse moves at game pixel centres; what the game received.
async function checkInput(page) {
  const box = await page.locator('#canvas').boundingBox();
  const misses = [];
  for (const [x, y] of GRID) {
    await page.mouse.move(box.x + ((x + 0.5) * box.width) / 640, box.y + ((y + 0.5) * box.height) / 480);
    // The game reads its input once per loop pass: wait for the move to arrive (or give up), then read it.
    await page.waitForFunction(([wx, wy]) => {
      const last = (Module.verityPointerLog ?? []).filter((entry) => entry[0] === 4).at(-1);
      return last && last[1] === wx && last[2] === wy;
    }, [x, y], { timeout: 1500 }).catch(() => {});
    const got = await page.evaluate(() => (Module.verityPointerLog ?? []).filter((entry) => entry[0] === 4).at(-1));
    if (!got || got[1] !== x || got[2] !== y) misses.push(`${x},${y}->${got ? `${got[1]},${got[2]}` : 'none'}`);
  }
  return misses;
}

async function main() {
  const build = resolve(process.argv[2] ?? '');
  const outDir = resolve(option('--out', join(REPO, 'out', 'e2e-present')));
  mkdirSync(outDir, { recursive: true });
  const quick = process.argv.includes('--quick');
  const pageDir = option('--page', '');
  const web = await startStaticServer(build, { 'assets/': resolve(option('--assets', join(REPO, 'assets'))) },
    pageOverrides(build, pageDir ? resolve(pageDir) : ''));
  const browser = await chromium.launch({ executablePath: findBrowser(), headless: true, args: BROWSER_ARGS });
  const results = [];
  const failures = [];
  try {
    // The page at 1920 x 1080, and its corner up close.
    {
      const { context, page } = await openGame(browser, web.url,
        { viewport: { width: 1920, height: 1080 }, deviceScaleFactor: 1 }, 'prefetch=0');
      const seen = await corner(page);
      console.log(`desktop corner: buttons [${seen.buttons.join(', ')}] counter "${seen.fps}"`);
      if (seen.buttons.join(',') !== '⚙') failures.push(`desktop corner has buttons: ${seen.buttons.join(', ')}`);
      if (!/^\d+ fps$/.test(seen.fps)) failures.push(`desktop corner counter reads "${seen.fps}"`);
      await page.screenshot({ path: join(outDir, 'present-1920x1080.png') });
      await page.screenshot({ path: join(outDir, 'present-1920x1080-corner.png'),
        clip: { x: 1920 - 240, y: 0, width: 240, height: 60 } });
      await context.close();
    }
    for (const [width, height] of quick ? [DESKTOP_SIZES[0], DESKTOP_SIZES.at(-1)] : DESKTOP_SIZES) {
      for (const ratio of RATIOS) {
        const { context, page, errors } = await openGame(browser, web.url,
          { viewport: { width, height }, deviceScaleFactor: ratio }, 'prefetch=0');
        const layout = await page.evaluate(() => window.verityPresent.layout());
        const picture = await comparePicture(page);
        const misses = await checkInput(page);
        const inside = layout.left >= 0 && layout.top >= 0 && layout.left + layout.cssWidth <= width + 0.01
          && layout.top + layout.cssHeight <= height + 0.01;
        // The area the scale was chosen for: the whole window, or less a thin strip for the corner bar when no
        // letterbox space holds it (the picture would fill the window).
        const area = layout.area;
        const fit = Math.min((area.width * ratio) / 640, (area.height * ratio) / 480);
        const expected = Math.floor(fit) >= 1 && Math.floor(fit) / fit >= 0.85 ? 'pixel' : 'fill';
        const strip = Math.max(width - area.width, height - area.height);
        const bar = await page.evaluate(() => {
          const box = document.getElementById('overlay').getBoundingClientRect();
          return [box.left, box.top, box.right, box.bottom];
        });
        const covers = !(bar[2] <= layout.left || bar[0] >= layout.left + layout.cssWidth || bar[3] <= layout.top
          || bar[1] >= layout.top + layout.cssHeight);
        const row = { width, height, ratio, chosen: layout.mode, scale: +layout.scale.toFixed(4), picture,
          misses: misses.length, inside, strip, covers };
        results.push(row);
        const problems = [];
        if (layout.mode !== expected) problems.push(`chose ${layout.mode}, expected ${expected}`);
        if (covers) problems.push(`the corner bar ${bar.map((v) => v.toFixed(1))} covers the game`);
        if (strip > 64) problems.push(`a ${strip}px strip kept for the corner bar`);
        if (misses.length) problems.push(`input ${misses.join(' ')}`);
        if (picture.whole && picture.exact !== picture.of) problems.push(`picture ${picture.exact}/${picture.of}`);
        if (!inside) problems.push('outside the viewport');
        if (problems.length) failures.push(`${width}x${height}@${ratio}: ${problems.join('; ')}`);
        console.log(`${width}x${height}@${ratio} -> ${layout.mode} x${layout.scale.toFixed(3)} `
          + `[${picture.shown}] picture ${picture.exact}/${picture.of} exact (worst ${picture.worst}) `
          + `input misses ${misses.length}${strip ? `, ${strip}px strip for the bar` : ''}`
          + `${inside ? '' : ' OUTSIDE'}${covers ? ' COVERED' : ''}`);
        const stats = await page.evaluate(() => window.verityPresentStats);
        console.log(`  cost: ${stats.presented} frames shown (${stats.dropped} replaced before shown), `
          + `${stats.uploads} uploads, ${(stats.uploadMs / Math.max(1, stats.uploads)).toFixed(3)} ms average, `
          + `${stats.maxUploadMs.toFixed(3)} ms worst; conversion `
          + `${(stats.convertMs / Math.max(1, stats.presented)).toFixed(3)} ms average; `
          + `backdrop ${stats.backdrops} refreshes, `
          + `${(stats.backdropMs / Math.max(1, stats.backdrops)).toFixed(3)} ms average`);
        if (errors.length) failures.push(`${width}x${height}@${ratio}: page errors ${errors.join('; ')}`);
        await context.close();
      }
    }
    // Phones: the page locked while the keyboard opens and closes and the phone turns. With the keyboard up the game
    // keeps its scale and is lifted so its bottom sits on the keyboard's top (the top may leave the screen); closed,
    // it is back where it was; only a turn rescales. Taps land exactly throughout.
    for (const phone of PHONES) {
      const options = { viewport: { width: phone.width, height: phone.height }, deviceScaleFactor: phone.ratio,
        isMobile: true, hasTouch: true, userAgent: phone.agent };
      const { context, page, errors } = await openGame(browser, web.url, options, 'prefetch=0');
      const fail = (label, what) => failures.push(`${phone.name} ${label}: ${what}`);
      const near = (a, b) => Math.abs(a - b) <= 0.51;
      const check = async (label, { keyboard = false, before = null } = {}) => {
        const state = await page.evaluate(() => {
          const rect = document.getElementById('canvas').getBoundingClientRect();
          const box = document.getElementById('overlay').getBoundingClientRect();
          const visible = window.visualViewport;
          const regions = window.verityRegions();
          return { scrollY, scrollX, scale: window.verityPresent.layout().scale,
            published: regions && [regions.game.left, regions.game.top, regions.game.right, regions.game.bottom,
              regions.bar.left, regions.bar.top, regions.bar.right, regions.bar.bottom],
            rect: [rect.left, rect.top, rect.right, rect.bottom], bar: [box.left, box.top, box.right, box.bottom],
            visible: [visible.offsetLeft, visible.offsetTop, visible.offsetLeft + visible.width,
              visible.offsetTop + visible.height], focused: document.activeElement?.tagName,
            controls: regions?.controls && {
              // Each part's band: the whole band (room) it may take when the cut band is too short for it.
              bands: Object.fromEntries(['left', 'right'].map((side) => {
                const band = regions.controls.room?.[side] ?? regions.controls[side];
                return [side, [band.left, band.top, band.right, band.bottom]];
              })),
              parts: [['pad', '#controls .pad', 'left'], ['buttons', '#controls .actions', 'right']]
                .map(([name, selector, band]) => ({ name, band, element: document.querySelector(selector) }))
                .filter((part) => part.element && part.element.offsetParent !== null)
                .map(({ name, band, element }) => {
                  const shown = element.getBoundingClientRect();
                  return { name, band, box: [shown.left, shown.top, shown.right, shown.bottom] };
                }),
            } };
        });
        const [l, t, r, b] = state.rect;
        const [vl, vt, vr, vb] = state.visible;
        const bar = state.bar;
        if (!(bar[2] <= l || bar[0] >= r || bar[3] <= t || bar[1] >= b)) fail(label, 'the corner bar covers the game');
        // The touch controls: each shown part inside its band, clear of the game and the corner bar, on screen.
        const apart = (a, z) => a[2] <= z[0] + 0.5 || a[0] >= z[2] - 0.5 || a[3] <= z[1] + 0.5 || a[1] >= z[3] - 0.5;
        if (!state.controls) fail(label, 'no control bands published');
        // With the keyboard down the pad and the buttons (Attack) are always shown.
        for (const name of keyboard ? [] : ['pad', 'buttons']) {
          if (!state.controls?.parts.some((part) => part.name === name)) fail(label, `the ${name} are not shown`);
        }
        for (const part of state.controls?.parts ?? []) {
          const band = state.controls.bands[part.band];
          const inBand = part.box[0] >= band[0] - 0.5 && part.box[1] >= band[1] - 0.5 && part.box[2] <= band[2] + 0.5
            && part.box[3] <= band[3] + 0.5;
          if (!inBand) fail(label, `the ${part.name} leaves its band`);
          if (!apart(part.box, state.rect)) fail(label, `the ${part.name} covers the game`);
          if (!apart(part.box, bar)) fail(label, `the ${part.name} covers the corner bar`);
        }
        // Beside the picture (landscape, keyboard down) the pad and the buttons both centre on its middle, or as near
        // it as their band lets them (against its top or bottom margin).
        if (!keyboard && state.rect[2] - state.rect[0] < vr - vl - 1) {
          const middle = (state.rect[1] + state.rect[3]) / 2;
          for (const part of state.controls?.parts ?? []) {
            const centre = (part.box[1] + part.box[3]) / 2;
            const band = state.controls.bands[part.band];
            const against = Math.abs(part.box[1] - band[1] - MARGIN_PX) <= 1
              || Math.abs(band[3] - part.box[3] - MARGIN_PX) <= 1;
            if (Math.abs(centre - middle) > CENTRE_PX && !against) {
              fail(label, `the ${part.name} centres at ${centre.toFixed(1)}, the picture at ${middle.toFixed(1)}`);
            }
          }
        }
        if (bar[0] < vl - 0.5 || bar[1] < vt - 0.5 || bar[2] > vr + 0.5 || bar[3] > vb + 0.5) {
          fail(label, `the corner bar ${bar.map((v) => v.toFixed(1))} leaves the visible area`);
        }
        // With the keyboard up only the top may leave the screen.
        const inside = l >= vl - 0.01 && (keyboard || t >= vt - 0.01) && r <= vr + 0.01 && b <= vb + 0.01;
        console.log(`${phone.name} ${label}: scroll ${state.scrollX},${state.scrollY} scale ${state.scale.toFixed(3)} `
          + `game ${state.rect.map((v) => v.toFixed(1)).join(',')} visible ${state.visible.map((v) => v.toFixed(1))
            .join(',')} bar ${bar.map((v) => v.toFixed(1)).join(',')} focus ${state.focused}`
          + ` controls ${(state.controls?.parts ?? [])
            .map((part) => `${part.name} ${part.box.map((v) => v.toFixed(0))}`).join(' ')}${inside ? '' : ' OUTSIDE'}`);
        // The regions the page publishes for its controls (window.verityRegions) are the game and bar as shown.
        const shownNow = [...state.rect, ...bar];
        if (!state.published || state.published.some((value, i) => Math.abs(value - shownNow[i]) > 0.51)) {
          fail(label, `published regions ${state.published} differ from the page ${shownNow}`);
        }
        if (state.scrollY !== 0 || state.scrollX !== 0) fail(label, 'page scrolled');
        if (!inside) fail(label, 'game outside the visible area');
        if (before) {
          if (state.scale !== before.scale) fail(label, `scale ${state.scale} changed from ${before.scale}`);
          const [, , , beforeBottom] = before.rect;
          const wanted = keyboard ? Math.min(beforeBottom, vb) : beforeBottom;
          if (!near(b, wanted)) fail(label, `game bottom ${b.toFixed(2)}, wanted ${wanted.toFixed(2)}`);
          if (!near(l, before.rect[0]) || !near(r, before.rect[2])) fail(label, 'game moved sideways');
          if (!keyboard && !near(t, before.rect[1])) fail(label, 'game not back where it was');
        }
        await page.screenshot({ path: join(outDir, `phone-${phone.name}-${label}.png`) });
        return state;
      };
      // A tap on a game pixel lands on exactly that pixel.
      const tap = async (label, x, y) => {
        const box = await page.locator('#canvas').boundingBox();
        await page.touchscreen.tap(box.x + ((x + 0.5) * box.width) / 640, box.y + ((y + 0.5) * box.height) / 480);
        await page.waitForTimeout(300);
        const downs = await page.evaluate(() => (Module.verityPointerLog ?? []).filter((entry) => entry[0] === 2));
        const last = downs.at(-1);
        console.log(`${phone.name} ${label}: tap at game ${x},${y} -> ${last ? `${last[1]},${last[2]}` : 'nothing'}`);
        if (!last || Math.abs(last[1] - x) > 1 || Math.abs(last[2] - y) > 1) {
          fail(label, `tap landed at ${last ? `${last[1]},${last[2]}` : 'nothing'}`);
        }
      };
      const settle = () => page.waitForTimeout(400);
      // The keyboard field focused (as a game text box taking the focus does, verity-touch.js) or let go, and the
      // viewport shrunk or grown as the phone's keyboard does. (A tap outside the game's text boxes lets the field go
      // by itself, so each call says which.)
      const keyboard = async (height) => {
        const opening = height < page.viewportSize().height;
        await page.evaluate((open) => (open ? window.verityKeyboard.open() : window.verityKeyboard.close()), opening);
        await page.setViewportSize({ width: page.viewportSize().width, height });
        await settle();
      };
      const landscape = await check('landscape');
      // The corner on a phone: the counter and the settings button (the touch controls are in their bands).
      const seen = await corner(page);
      console.log(`${phone.name} corner: buttons [${seen.buttons.join(', ')}] counter "${seen.fps}"`);
      if (seen.buttons.join(',') !== '⚙') fail('corner', `buttons ${seen.buttons.join(', ')}`);
      if (!/^\d+ fps$/.test(seen.fps)) fail('corner', `counter reads "${seen.fps}"`);
      const [barLeft, barTop, barRight, barBottom] = landscape.bar;
      await page.screenshot({ path: join(outDir, `phone-${phone.name}-corner.png`), clip: { x: Math.max(0, barLeft - 8),
        y: Math.max(0, barTop - 8), width: barRight - barLeft + 16, height: barBottom - barTop + 16 } });
      await keyboard(phone.height - KEYBOARD_PX);
      await check('landscape-keyboard-open', { keyboard: true, before: landscape });
      await tap('landscape-keyboard-open', 320, 470); // the chat line, just above the keyboard
      await keyboard(phone.height);
      await check('landscape-keyboard-closed', { before: landscape });
      await page.setViewportSize({ width: phone.height, height: phone.width });
      await settle();
      const portrait = await check('portrait');
      await keyboard(phone.width - KEYBOARD_PX);
      await check('portrait-keyboard-open', { keyboard: true, before: portrait });
      await tap('portrait-keyboard-open', 320, 470);
      await keyboard(phone.width);
      await check('portrait-keyboard-closed', { before: portrait });
      await page.setViewportSize({ width: phone.width, height: phone.height });
      await settle();
      await check('landscape-again', { before: landscape });
      await tap('landscape-again', 320, 240);
      for (const [width, height] of MORE_LANDSCAPES) {
        await page.setViewportSize({ width, height });
        await settle();
        await check(`landscape-${width}x${height}`);
      }
      if (errors.length) failures.push(`${phone.name}: page errors ${errors.join('; ')}`);
      await context.close();
    }
  } finally {
    await browser.close();
    web.server.close();
  }
  writeFileSync(join(outDir, 'present-results.json'), JSON.stringify(results, null, 1) + '\n');
  if (failures.length) console.log(`PRESENT RESULT FAIL\n${failures.join('\n')}`);
  else console.log('PRESENT RESULT ok');
  process.exitCode = failures.length ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
