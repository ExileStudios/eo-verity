// The page starts the game with no click (client/web/verity-loader.js), and the first input both lets the sound on and
// reaches the game: the menu comes up by itself with an audio context; one click on Play Game leaves the audio
// running and opens the login form (the game received that press at the game pixel clicked). Headless Chrome runs an
// AudioContext without any gesture, whatever the autoplay flag, so the suspended state before the first input is not
// observable here. Also checks that a crash report POSTed to crash-log reaches the server, and that the page shows
// the stopped panel when the game stops.
//
// Usage: node start.mjs <build dir>   (a test build: VERITY_TEST_HOOKS). Prints "START RESULT ok".
import { resolve } from 'node:path';
import { chromium } from 'playwright-core';
import { BROWSER_ARGS, findBrowser } from './lib/browser.mjs';
import { saveFrame } from './lib/session.mjs';
import { startStaticServer } from './lib/servers.mjs';

const REPO = resolve(import.meta.dirname, '..', '..');
const START_TIMEOUT_MS = 120_000;
const PLAY_GAME = [115, 340]; // the main menu's Play Game button (client/game/Sys_mouse.cpp)

async function main() {
  const root = resolve(process.argv[2] ?? '');
  const crashes = [];
  const web = await startStaticServer(root, { 'assets/': resolve(REPO, 'assets') }, {}, { crashes });
  const failures = [];
  const browser = await chromium.launch({
    executablePath: findBrowser(), headless: true, timeout: 30_000,
    args: BROWSER_ARGS.filter((arg) => !arg.startsWith('--autoplay-policy')),
  });
  try {
    const page = await browser.newPage({ viewport: { width: 800, height: 600 } });
    page.on('pageerror', (error) => failures.push(`page error: ${error.message}`));
    await page.goto(`${web.url}?prefetch=0`);
    await page.waitForSelector('#start', { state: 'hidden', timeout: START_TIMEOUT_MS });
    await page.waitForFunction(() => (window.verityPresentStats?.presented ?? 0) > 3, null,
      { timeout: START_TIMEOUT_MS });
    await page.waitForTimeout(2000); // the menu drawn, its music started
    const before = await page.evaluate(() => Module.SDL3?.audioContext?.state ?? 'none');
    console.log(`menu up with no click; audio ${before}`);
    if (before === 'none') failures.push('no audio context at the menu');
    const menu = await page.evaluate(() => window.verityPresent.frameDataURL());
    const box = await page.locator('#canvas').boundingBox();
    await page.mouse.click(box.x + ((PLAY_GAME[0] + 0.5) * box.width) / 640,
      box.y + ((PLAY_GAME[1] + 0.5) * box.height) / 480);
    await page.waitForTimeout(3000);
    const after = await page.evaluate(() => Module.SDL3?.audioContext?.state ?? 'none');
    const downs = await page.evaluate(() => (Module.verityPointerLog ?? []).filter((entry) => entry[0] === 2));
    const changed = await page.evaluate((earlier) => window.verityPresent.frameDataURL() !== earlier, menu);
    console.log(`first click: audio ${after}; game got ${downs.map((d) => `${d[1]},${d[2]}`).join(' ')}; `
      + `frame ${changed ? 'changed' : 'unchanged'}`);
    if (after !== 'running') failures.push(`audio after the first click: ${after}`);
    if (!downs.some((d) => d[1] === PLAY_GAME[0] && d[2] === PLAY_GAME[1])) {
      failures.push('the first click did not reach the game');
    }
    if (!changed) failures.push('the first click did not open the login form');
    await saveFrame(page, resolve(REPO, 'out', 'e2e', 'start-after-first-click.png'));
    // A crash report reaches the server; the stopped panel shows (the program's abort hook, called as on a trap).
    await page.evaluate(() => Module.onAbort('start.mjs: a test abort'));
    await page.waitForTimeout(500);
    const panel = await page.evaluate(() => !document.getElementById('start').hidden
      && document.getElementById('status').textContent);
    console.log(`after an abort: panel "${panel}", ${crashes.length} report(s) at the server`);
    if (!panel || !panel.includes('stopped unexpectedly')) failures.push('no stopped panel after an abort');
    if (crashes.length !== 1 || !crashes[0].includes('a test abort')) failures.push('the crash report did not arrive');
  } finally {
    await browser.close();
    web.server.close();
  }
  console.log(failures.length ? `START RESULT FAIL\n${failures.join('\n')}` : 'START RESULT ok');
  process.exitCode = failures.length ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
