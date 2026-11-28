// A browser without WebAssembly's JavaScript Promise Integration (JSPI): the page is opened in headless Chrome with
// WebAssembly.Suspending and WebAssembly.promising removed before any script runs, as in Chrome before 137, Firefox
// before 153 or Safari before 27. The run passes when the page says the browser can't run the game and names the
// browsers that can, nothing downloads (no game data, no program), and no script fails. Then the same page with JSPI
// starts loading as usual (the message is a feature test, not a check of the browser's name).
// docs/client/ADAPTATIONS.md "A browser that can't run the game".
//
// Usage: node unsupported.mjs <build dir>   (the page without JSPI: out/e2e/unsupported.png)
import { mkdirSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { launchHeadless } from './lib/browser.mjs';
import { startStaticServer } from './lib/servers.mjs';

const OUT = join(resolve(dirname(fileURLToPath(import.meta.url)), '..', '..'), 'out', 'e2e');
const FIRST_LOAD_MS = 5000;

async function open(browser, url, withoutJspi) {
  const page = await browser.newPage();
  if (withoutJspi) {
    await page.addInitScript(() => {
      delete WebAssembly.Suspending;
      delete WebAssembly.promising;
    });
  }
  const errors = [];
  const requests = [];
  page.on('pageerror', (error) => errors.push(error.message));
  page.on('request', (request) => requests.push(new URL(request.url()).pathname));
  await page.goto(url);
  await page.waitForTimeout(FIRST_LOAD_MS);
  if (withoutJspi) {
    mkdirSync(OUT, { recursive: true });
    await page.screenshot({ path: join(OUT, 'unsupported.png') });
  }
  const shown = await page.evaluate(() => ({
    text: document.getElementById('status').textContent,
    visible: !document.getElementById('start').hidden,
    unsupported: document.getElementById('start').classList.contains('unsupported'),
  }));
  await page.close();
  return { shown, errors, requests };
}

async function main() {
  const root = process.argv[2];
  if (!root || root.startsWith('--')) throw new Error('usage: node unsupported.mjs <build dir>');
  const web = await startStaticServer(root);
  const browser = await launchHeadless();
  const failures = [];
  try {
    const without = await open(browser, web.url, true);
    console.log(`without JSPI: ${JSON.stringify(without.shown)}`);
    console.log(`  requests: ${without.requests.join(' ')}`);
    if (!without.shown.visible || !without.shown.unsupported) failures.push('the message panel is not shown');
    if (!without.shown.text.includes("This browser can't run the game yet")) failures.push('no message');
    if (!['Chrome', 'Edge', 'Firefox'].every((name) => without.shown.text.includes(name))) {
      failures.push('the browsers that run the game are not all named');
    }
    const fetched = without.requests.filter((path) => path.startsWith('/assets/') || path.endsWith('.wasm')
      || path.endsWith('verity_client.js'));
    if (fetched.length) failures.push(`it downloaded ${fetched.join(', ')}`);
    if (without.errors.length) failures.push(`script errors: ${without.errors.join('; ')}`);

    const withJspi = await open(browser, web.url, false);
    console.log(`with JSPI: ${JSON.stringify(withJspi.shown)}`);
    if (withJspi.shown.unsupported) failures.push('a browser with JSPI was refused');
    if (!withJspi.requests.some((path) => path.endsWith('verity_client.js'))) failures.push('with JSPI nothing loads');
  } finally {
    await browser.close();
    web.server.close();
  }
  console.log(failures.length ? `UNSUPPORTED RESULT FAIL: ${failures.join('; ')}` : 'UNSUPPORTED RESULT ok');
  process.exitCode = failures.length ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
