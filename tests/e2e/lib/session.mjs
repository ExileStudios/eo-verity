// One client session: serve the build (and assets/) on a loopback port the OS assigns, open it in headless Chrome,
// wait for the game to start, play the steps, save canvas screenshots in outDir. Used by client.mjs and stress.mjs.
//
// Steps: click:x,y (game coordinates: the 640 x 480 frame's pixels, wherever and however large the page shows it)
//        | rclick:x,y (the pointer rests there for HOVER_MS, then a right click: the player menu wants the name shown)
//        | npc:id[@right] (a click, or a right click, on that npc, wherever it stands; test builds)
//        | ingame (waits up to INGAME_WAIT_MS for the own figure on the map; test builds)
//        | packet:dir FAMILY ACTION[@SECONDS] (waits up to PACKET_WAIT_MS, or SECONDS, until the tap has seen
//          that packet since the last action step, e.g. packet:in OP_PAPERDOLL; the action may be left out; fails
//          the run when it does not come. Each packet: step takes one arrival, so the same packet twice in a row
//          waits for two)
//        | quiet:dir[ FAMILY[ ACTION]][@SECONDS] (waits SECONDS, 3 by default, and fails the run if a packet went
//          that way since the last action step: any but the connection's keep-alive (OP_SECURITY), or one of that
//          family and action; e.g. quiet:out OP_CAPTCHA, a client-only captcha sends none)
//        | playermenu:n (a right click on the other player in view, then option n of the menu it opens: 0 paperdoll,
//          1 book, 2 join, 3 invite, 4 trade, 5 private message, 6 friend, 7 ignore; test builds)
//        | attack:id[,id...][@drop] (walks beside the nearest npc of those ids and swings with Ctrl until one dies,
//          with @drop until one dies and leaves a drop; up to ATTACK_WAIT_MS; test builds, lib/hunt.mjs)
//        | hover:x,y | hover:player (the pointer rests there, or on the other player's tile; test builds)
//        | pickup (a click on the tile of the last attack:'s drop, which picks it up)
//        | dblclick:x,y | drag:x1,y1,x2,y2 | type:text | key:Name[@hold ms] (Playwright key name; a chord as
//          Alt+Digit1 or Control+KeyV: the modifiers down first, the key held while they are)
//        | paste:text (puts text on the browser's clipboard, then a real Ctrl+V from the keyboard, held across polls)
//        | paste-refused:text (the same, with the page's clipboard permission taken back before the Ctrl+V)
//        | wait:ms | shot:name (the game's own 640 x 480 frame, as it drew it) | pageshot:name (the whole page: the
//          game as shown, and the page around it, as mobile.mjs's)
//        | look:name@x,y,w,h (keeps that rectangle of the game's frame under the name; test builds)
//        | differs:name[@pixels] (fails unless at least 1, or that many, pixels of the named rectangle changed since
//          it was kept; then keeps it as it is now) | same:name (fails if any pixel of it changed)
//        | log:text (waits until the server printed a line containing text) | eval:js (prints the page's value)
//        | mark:name (logs the bytes the page downloaded, its requests, the asset store's fetches and the longest
//          gap between two presented frames since the last mark; all marks go to NAME-marks.json)
//        | call:name (runs the driver's hook of that name, e.g. client.mjs's server-stop)
//        | press:selector (a real pointer click on the page's element, outside the game: a Playwright selector, e.g.
//          [aria-label="Window menu"]; waits up to PRESS_WAIT_MS for it to show)
import { existsSync, readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { BROWSER_ARGS, browserEngine, browserType, launchHeadless, launchOptions } from './browser.mjs';
import { keySchedule, playKeys, typeSchedule } from './keys.mjs';
import { huntNpc } from './hunt.mjs';
import { tapPackets } from './packets.mjs';
import { LOOPBACK, startStaticServer } from './servers.mjs';
import { tilePixel } from './tiles.mjs';

const START_TIMEOUT_MS = 300_000;

// The game's frame exactly as the game drew it (640 x 480, from its bytes), whatever the page's scale mode shows. A
// build without test hooks (the play build) has no way to hand it out: then the picture as shown on the page.
export async function saveFrame(page, path) {
  const data = await page.evaluate(() => window.verityPresent?.frameDataURL?.() ?? null);
  if (data === null) {
    await page.locator('#stage').screenshot({ path });
    return;
  }
  writeFileSync(path, Buffer.from(data.slice(data.indexOf(',') + 1), 'base64'));
}

// A game pixel's centre as a position on the canvas element (CSS pixels): the page may show the game at any size.
export async function gamePosition(canvas, x, y) {
  const box = await canvas.boundingBox();
  return { x: ((x + 0.5) * box.width) / 640, y: ((y + 0.5) * box.height) / 480 };
}
const LOG_TIMEOUT_MS = 60_000;
const NPC_WAIT_MS = 15_000;
// ingame: how long the map and data downloads may take before the player's own figure is on the map.
const INGAME_WAIT_MS = 60_000;
const HOVER_MS = 300;

// The pixels of a rectangle of the game's latest frame (test builds: window.verityPresent.frame, 640 x 480 RGBA), one
// number each.
async function framePixels(page, [x, y, w, h]) {
  const pixels = await page.evaluate(([left, top, width, height]) => {
    const frame = window.verityPresent?.frame?.();
    if (!frame) return null;
    const out = [];
    for (let row = top; row < top + height; row += 1) {
      for (let col = left; col < left + width; col += 1) {
        const at = (row * 640 + col) * 4;
        out.push((frame[at] << 16) | (frame[at + 1] << 8) | frame[at + 2]);
      }
    }
    return out;
  }, [x, y, w, h]);
  if (!pixels) throw new Error('look: the build has no frame hook (a test build is needed)');
  return pixels;
}
const PACKET_WAIT_MS = 10_000;
// attack: how long a fight may take, walking after the npc included.
const ATTACK_WAIT_MS = 120_000;
// The steps that act on the game. A packet: step counts only the packets seen since the last of these, so the same
// packet asserted twice in a flow proves two arrivals.
const ACTION_STEPS = new Set([
  'click', 'rclick', 'playermenu', 'npc', 'drag', 'dblclick', 'type', 'key', 'paste', 'paste-refused', 'eval', 'call',
  'attack', 'pickup', 'press',
]);
// press: how long the page's element may take to show (the window menu comes with the game's first draw).
const PRESS_WAIT_MS = 30_000;

// Waits up to NPC_WAIT_MS for one of the figures `pick` finds in the page's world (test builds: Module.verityWorld,
// client/test_hooks/TestWorld.cpp) to stand still; the nearest to the view's centre. Returns the world with it as
// `near`.
async function standing(page, pick, what) {
  let world = null;
  for (const started = Date.now(); Date.now() - started < NPC_WAIT_MS; await page.waitForTimeout(250)) {
    world = await page.evaluate(() => window.Module && Module.verityWorld);
    const near = (world ? pick(world) : []).filter((figure) => !figure.walking)
      .sort((a, b) => Math.hypot(a.x - world.x, a.y - world.y) - Math.hypot(b.x - world.x, b.y - world.y))[0];
    if (near) return { ...world, near };
  }
  throw new Error(`${what}: none standing in view (${JSON.stringify(world)})`);
}
// A figure's middle above its tile's (the player menu's hit box runs 58 pixels up from the tile).
const FIGURE_ABOVE_TILE = 25;

// The pointer to (x, y), a rest there (the game shows the name under it on a later tick), then a right click.
async function rightClick(page, canvas, x, y) {
  const at = await gamePosition(canvas, x, y);
  const box = await canvas.boundingBox();
  await page.mouse.move(box.x + at.x, box.y + at.y);
  await page.waitForTimeout(HOVER_MS);
  await page.mouse.down({ button: 'right' });
  await page.mouse.up({ button: 'right' });
}

// Network profiles for `throttle` (Chrome DevTools' presets): latency in ms, throughput in bytes per second.
export const THROTTLE = {
  slow3g: { latency: 400, downloadThroughput: (400 * 1024) / 8, uploadThroughput: (400 * 1024) / 8 },
  fast3g: { latency: 150, downloadThroughput: (1.6 * 1024 * 1024) / 8, uploadThroughput: (750 * 1024) / 8 },
  dsl: { latency: 20, downloadThroughput: (8 * 1024 * 1024) / 8, uploadThroughput: (1024 * 1024) / 8 },
  // A typical home connection: 20 Mbit/s down, 5 up, 20 ms.
  home: { latency: 20, downloadThroughput: (20 * 1024 * 1024) / 8, uploadThroughput: (5 * 1024 * 1024) / 8 },
};

// Typing speeds. human: each key held and released over several 12 ms ticks, as a person types. burst: as fast as
// the original still reads every key (held 3 ticks, released 2), the floor a fast typist or a paste-like burst hits.
// stalled: human speed, and just before each key-up the page's thread is busy for 600 ms (50 ticks, past the 40-tick
// key repeat), so the key-up reaches the program only after the stall, stamped with its own time.
export const TYPING = {
  human: { holdMs: 120, gapMs: 120 },
  burst: { holdMs: 36, gapMs: 24 },
  // Faster than a frame: each key pressed and released within one display refresh (and within one 12 ms tick).
  fast: { holdMs: 6, gapMs: 6 },
  stalled: { holdMs: 120, gapMs: 120, stallMs: 600 },
  // A practised typist (keys.mjs rolloverSchedule): a key every 60 ms, each held 90 ms, so the next is down before
  // the last is up; Shift held through a run of capitals. Each key is the one typing key down for 30 ms.
  rollover: { holdMs: 90, stepMs: 60, gapMs: 120 },
  // The same typist on a machine under heavy load: the key events reach the page in bursts every 200 ms, each stamped
  // with its own time, while the program runs its ticks on (keys.mjs typeSchedule, batchMs).
  late: { holdMs: 90, stepMs: 60, gapMs: 120, batchMs: 200 },
  // Human speed on a machine whose input lags further: the key events reach the page in bursts every 500 ms, so a
  // key's release arrives up to 500 ms after it happened, past the game's key repeat (480 ms in 0.0.28, 444 ms in
  // 0.3.29K), while the page runs on. In a text box the loop holds its ticks back for it (TypingHold.h).
  lag500: { holdMs: 90, gapMs: 120, batchMs: 500 },
};

/** Reads step files (one step per line; a line whose first non-blank character is '#' is a comment, so a step may type
 * '#') and inline steps ("a;b;c"). */
export function readSteps(files = [], inline = '') {
  return files
    .flatMap((file) => readFileSync(resolve(file), 'utf8').split(/\r?\n/))
    .concat(inline.split(';'))
    .map((step) => step.trim())
    .filter((step) => step && !step.startsWith('#'));
}

// Chrome holds a profile with its lock files until its last process has gone, a little after a session ends; a second
// browser on the profile before that times out at launch.
const PROFILE_LOCKS = ['SingletonLock', 'lockfile'];
const PROFILE_FREE_WAIT_MS = 30_000;

/** Waits until no browser holds the persistent profile `profile` (a --profile's next visit). */
export async function profileFree(profile) {
  const until = Date.now() + PROFILE_FREE_WAIT_MS;
  while (PROFILE_LOCKS.some((name) => existsSync(join(profile, name)))) {
    if (Date.now() > until) throw new Error(`the browser profile ${profile} is still in use`);
    await new Promise((done) => setTimeout(done, 500));
  }
}

/** The assets folder the page is served: the repository's assets/, or VERITY_ASSETS (e.g. one the release's asset
 * step made, verity-release's tools package). A 0.3.29K build's (clientVersion) is assets-0.3.29k/ unless
 * VERITY_ASSETS names one. */
export function assetsFolder(repo, version = '0.0.28') {
  return process.env.VERITY_ASSETS || join(repo, version === '0.3.29k' ? 'assets-0.3.29k' : 'assets');
}

/** The client a page folder runs: its verity-site.json's client.version (0.0.28 when absent; the loader's rule). */
export function clientVersion(root, overrides = {}) {
  try {
    const text = overrides['verity-site.json'] ?? readFileSync(join(root, 'verity-site.json'), 'utf8');
    return JSON.parse(text.toString()).client?.version === '0.3.29k' ? '0.3.29k' : '0.0.28';
  } catch {
    return '0.0.28';
  }
}

/** The page's path to its assets folder: assets/ for 0.0.28, assets-0.3.29k/ for 0.3.29K (verity-loader.js). */
export function assetsPath(version) {
  return version === '0.3.29k' ? 'assets-0.3.29k/' : 'assets/';
}

/** The files a page folder (client/web) puts over a build's, as startStaticServer's overrides: a page change checked
 * against an earlier build, no rebuild. verity-controls.js and verity-present.js whole, and the build's index.html
 * with its style from the touch controls' comment to the end of the style element taken from the folder's (the rest
 * of the build's page stays its own), served for the folder's root too. None without a page folder. */
export function pageOverrides(build, page) {
  if (!page) return {};
  const block = (text) => {
    const from = text.indexOf('  /* The touch controls');
    const to = text.indexOf('</style>');
    if (from < 0 || to < from) throw new Error('index.html: no touch controls style block');
    return [from, to];
  };
  const built = readFileSync(join(build, 'index.html'), 'utf8');
  const mine = readFileSync(join(page, 'index.html'), 'utf8');
  const [builtFrom, builtTo] = block(built);
  const [mineFrom, mineTo] = block(mine);
  const index = Buffer.from(built.slice(0, builtFrom) + mine.slice(mineFrom, mineTo) + built.slice(builtTo));
  return {
    'verity-controls.js': readFileSync(join(page, 'verity-controls.js')),
    'verity-present.js': readFileSync(join(page, 'verity-present.js')),
    'index.html': index,
    '': index,
  };
}

/** The shipped setup.ini with only its Host= and Port= values changed; every other byte stays the original's.
 * `version`: the client whose setup.ini it is (clientVersion; 0.3.29K's has its own lines). */
export function setupIniFor(repo, port, host = LOOPBACK, version = '0.0.28') {
  const shipped = readFileSync(join(assetsFolder(repo, version), 'config', 'setup.ini'), 'latin1');
  const text = shipped.replace(/^Host=[^\r\n]*/m, `Host=${host}`).replace(/^Port=[^\r\n]*/m, `Port=${port}`);
  return Buffer.from(text, 'latin1');
}

/**
 * Runs one session. `profileDir`: a persistent browser profile (warm caches across sessions); without it every
 * session gets a fresh, empty profile (cold: the wasm is downloaded and compiled again). `serverLog`: the game
 * server's log lines, for log: steps. `web`: a static server to use (kept open) instead of a new one per session.
 * The game's packets each way are written to outDir/NAME-packets.json (lib/packets.mjs).
 * `query`: appended to the page's URL (e.g. "prefetch=0"). `throttle`: a THROTTLE profile name for the page's
 * network, or the conditions themselves ({ latency, downloadThroughput, uploadThroughput }; -1: no limit).
 * `serviceWorkers`: 'allow' lets the page register its service worker; blocked by default, so a warm profile never
 * runs a kept copy of an older build. `webPort`: serve the page on this port (proved free by the caller).
 * `cpuThrottle`: Chrome's CPU throttling rate for the page's main thread (4 or 6: a slow phone), from the start.
 * `endsAtStart`: the game is expected to end before its first screen (a start-up error); the page's closed panel
 * then ends the start wait instead of failing it, and the steps run on the closed page.
 * `tls`: { key, cert } (PEM): the page is served over https with it, and the browser takes it (and any certificate,
 * the game server's wss:// listener's too). `hostMap`: a host name the browser resolves to 127.0.0.1 and the page is
 * opened by, as an operator's site has its own (no lookup leaves the machine). `deviceScaleFactor`: the page's
 * devicePixelRatio (a screen at 125% or 150%, or a browser zoom), 1 by default.
 * Returns { errors, mainExit, packets, marks, consoleErrors } (consoleErrors: the page's console.error texts).
 */
export async function runSession({ repo, root, outDir, name, steps, overrides = {}, waitMs = 15000,
  typing = TYPING.human, profileDir = null, serverLog = null, web: shared = null, log = console.log, query = '',
  throttle = null, serviceWorkers = 'block', webPort = 0, hooks = {}, cpuThrottle = 1,
  viewport = { width: 800, height: 600 }, endsAtStart = false, tls = null, hostMap = null, answer = null,
  deviceScaleFactor = 1 }) {
  const errors = [];
  const consoleErrors = [];
  let mainExit = null;
  let web = shared;
  let browser = null;
  let context = null;
  let packets = null;
  let page = null;
  const network = { bytes: 0, requests: 0, list: [] };
  const marks = [];
  let lastMark = { bytes: 0, requests: 0, at: 0 };
  try {
    // A kept port keeps the page's origin, and with it the browser's caches (a second visit), so it also lets the
    // browser cache what the server sends, as a real host does.
    if (!web) {
      // A 0.3.29K page reads assets-0.3.29k/: the callers' assets/ overrides are its.
      const version = clientVersion(root, overrides);
      const served = Object.fromEntries(Object.entries(overrides).map(([path, body]) =>
        [path.startsWith('assets/') ? assetsPath(version) + path.slice('assets/'.length) : path, body]));
      web = await startStaticServer(root, { [assetsPath(version)]: assetsFolder(repo, version) }, served,
        { port: webPort, cache: webPort !== 0, tls, urlHost: hostMap });
    }
    log(`static ${web.url} (pid ${process.pid})`);
    // An operator's site (tests/e2e/operator.mjs): the browser resolves the mapped name to this machine only, and
    // takes the harness's self-signed certificate for the page and the game server's wss:// listener.
    const firefox = browserEngine() === 'firefox';
    if (firefox && (hostMap || throttle || cpuThrottle > 1)) {
      throw new Error('--host-map, --throttle and --cpu-throttle need Chrome (VERITY_BROWSER_ENGINE=chromium)');
    }
    const args = [...BROWSER_ARGS];
    if (hostMap) args.push(`--host-resolver-rules=MAP ${hostMap} ${LOOPBACK}`);
    if (tls) args.push('--ignore-certificate-errors');
    const ignoreHTTPSErrors = tls !== null;
    if (profileDir) {
      context = await browserType().launchPersistentContext(profileDir, {
        ...launchOptions(args),
        viewport,
        deviceScaleFactor,
        serviceWorkers,
        ignoreHTTPSErrors,
      });
      page = await context.newPage();
    } else {
      browser = await launchHeadless(args);
      page = await browser.newPage({ viewport, deviceScaleFactor, serviceWorkers, ignoreHTTPSErrors });
    }
    log(`browser ${browserEngine()} ${context ? context.browser()?.version() ?? '' : browser.version()}`
      + (firefox && process.env.VERITY_FIREFOX_PREFS ? ` prefs ${process.env.VERITY_FIREFOX_PREFS}` : ''));
    // What the page downloads (encoded bytes: what crossed the network), and the throttle. Firefox has no DevTools
    // protocol: there each finished request counts its body and headers as Playwright reports them.
    let cdp = null;
    if (firefox) {
      page.on('requestfinished', async (request) => {
        const sizes = await request.sizes().catch(() => null);
        const bytes = sizes ? sizes.responseBodySize + sizes.responseHeadersSize : 0;
        network.bytes += bytes;
        network.requests += 1;
        network.list.push({ url: request.url(), bytes, after: network.bytes });
      });
    } else {
      cdp = await page.context().newCDPSession(page);
      await cdp.send('Network.enable');
      // Each request: its URL, encoded bytes and times (seconds on the browser's clock), for the marks file.
      const sent = new Map();
      cdp.on('Network.requestWillBeSent', (event) => {
        sent.set(event.requestId, { url: event.request.url, start: event.timestamp });
      });
      cdp.on('Network.loadingFinished', (event) => {
        network.bytes += event.encodedDataLength;
        network.requests += 1;
        const request = sent.get(event.requestId);
        if (request) {
          network.list.push({ ...request, end: event.timestamp, bytes: event.encodedDataLength,
            after: network.bytes });
        }
      });
    }
    if (throttle) {
      const conditions = typeof throttle === 'string' ? THROTTLE[throttle] : throttle;
      if (!conditions) throw new Error(`unknown throttle ${throttle}`);
      await cdp.send('Network.emulateNetworkConditions', { offline: false, ...conditions });
      log(`throttle ${JSON.stringify(throttle)}`);
    }
    if (cpuThrottle > 1) {
      await cdp.send('Emulation.setCPUThrottlingRate', { rate: cpuThrottle });
      log(`cpu throttle x${cpuThrottle}`);
    }
    packets = tapPackets(page);
    let failed;
    const pageFailed = new Promise((resolvePromise) => {
      failed = resolvePromise;
    });
    page.on('console', (message) => {
      const text = message.text();
      log(`[page] ${text}`);
      if (message.type() === 'error') consoleErrors.push(text);
      const exit = /^verity: exit (-?\d+)/.exec(text);
      if (exit) mainExit = Number(exit[1]);
      // A box with more than one button (MessageDlg, Host::AskMessage) is the page's own dialog: `answer` presses the
      // button with that caption, as a player would.
      if (answer && text.startsWith('[message] ')) {
        page.locator('dialog.verity-message button', { hasText: answer }).first().click({ timeout: 10000 })
          .then(() => log(`[message answered] ${answer}`))
          .catch((error) => log(`[message not answered] ${error.message}`));
      }
      // A sanitizer build's report (verity-clientdev build --sanitize) fails the session: ASan prints and aborts the
      // program, which the page does not see as an error.
      if (/ERROR: AddressSanitizer|runtime error: /.test(text)) {
        errors.push(text);
        failed();
      }
    });
    page.on('pageerror', (error) => {
      // The stack the first time each message is seen.
      log(`[pageerror] ${errors.includes(error.message) ? error.message : error.stack ?? error.message}`);
      errors.push(error.message);
      failed();
    });
    // A modal message box (Host::ShowMessage) is the page's alert: logged, then closed with its OK.
    page.on('dialog', async (dialog) => {
      log(`[dialog] ${dialog.message()}`);
      await dialog.accept();
    });
    // The whole call stack of a page error, not V8's default ten frames.
    // And a timing trace, written to NAME-trace.json: each key event's lateness (when the page handled it minus its
    // timeStamp) and every task that held the page's thread over 50 ms.
    await page.addInitScript(() => {
      Error.stackTraceLimit = 200;
      // Each presented frame's time: SDL's emscripten window surface draws with putImageData.
      const frames = [];
      window.verityFrames = frames;
      const putImageData = CanvasRenderingContext2D.prototype.putImageData;
      CanvasRenderingContext2D.prototype.putImageData = function (...args) {
        if (frames.length > 200000) frames.splice(0, 100000);
        frames.push(performance.now());
        return putImageData.apply(this, args);
      };
      const trace = { keys: [], long: [] };
      window.verityTrace = trace;
      for (const type of ['keydown', 'keyup']) {
        window.addEventListener(type, (event) => {
          const now = performance.now();
          const stamp = Math.round(event.timeStamp);
          trace.keys.push({ type, code: event.code, stamp, late: Math.round(now - event.timeStamp) });
        }, true);
      }
      try {
        new PerformanceObserver((list) => {
          for (const entry of list.getEntries()) {
            trace.long.push({ start: Math.round(entry.startTime), ms: Math.round(entry.duration) });
          }
        }).observe({ type: 'longtask', buffered: true });
      } catch {
        // No long-task timing in this browser: the key lateness still shows a held thread.
      }
    });
    await page.goto(query ? `${web.url}?${query}` : web.url);
    await Promise.race([
      page.waitForSelector('#start', { state: 'hidden', timeout: START_TIMEOUT_MS }),
      pageFailed.then(() => {
        throw new Error('page error before the client started');
      }),
      page
        .waitForFunction(() => document.getElementById('status').textContent.startsWith('Could not start'), null, {
          timeout: START_TIMEOUT_MS,
        })
        .then(async () => {
          throw new Error(await page.textContent('#status'));
        }),
      ...(endsAtStart ? [page.waitForSelector('#start.stopped', { timeout: START_TIMEOUT_MS })] : []),
    ]);
    log(endsAtStart ? `ended: ${await page.textContent('#status')}` : 'started');
    await page.waitForTimeout(waitMs);
    const canvas = page.locator('#canvas');
    await saveFrame(page, join(outDir, `${name}.png`));
    let countsAtAction = {};
    let lastKill = null;
    const looks = new Map(); // look:'s rectangles, by name: { box, pixels }
    for (const step of steps) {
      // A step without a value (ingame) is its kind alone.
      const at = step.includes(':') ? step.indexOf(':') : step.length;
      const kind = step.slice(0, at);
      if (ACTION_STEPS.has(kind)) countsAtAction = { ...packets.counts() };
      // ${env:NAME} takes a value from the environment (a password), so it is in no flow file and no log line.
      const value = step.slice(at + 1).replace(/\$\{env:(\w+)\}/g, (_, key) => {
        if (process.env[key] === undefined) throw new Error(`${step}: ${key} is not set`);
        return process.env[key];
      });
      if (kind === 'click') {
        const [x, y] = value.split(',').map(Number);
        await canvas.click({ position: await gamePosition(canvas, x, y) });
      } else if (kind === 'rclick') {
        const [x, y] = value.split(',').map(Number);
        await rightClick(page, canvas, x, y);
      } else if (kind === 'packet') {
        const [wanted, seconds] = value.split('@');
        const waitMs = seconds ? Number(seconds) * 1000 : PACKET_WAIT_MS;
        const started = Date.now();
        const arrived = () =>
          Object.entries(packets.counts()).find(
            ([key, count]) => (key === wanted || key.startsWith(`${wanted} `)) && count > (countsAtAction[key] ?? 0),
          );
        while (!arrived() && Date.now() - started < waitMs) await page.waitForTimeout(100);
        const found = arrived();
        if (!found) throw new Error(`packet:${value}: not seen in ${waitMs} ms since the last action`);
        countsAtAction[found[0]] = (countsAtAction[found[0]] ?? 0) + 1;
      } else if (kind === 'quiet') {
        const [which, seconds] = value.split('@');
        const direction = which.split(' ')[0];
        await page.waitForTimeout((seconds ? Number(seconds) : 3) * 1000);
        const matches = (key) => (which === direction
          ? key.startsWith(`${direction} `) && !key.startsWith(`${direction} OP_SECURITY`)
          : key === which || key.startsWith(`${which} `));
        const sent = Object.entries(packets.counts()).filter(([key, count]) => matches(key)
          && count > (countsAtAction[key] ?? 0));
        if (sent.length) {
          throw new Error(`quiet:${value}: ${sent.map(([key]) => key).join(', ')} since the last action`);
        }
      } else if (kind === 'playermenu') {
        const world = await standing(page, (w) => w.players.filter((player) => !player.own), 'another player');
        const [x, y] = tilePixel(world.near.x - world.x, world.near.y - world.y);
        await rightClick(page, canvas, x, y - FIGURE_ABOVE_TILE);
        await page.waitForTimeout(HOVER_MS);
        // GameController::OpenPlayerMenu puts the menu 20 right of and 20 above the figure's box (2 left of and 56
        // above its tile's middle); the options are 15-pixel rows from 17 below its top (Ctrl_game.cpp).
        const option = Number(value);
        const at = await gamePosition(canvas, x + 68, y - 76 + 17 + 15 * option + 7);
        const box = await canvas.boundingBox();
        await page.mouse.move(box.x + at.x, box.y + at.y);
        await page.waitForTimeout(HOVER_MS);
        await page.mouse.down();
        await page.mouse.up();
      } else if (kind === 'hover') {
        // hover:x,y: the pointer rests there (the game takes the tile under it on its next tick, so a click on a
        // tile comes after a hover on it). hover:player: on the tile of the other player in view (test builds).
        let [x, y] = value.split(',').map(Number);
        if (value === 'player') {
          const world = await standing(page, (w) => w.players.filter((player) => !player.own), 'another player');
          [x, y] = tilePixel(world.near.x - world.x, world.near.y - world.y);
        }
        const at = await gamePosition(canvas, x, y);
        const box = await canvas.boundingBox();
        await page.mouse.move(box.x + at.x, box.y + at.y);
        await page.waitForTimeout(HOVER_MS);
      } else if (kind === 'ingame') {
        // The player's own figure on the map (test builds: Module.verityWorld): the game screen is up, whatever the
        // downloads took on a busy machine.
        const started = Date.now();
        const inGame = () => page.evaluate(() => !!(window.Module && Module.verityWorld &&
          Module.verityWorld.players.some((player) => player.own)));
        while (!(await inGame()) && Date.now() - started < INGAME_WAIT_MS) await page.waitForTimeout(250);
        if (!(await inGame())) throw new Error(`ingame: not on the map in ${INGAME_WAIT_MS} ms`);
      } else if (kind === 'attack') {
        const [idsText, option] = value.split('@');
        const ids = new Set(idsText.split(',').map(Number));
        const click = async (x, y) => canvas.click({ position: await gamePosition(canvas, x, y) });
        lastKill = await huntNpc(page, { packets, ids, wantDrop: option === 'drop', timeoutMs: ATTACK_WAIT_MS, click });
        const drop = lastKill.dropId ? `item ${lastKill.item} x${lastKill.amount}` : 'none';
        log(`attack: npc ${lastKill.npc} died, ${lastKill.damage} damage, drop ${drop}`);
      } else if (kind === 'pickup') {
        if (!lastKill?.dropId) throw new Error('pickup: the last attack: left no drop');
        const world = await page.evaluate(() => window.Module && Module.verityWorld);
        const [x, y] = tilePixel(lastKill.x - world.x, lastKill.y - world.y);
        log(`pickup: drop at ${lastKill.x},${lastKill.y}, she at ${world.x},${world.y}, click ${x},${y}`);
        const at = await gamePosition(canvas, x, y);
        const box = await canvas.boundingBox();
        await page.mouse.move(box.x + at.x, box.y + at.y);
        await page.waitForTimeout(HOVER_MS);
        await page.mouse.down();
        await page.mouse.up();
      } else if (kind === 'npc') {
        // The npc of that id nearest the view's centre, wherever it has walked (test builds: Module.verityWorld,
        // client/test_hooks/TestWorld.cpp): a click on its tile, or a right click on its figure.
        // Waits up to NPC_WAIT_MS for it to be in view (its map's npc list arrives after the map) and standing.
        const [idText, button] = value.split('@');
        const id = Number(idText);
        // One with another figure on the tile in front of it (one down the screen: x and y one more) would lose the
        // click to that figure: passed over until it is clear. The player's own figure does not: the service flows
        // stand her there and open the npc.
        const others = (w) => [...w.npcs, ...w.players.filter((player) => !player.own)];
        const clear = (w, npc) => !others(w).some((other) => other.x === npc.x + 1 && other.y === npc.y + 1);
        const world = await standing(page, (w) => w.npcs.filter((npc) => npc.id === id && clear(w, npc)), `npc:${id}`);
        const near = world.near;
        const [x, y] = tilePixel(near.x - world.x, near.y - world.y);
        if (button === 'right') await rightClick(page, canvas, x, y - FIGURE_ABOVE_TILE);
        else await canvas.click({ position: await gamePosition(canvas, x, y) });
      } else if (kind === 'drag') {
        // Press at the first point, move to the second in steps across a few of the game's polls, let go there.
        const [x1, y1, x2, y2] = value.split(',').map(Number);
        const box = await canvas.boundingBox();
        const from = await gamePosition(canvas, x1, y1);
        const to = await gamePosition(canvas, x2, y2);
        await page.mouse.move(box.x + from.x, box.y + from.y);
        await page.mouse.down();
        await page.waitForTimeout(150);
        await page.mouse.move(box.x + to.x, box.y + to.y, { steps: 10 });
        await page.waitForTimeout(150);
        await page.mouse.up();
      } else if (kind === 'dblclick') {
        // Two clicks a few milliseconds apart: the inventory, spell and skill grids use an item on a second click
        // within 3 of their ticks.
        const [x, y] = value.split(',').map(Number);
        await canvas.dblclick({ position: await gamePosition(canvas, x, y) });
      } else if (kind === 'type') {
        // One key at a time, each held across a poll and let go before the next (the original types a held key
        // once, repeats it only after a delay, and types nothing while two keys are down). The page plays the
        // sequence on its own timers (lib/keys.mjs), so the holds are the intended ones whatever the harness's load.
        await playKeys(page, typeSchedule(value, typing));
        await page.waitForTimeout(typing.gapMs);
      } else if (kind === 'key') {
        // Held across a few game ticks: the original polls the keyboard state (DirectInput) on its timer. key:Name@ms
        // holds it that long (walking).
        const [key, hold] = value.split('@');
        await playKeys(page, keySchedule(key, hold ? Number(hold) : typing.holdMs));
        await page.waitForTimeout(typing.gapMs);
      } else if (kind === 'paste' || kind === 'paste-refused') {
        // Trusted key events from the browser's own keyboard (the page's paste bridge acts only on those). The text
        // goes on the clipboard with the page's origin allowed to write it; paste: also lets the page read it, and
        // paste-refused: takes every permission back first, so the page's read is refused (or never answered).
        // Both keys stay down across polls, as a person's Ctrl+V does.
        const origin = new URL(web.url).origin;
        await page.context().grantPermissions(['clipboard-read', 'clipboard-write'], { origin });
        await page.evaluate((text) => navigator.clipboard.writeText(text), value);
        if (kind === 'paste-refused') await page.context().clearPermissions();
        await page.keyboard.down('Control');
        await page.keyboard.down('KeyV');
        await page.waitForTimeout(typing.holdMs);
        await page.keyboard.up('KeyV');
        await page.keyboard.up('Control');
        await page.waitForTimeout(typing.gapMs);
      } else if (kind === 'wait') {
        await page.waitForTimeout(Number(value));
      } else if (kind === 'shot') {
        await saveFrame(page, join(outDir, `${name}-${value}.png`));
      } else if (kind === 'pageshot') {
        await page.screenshot({ path: join(outDir, `${name}-page-${value}.png`) });
      } else if (kind === 'look') {
        const [label, rect] = value.split('@');
        const box = rect.split(',').map(Number);
        looks.set(label, { box, pixels: await framePixels(page, box) });
      } else if (kind === 'differs' || kind === 'same') {
        const [label, least] = value.split('@');
        const kept = looks.get(label);
        if (!kept) throw new Error(`${step}: no look:${label} before it`);
        const pixels = await framePixels(page, kept.box);
        const changed = pixels.filter((pixel, i) => pixel !== kept.pixels[i]).length;
        log(`${kind} ${label}: ${changed} of ${pixels.length} pixels changed`);
        if (kind === 'same' && changed) throw new Error(`${step}: ${changed} pixels changed`);
        if (kind === 'differs' && changed < Number(least ?? 1)) {
          throw new Error(`${step}: ${changed} pixels changed, wanted ${least ?? 1}`);
        }
        kept.pixels = pixels;
      } else if (kind === 'mark') {
        const pageSide = await page.evaluate((since) => {
          const frames = (window.verityFrames ?? []).filter((time) => time >= since.at);
          let gap = 0;
          for (let i = 1; i < frames.length; i += 1) gap = Math.max(gap, frames[i] - frames[i - 1]);
          const assetLog = window.verityAssetLog ?? [];
          const fresh = assetLog.slice(since.assets);
          const count = (from, cause) => fresh.filter((entry) => entry.from === from && entry.cause === cause).length;
          return {
            now: performance.now(),
            frames: frames.length,
            gap: Math.round(gap),
            assetLogLength: assetLog.length,
            assets: {
              networkDemand: count('network', 'demand'),
              networkPrefetch: count('network', 'prefetch'),
              cacheDemand: count('cache', 'demand'),
            },
          };
        }, { at: lastMark.at, assets: lastMark.assets ?? 0 });
        const mark = {
          name: value,
          bytes: network.bytes,
          bytesSinceLast: network.bytes - lastMark.bytes,
          requests: network.requests,
          frames: pageSide.frames,
          at: Math.round(pageSide.now),
          longestFrameGapMs: pageSide.gap,
          assetFetches: pageSide.assets,
        };
        marks.push(mark);
        log(`mark ${value}: ${(mark.bytes / 1e6).toFixed(2)} MB total, +${(mark.bytesSinceLast / 1e6).toFixed(2)} MB, `
          + `${mark.requests} requests, longest frame gap ${mark.longestFrameGapMs} ms over ${mark.frames} frames, `
          + `assets ${JSON.stringify(mark.assetFetches)}`);
        lastMark = { bytes: network.bytes, requests: network.requests, at: pageSide.now,
          assets: pageSide.assetLogLength };
      } else if (kind === 'eval') {
        log(`eval ${value} = ${JSON.stringify(await page.evaluate(value))}`);
      } else if (kind === 'press') {
        await page.locator(value).first().click({ timeout: PRESS_WAIT_MS });
      } else if (kind === 'call') {
        if (!hooks[value]) throw new Error(`call: no hook ${value}`);
        await hooks[value](page);
        log(`called ${value}`);
      } else if (kind === 'log') {
        if (!serverLog) throw new Error('log: needs a server');
        const deadline = Date.now() + LOG_TIMEOUT_MS;
        while (!serverLog.some((line) => line.includes(value))) {
          if (Date.now() > deadline) throw new Error(`no server line containing "${value}"`);
          await page.waitForTimeout(200);
        }
      } else {
        throw new Error(`unknown step ${step}`);
      }
      log(`step ${step}`);
      if (errors.length) break;
    }
  } finally {
    if (page) {
      // The long-task watchdog (test builds, verity-loader.js): every main-thread task over 200 ms.
      try {
        const tasks = await page.evaluate(() => window.verityLongTasks ?? null);
        if (tasks) {
          const longest = tasks.reduce((most, task) => Math.max(most, task.ms), 0);
          log(`long tasks over 200 ms: ${tasks.length}${tasks.length ? `, longest ${longest} ms` : ''}`);
          writeFileSync(join(outDir, `${name}-long-tasks.json`), JSON.stringify(tasks, null, 1) + '\n');
        }
      } catch {
        // The page is gone: no report.
      }
    }
    if (page) {
      try {
        const trace = await page.evaluate(() => window.verityTrace ?? null);
        if (trace) writeFileSync(join(outDir, `${name}-trace.json`), JSON.stringify(trace) + '\n');
      } catch {
        // The page is gone (closed or crashed): no trace.
      }
    }
    if (page && marks.length) {
      try {
        const { assets, asked, startedAt } = await page.evaluate(() => ({
          assets: window.verityAssetLog ?? [],
          asked: window.verityAskedLog ?? [],
          startedAt: window.verityStartedAt ?? null,
        }));
        const record = { marks, startedAt, assets, asked, requests: network.list };
        writeFileSync(join(outDir, `${name}-marks.json`), JSON.stringify(record, null, 1) + '\n');
      } catch {
        const record = { marks, requests: network.list };
        writeFileSync(join(outDir, `${name}-marks.json`), JSON.stringify(record, null, 1) + '\n');
      }
    }
    if (packets) {
      const record = { counts: packets.counts(), sockets: packets.sockets, events: packets.events };
      writeFileSync(join(outDir, `${name}-packets.json`), JSON.stringify(record, null, 1) + '\n');
    }
    if (browser) await browser.close();
    if (context) await context.close();
    if (web && !shared) web.server.close();
  }
  return { errors, mainExit, packets, marks, consoleErrors };
}
