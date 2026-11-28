// Runs the toolchain probe (client/probe/hello.cpp built with Emscripten) in headless Chrome and checks every
// "PROBE <name> ok" line. Usage: node probe.mjs <dir holding probe.html/js/wasm>
import { launchHeadless } from './lib/browser.mjs';
import { startEchoServer, startStaticServer } from './lib/servers.mjs';

const REQUIRED = ['sdl_init', 'jspi_sleep', 'exceptions', 'sdl_colorkey_blit', 'sdl_window', 'websocket'];
const TIMEOUT_MS = 60_000;

async function main() {
  const root = process.argv[2];
  if (!root) throw new Error('usage: node probe.mjs <build dir>');
  const web = await startStaticServer(root);
  const echo = await startEchoServer();
  console.log(`static ${web.url} pid ${process.pid}; echo ${echo.url}`);
  const browser = await launchHeadless();
  const results = new Map();
  let done;
  const finished = new Promise((resolvePromise) => {
    done = resolvePromise;
  });
  try {
    const page = await browser.newPage();
    page.on('console', (message) => {
      const text = message.text();
      console.log(`[page] ${text}`);
      const match = /^PROBE (\S+)(?: (ok|FAIL))?/.exec(text);
      if (!match) return;
      if (match[1] === 'done') done();
      else results.set(match[1], match[2] === 'ok');
    });
    page.on('pageerror', (error) => {
      console.log(`[pageerror] ${error.message}`);
      done();
    });
    await page.goto(`${web.url}probe.html?ws=${encodeURIComponent(echo.url)}`);
    const timer = setTimeout(done, TIMEOUT_MS);
    await finished;
    clearTimeout(timer);
  } finally {
    await browser.close();
    web.server.close();
    echo.server.close();
  }
  const failed = REQUIRED.filter((name) => results.get(name) !== true);
  console.log(failed.length === 0 ? 'PROBE RESULT ok' : `PROBE RESULT FAIL: ${failed.join(', ')}`);
  process.exitCode = failed.length === 0 ? 0 : 1;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
