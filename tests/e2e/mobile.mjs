// A phone in headless Chrome: touch, a coarse pointer and a phone screen (landscape unless --width and --height say
// otherwise). Checks what client/web/verity-touch.js and verity-controls.js promise: touches as the original's mouse
// (tap, double tap, long press, drag) landing on the game pixel under the finger, the controls beside the picture
// sending the original's keys, and the keyboard that follows the game's text boxes.
//
// Usage: node mobile.mjs <url> | <build dir> --server [--server-reuse [--seed FILE]]   (then as client.mjs:
//                        lib/gameserver.mjs on 127.0.0.1, password_hash legacy, its folder in --out; --seed sets
//                        character columns first, lib/seed.mjs)
//                      | <build dir> --ws-port N [--ws-host H]   (a game server already running, as client.mjs)
//                        [--name NAME] [--out DIR] [--steps-file FILE]... [--steps "step;step;..."]
//                        [--width 915 --height 412]
// A URL's host must be 127.0.0.1 or a private LAN address, never port 8078 (a server this session started).
// Steps: tap:x,y (game coordinates, 640 x 480; the script scales them to the canvas) | doubletap:x,y
//        | longpress:x,y[@ms] | drag:x,y>x,y | touchlog (prints the mouse events the touch layer gave SDL since the
//        last one, in game coordinates; touchlog:EXPECTED fails unless they match)
//        | control:NAME (a tap on the control whose data-control is NAME: chat, sit, spells, F1, emotes,
//        emote-happy, back, ...) | press:SELECTOR (a tap on the page element it selects: the corner bar's window
//        menu, button[aria-label="Window menu"], and its items) | hold:NAME@ms (a touch held on it: attack, F1)
//        | pad:up|down|left|right@ms (a touch held on that arm of the pad)
//        | away:NAME|pad-ARM|game@x,y (a touch held on that control, or on the game, while the page is put away, as a
//        phone switching apps: the page hidden, its focus lost and given back, shown again; the finger's up never
//        reaches the page)
//        | keyboard:up|down (waits up to 5 s for the phone keyboard, the hidden field's focus, to be so; fails the run
//        otherwise) | type:text (the phone keyboard types into the focused field) | key:Name
//        | npc:ID (a tap on the tile of the standing npc of that id nearest the view's centre; test builds)
//        | label:NAME=TEXT[@SECONDS] (waits, 10 s by default, until the control NAME reads TEXT, and fails the run if
//        it does not, or if the label does not fit inside its button's padding: label:sit=Stand)
//        | packet:dir FAMILY ACTION[@SECONDS] (as in lib/session.mjs: waits, 10 s by default, for that packet since the
//        last action step; fails the run when it does not come) | said:text[@SECONDS] (an outgoing chat line with
//        exactly that text, since the last action step)
//        | attack:ID[,ID] (melee with the controls until an npc of those ids dies, lib/hunt.mjs)
//        | wait:ms | shot:name (the game's frame) | pageshot:name (the whole screen, the controls too) | eval:js
//        | call:server-restart|server-crash|server-expire (lib/reconnect.mjs, on the server this run started)
//        | osk:px (the screen made px shorter, as an on-screen keyboard leaves it; osk:0 gives the height back)
//        | turn (the phone turned: the screen's width and height swap)
//        | cpu (logs the main thread's busy share since the last cpu step) | throttle:N (Chrome's CPU throttling
//        from here on: 4, 6 a slow phone; 1 none)
//        | at[:seconds] (notes the own figure's tile once it stands, up to 10 s by default; test builds)
//        | free:dx,dy[ dx,dy...][@seconds] (waits, 30 s by default, until one of those tiles from her own holds no
//        figure and none stands on a tile beside it, as the server last reported them (Module.verityWorld), so no npc
//        can step onto it before she does, and no npc's click box holds its pixel or can in one step (a tap there
//        would go to the npc); the first such is "the free tile", and fails the run if none comes; then tap:free
//        (which logs a trace of what the client made of the tap), pad:free@ms and walked:free act on it; test builds)
//        | walked:dx,dy[@seconds] (waits, 10 s by default, until the own figure stands dx,dy from the tile at the last
//        at: and fails the run if it does not) | moved[@seconds] (the same, for any tile but the one at the last at:).
//        ${env:NAME} takes a value from the environment, as in lib/session.mjs.
// A 0.3.29K build (its verity-site.json's client.version) is served its assets-0.3.29k/ (lib/session.mjs), and a
// server this run starts takes 0.3.29 clients ([game] clients = 0.3.29).
// Prints "MOBILE RESULT ok" when every step ran and no page error came.
import { mkdirSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from 'playwright-core';
import { BROWSER_ARGS, findBrowser } from './lib/browser.mjs';
import { startGameServer } from './lib/gameserver.mjs';
import { huntNpc } from './lib/hunt.mjs';
import { reconnectHooks } from './lib/reconnect.mjs';
import { tapPackets } from './lib/packets.mjs';
import { seedCharacters } from './lib/seed.mjs';
import { FORBIDDEN_PORT, checkBindHost, startStaticServer } from './lib/servers.mjs';
import { assetsFolder, assetsPath, clientVersion, readSteps, saveFrame, setupIniFor } from './lib/session.mjs';
import { npcTakesClick, tilePixel } from './lib/tiles.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');
const START_TIMEOUT_MS = 180_000;
const WALKED_WAIT_S = 10;
const FREE_WAIT_S = 30;
// tap:free's trace: how long it follows what the client makes of the tap.
const TRACE_MS = 1500;
const KEYBOARD_WAIT_MS = 5000;
const LABEL_WAIT_S = 10;
const NPC_TRIES = 5;
const PACKET_WAIT_MS = 10_000;
// control:, press:, hold: how long the page element may take to show (the controls come back after a menu closes).
const SHOW_WAIT_MS = 5000;
// The steps that act on the game: a packet: or said: step counts only what came after the last of these.
const ACTION_STEPS = new Set(['tap', 'doubletap', 'longpress', 'drag', 'control', 'press', 'hold', 'pad', 'type',
  'key',
  'eval', 'attack', 'call', 'away', 'npc']);
const PAD_ARMS = { up: [0.5, 0.15], down: [0.5, 0.85], left: [0.15, 0.5], right: [0.85, 0.5] };
const ARM_STEPS = { up: [0, -1], down: [0, 1], left: [-1, 0], right: [1, 0] }; // the tile each arm walks to
const ARROW_ARMS = { ArrowUp: 'up', ArrowDown: 'down', ArrowLeft: 'left', ArrowRight: 'right' };
const FACE_TOUCH_MS = 40; // a short touch on the pad turns her without a step
const SWING_TOUCH_MS = 100;
const ATTACK_WAIT_MS = 120_000;

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

function options(name) {
  const values = [];
  process.argv.forEach((arg, at) => {
    if (arg === name && process.argv[at + 1]) values.push(process.argv[at + 1]);
  });
  return values;
}

async function main() {
  const target = process.argv[2] ?? '';
  const name = option('--name', 'mobile');
  const outDir = resolve(option('--out', join(REPO, 'out', 'e2e')));
  mkdirSync(outDir, { recursive: true });
  let game = null;
  let web = null;
  let url;
  const version = /^https?:/.test(target) ? '0.0.28' : clientVersion(resolve(target));
  const assets = { [assetsPath(version)]: assetsFolder(REPO, version) };
  const setupPath = `${assetsPath(version)}config/setup.ini`;
  if (/^https?:/.test(target)) {
    url = new URL(target);
    checkBindHost(url.hostname);
    if (Number(url.port) === FORBIDDEN_PORT) throw new Error('port 8078 is forbidden');
  } else if (option('--ws-port', '')) {
    // A game server already running (as client.mjs --ws-port: 127.0.0.1, or --ws-host, a private LAN address of this
    // machine, with a --play-lan build); the build folder served here.
    const port = Number(option('--ws-port', ''));
    if (!(port > 1024) || port === FORBIDDEN_PORT) throw new Error(`--ws-port ${port} is not allowed`);
    const host = checkBindHost(option('--ws-host', '127.0.0.1'));
    web = await startStaticServer(resolve(target), assets, { [setupPath]: setupIniFor(REPO, port, host, version) });
    url = new URL(web.url);
    console.log(`game server ws ${host}:${port}; page ${web.url}`);
  } else {
    if (!process.argv.includes('--server')) throw new Error('a build folder needs --server or --ws-port (or a URL)');
    const reuse = process.argv.includes('--server-reuse');
    const seed = option('--seed', '');
    if (seed) {
      if (!reuse) throw new Error('--seed changes the characters of an earlier run: it needs --server-reuse');
      console.log(`seeded ${seedCharacters(outDir, seed).join(', ')} from ${seed}`);
    }
    const settings = { security: { password_hash: 'legacy' } };
    if (version === '0.3.29k') settings.game = { clients: '0.3.29' };
    game = await startGameServer(outDir, settings, reuse);
    web = await startStaticServer(resolve(target), assets,
      { [setupPath]: setupIniFor(REPO, game.wsPort, undefined, version) });
    url = new URL(web.url);
    console.log(`server pid ${game.pid}, ws 127.0.0.1:${game.wsPort}; page ${web.url}`);
  }
  const steps = readSteps(options('--steps-file'), option('--steps', ''));
  // call: steps replace the game server this run started (lib/reconnect.mjs): `holder.game` is the current one.
  const holder = { game, cleanup: [] };
  const reconnect = game ? reconnectHooks(holder, outDir, []) : {};
  const lines = [];
  const log = (line) => {
    lines.push(line);
    console.log(line);
  };
  const errors = [];
  const browser = await chromium.launch({
    executablePath: findBrowser(),
    headless: true,
    args: BROWSER_ARGS,
  });
  try {
    const context = await browser.newContext({
      viewport: { width: Number(option('--width', '915')), height: Number(option('--height', '412')) },
      deviceScaleFactor: 2.625,
      isMobile: true,
      hasTouch: true,
      userAgent: 'Mozilla/5.0 (Linux; Android 14; Pixel 7) AppleWebKit/537.36 (KHTML, like Gecko) '
        + 'Chrome/137.0.0.0 Mobile Safari/537.36',
    });
    const page = await context.newPage();
    const packets = tapPackets(page);
    let seenAtAction = 0;
    page.on('pageerror', (error) => errors.push(error.stack ?? String(error)));
    page.on('dialog', (dialog) => {
      log(`dialog: ${dialog.message()}`);
      dialog.accept();
    });
    await page.goto(url.href);
    log(`coarse pointer: ${await page.evaluate(() => matchMedia('(pointer: coarse)').matches)}`);
    await page.waitForSelector('#start', { state: 'hidden', timeout: START_TIMEOUT_MS });
    const canvas = page.locator('#canvas');
    const shot = (label) => saveFrame(page, join(outDir, `${name}-${label}.png`));
    // Touches through the DevTools protocol, as the touchscreen sends them: down, held, up.
    const cdp = await context.newCDPSession(page);
    const screenPoint = async (text) => {
      const [x, y] = text.split(',').map(Number);
      const box = await canvas.boundingBox();
      return [box.x + (x + 0.5) * (box.width / 640), box.y + (y + 0.5) * (box.height / 480)];
    };
    const touch = async (x, y, heldMs) => {
      await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x, y }] });
      await page.waitForTimeout(heldMs);
      await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
    };
    // A touch held on a page element (a control), at a fraction of its box.
    // The bar places itself again when its buttons change (a menu opened or closed, the controls given their band
    // back): the touch waits up to SHOW_WAIT_MS for the element to show, then until its box holds still.
    const touchElement = async (selector, heldMs, [fx, fy] = [0.5, 0.5]) => {
      await page.locator(selector).first().waitFor({ state: 'visible', timeout: SHOW_WAIT_MS }).catch(() => {});
      let box = await page.locator(selector).boundingBox();
      for (let tries = 0; box && tries < 20; tries += 1) {
        await page.waitForTimeout(100);
        const again = await page.locator(selector).boundingBox();
        if (again && ['x', 'y', 'width', 'height'].every((key) => again[key] === box[key])) break;
        box = again;
      }
      if (!box) throw new Error(`${selector} is not shown`);
      await touch(box.x + box.width * fx, box.y + box.height * fy, heldMs);
    };
    // The first packet since the last action step that `match` accepts, waited for up to waitMs.
    const awaitPacket = async (what, match, waitMs) => {
      const until = Date.now() + waitMs;
      let found = -1;
      while ((found = packets.events.findIndex((event, i) => i >= seenAtAction && match(event))) < 0
        && Date.now() < until) {
        await page.waitForTimeout(100);
      }
      if (found < 0) errors.push(`${what}: not seen in ${waitMs} ms since the last action`);
      else seenAtAction = found + 1;
    };
    const ownTile = async () => page.evaluate(() => {
      const own = window.Module?.verityWorld?.players.find((player) => player.own);
      return own && !own.walking ? { x: own.x, y: own.y } : null;
    });
    let mark = null;
    let free = null; // the free: step's tile, as an offset from her own: { dx, dy, x, y }
    const freeTile = () => {
      if (!free) throw new Error('no free: step before it');
      const arm = Object.keys(ARM_STEPS).find((name) => ARM_STEPS[name].join() === `${free.dx},${free.dy}`);
      return { ...free, arm, pixel: tilePixel(free.dx, free.dy) };
    };
    // free:'s test of the tile dx,dy from her own: no figure stands on it or beside it, and no npc's click box holds
    // the tile's pixel, from where the npc stands or from a tile beside it (a tap there talks to the npc instead of
    // walking, npcTakesClick: npcs drawn below and to the side of a tile reach up over it).
    const isFree = (world, own, dx, dy) => {
      const [x, y] = [own.x + dx, own.y + dy];
      const others = [...world.npcs, ...world.players.filter((player) => !player.own)];
      if (others.some((figure) => Math.abs(figure.x - x) + Math.abs(figure.y - y) <= 1)) return false;
      const pixel = tilePixel(dx, dy);
      const steps = [[0, 0], [1, 0], [-1, 0], [0, 1], [0, -1]];
      return !world.npcs.some((npc) => steps.some(([sx, sy]) =>
        npcTakesClick({ ...npc, x: npc.x + sx, y: npc.y + sy }, own, pixel)));
    };
    // tap:free logs what the client made of the tap: the npcs whose click box held the tile's pixel as the finger
    // came down (npcTakesClick), then over TRACE_MS each change of the tile under the pointer, of the clicked path
    // and of her tile (ms from just before the touch; "w" while she walks), and the packets each way meanwhile.
    const traceTap = async (act) => {
      const { pixel } = freeTile();
      const world = await page.evaluate(() => window.Module?.verityWorld ?? null);
      const own = world?.players.find((player) => player.own);
      const boxes = own ? world.npcs.filter((npc) => npcTakesClick(npc, own, pixel)) : [];
      const from = packets.events.length;
      await page.evaluate((ms) => {
        const samples = [];
        window.verityTapTrace = samples;
        const start = performance.now();
        const sample = () => {
          const now = window.Module?.verityWorld;
          const mine = now?.players.find((player) => player.own);
          if (mine) {
            const path = now.path ? 'on' : 'off';
            const state = `cursor ${now.cursor?.x},${now.cursor?.y} path ${path} at ${mine.x},${mine.y}`
              + (mine.walking ? 'w' : '');
            if (samples.at(-1)?.state !== state) samples.push({ t: Math.round(performance.now() - start), state });
          }
          if (performance.now() - start < ms) requestAnimationFrame(sample);
        };
        sample();
      }, TRACE_MS);
      await act();
      await page.waitForTimeout(TRACE_MS);
      const samples = await page.evaluate(() => window.verityTapTrace ?? []);
      const sent = packets.events.slice(from).map((event) => `${event.dir} ${event.name}`);
      const named = boxes.map((npc) => `${npc.id}@${npc.x},${npc.y} ${npc.w}x${npc.h}`).join(' ') || 'none';
      log(`tap trace: npc boxes on the pixel: ${named}`);
      log(`tap trace: ${samples.map((sample) => `${sample.t}ms ${sample.state}`).join(' | ')}`);
      log(`tap trace: packets ${sent.join(', ') || 'none'}`);
    };
    let fullHeight = null; // the screen before an osk: step shortened it
    let cpuMark = null; // the main thread's busy time at the last cpu step
    for (const step of steps) {
      const at = step.indexOf(':');
      const kind = at < 0 ? step : step.slice(0, at);
      const value = at < 0 ? '' : step.slice(at + 1).replace(/\$\{env:(\w+)\}/g, (_, key) => {
        if (process.env[key] === undefined) throw new Error(`${step}: ${key} is not set`);
        return process.env[key];
      });
      log(step);
      if (ACTION_STEPS.has(kind)) seenAtAction = packets.events.length;
      if (kind === 'tap') {
        const [x, y] = await screenPoint(value === 'free' ? freeTile().pixel.join(',') : value);
        if (value === 'free') await traceTap(() => touch(x, y, 40));
        else await touch(x, y, 40);
      } else if (kind === 'npc') {
        // A tap on the tile of the standing npc of that id nearest the view's centre (Module.verityWorld), as
        // lib/session.mjs's npc: clicks it; waits up to FREE_WAIT_S for one.
        // An npc that wanders can step away in the tap's own 130 ms rest (verity-touch.js): when it stood elsewhere
        // after the tap, the tap missed it, and it is tapped again where it stands then (up to NPC_TRIES times).
        const id = Number(value);
        const find = () => page.evaluate((wanted) => {
          const world = window.Module?.verityWorld;
          const npcs = (world?.npcs ?? []).filter((npc) => npc.id === wanted && !npc.walking);
          npcs.sort((a, b) => Math.hypot(a.x - world.x, a.y - world.y) - Math.hypot(b.x - world.x, b.y - world.y));
          return npcs.length ? { dx: npcs[0].x - world.x, dy: npcs[0].y - world.y } : null;
        }, id);
        let landed = false;
        for (let tries = 0; !landed && tries < NPC_TRIES; tries += 1) {
          let target = null;
          for (const until = Date.now() + FREE_WAIT_S * 1000; !target && Date.now() < until;) {
            target = await find();
            if (!target) await page.waitForTimeout(200);
          }
          if (!target) throw new Error(`npc:${id}: none standing in view`);
          const [x, y] = await screenPoint(tilePixel(target.dx, target.dy).join(','));
          log(`npc ${id} at ${target.dx},${target.dy} from the view's centre`);
          await touch(x, y, 40);
          await page.waitForTimeout(400);
          const after = await find();
          landed = after?.dx === target.dx && after?.dy === target.dy;
          if (!landed) log(`npc ${id} moved during the tap: again`);
        }
      } else if (kind === 'doubletap') {
        // Two taps 150 ms apart, the second 4 CSS pixels off the first (a finger's precision).
        const [x, y] = await screenPoint(value);
        await touch(x, y, 40);
        await page.waitForTimeout(150);
        await touch(x + 4, y + 3, 40);
      } else if (kind === 'longpress') {
        const [where, held] = value.split('@');
        const [x, y] = await screenPoint(where);
        await touch(x, y, Number(held ?? 800));
      } else if (kind === 'drag') {
        const [from, to] = value.split('>');
        const [x0, y0] = await screenPoint(from);
        const [x1, y1] = await screenPoint(to);
        await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x: x0, y: y0 }] });
        for (let i = 1; i <= 8; i += 1) {
          await page.waitForTimeout(30);
          const x = x0 + ((x1 - x0) * i) / 8;
          const y = y0 + ((y1 - y0) * i) / 8;
          await cdp.send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [{ x, y }] });
        }
        await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
      } else if (kind === 'touchlog') {
        // The mouse events the touch layer gave SDL since the last touchlog: type, button and game coordinates.
        const box = await canvas.boundingBox();
        const entries = await page.evaluate(() => (window.verityTouchLog ?? []).splice(0));
        const gameX = (entry) => Math.floor(((entry.x - box.x) * 640) / box.width);
        const gameY = (entry) => Math.floor(((entry.y - box.y) * 480) / box.height);
        const button = (entry) => (entry.button >= 0 ? entry.button : '');
        const game = entries.map((entry) => `${entry.type.replace('pointer', '')}${button(entry)}`
          + `@${gameX(entry)},${gameY(entry)}`);
        log(`touchlog ${game.join(' ')}`);
        // touchlog:EXPECTED fails the run unless the events are exactly these.
        // Coordinates may differ by one game pixel (the browser rounds touch points to whole CSS pixels).
        const parse = (token) => /^(\w+)@(\d+),(\d+)$/.exec(token);
        const same = (a, b) => {
          const [, typeA, xA, yA] = parse(a) ?? [];
          const [, typeB, xB, yB] = parse(b) ?? [];
          return typeA !== undefined && typeA === typeB && Math.abs(xA - xB) <= 1 && Math.abs(yA - yB) <= 1;
        };
        const wanted = value ? value.split(' ') : null;
        if (wanted && (wanted.length !== game.length || wanted.some((token, i) => !same(token, game[i])))) {
          errors.push(`touchlog: expected "${value}", got "${game.join(' ')}"`);
        }
      } else if (kind === 'control') {
        await touchElement(`#controls [data-control="${value}"]`, 40);
      } else if (kind === 'press') {
        await touchElement(value, 40);
      } else if (kind === 'hold') {
        const [control, held] = value.split('@');
        await touchElement(`#controls [data-control="${control}"]`, Number(held ?? 600));
      } else if (kind === 'pad') {
        const [named, held] = value.split('@');
        const arm = named === 'free' ? freeTile().arm : named;
        if (!PAD_ARMS[arm]) throw new Error(`pad: no arm ${arm}`);
        // Logged per press: where she stood, the tile the arm walks to and what stood on it (test builds:
        // Module.verityWorld), and what the client sent while the arm was held.
        const where = await page.evaluate(([dx, dy]) => {
          const world = window.Module?.verityWorld;
          const own = world?.players.find((player) => player.own);
          if (!own) return 'position unknown (no test hooks)';
          const [x, y] = [own.x + dx, own.y + dy];
          const npc = world.npcs.find((figure) => figure.x === x && figure.y === y);
          const player = world.players.find((figure) => !figure.own && figure.x === x && figure.y === y);
          const on = npc ? `npc ${npc.id}` : player ? `player ${player.id}` : 'no figure';
          return `at ${own.x},${own.y}, target ${x},${y}: ${on}`;
        }, ARM_STEPS[arm]);
        const sentFrom = packets.events.length;
        await touchElement('#controls .pad', Number(held ?? 300), PAD_ARMS[arm]);
        const sent = packets.events.slice(sentFrom).filter((event) => event.dir === 'out').map((event) => event.name);
        log(`pad ${arm}: ${where}; sent ${sent.join(', ') || 'nothing'}`);
      } else if (kind === 'away') {
        // The finger's up and cancel are kept from the page while it is away (a phone may send neither).
        let point;
        if (value.startsWith('game@')) {
          point = await screenPoint(value.slice(5));
        } else {
          const [selector, [fx, fy]] = value.startsWith('pad-') ? ['#controls .pad', PAD_ARMS[value.slice(4)] ?? []]
            : [`#controls [data-control="${value}"]`, [0.5, 0.5]];
          if (fx === undefined) throw new Error(`away: no arm ${value}`);
          const box = await page.locator(selector).boundingBox();
          if (!box) throw new Error(`${selector} is not shown`);
          point = [box.x + box.width * fx, box.y + box.height * fy];
        }
        await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x: point[0], y: point[1] }] });
        await page.waitForTimeout(300);
        const setVisibility = (state) => page.evaluate((hidden) => {
          const state = hidden ? 'hidden' : 'visible';
          Object.defineProperty(document, 'visibilityState', { value: state, configurable: true });
          Object.defineProperty(document, 'hidden', { value: hidden, configurable: true });
          document.dispatchEvent(new Event('visibilitychange'));
          window.dispatchEvent(new FocusEvent(hidden ? 'blur' : 'focus'));
        }, state);
        await page.evaluate(() => {
          const swallow = (event) => event.stopImmediatePropagation();
          window.verityAwaySwallow = swallow;
          for (const type of ['pointerup', 'pointercancel', 'lostpointercapture', 'click']) {
            window.addEventListener(type, swallow, { capture: true });
          }
        });
        await setVisibility(true);
        await cdp.send('Input.dispatchTouchEvent', { type: 'touchCancel', touchPoints: [] });
        await page.waitForTimeout(1000);
        await page.evaluate(() => {
          for (const type of ['pointerup', 'pointercancel', 'lostpointercapture', 'click']) {
            window.removeEventListener(type, window.verityAwaySwallow, { capture: true });
          }
        });
        await setVisibility(false);
        await page.waitForTimeout(300);
      } else if (kind === 'keyboard') {
        const want = value === 'up';
        // Up: the touch layer's hidden field has the focus (read from the page, so a build without test hooks too).
        const keyboardUp = () => page.evaluate(() => document.activeElement?.getAttribute('aria-label')
          === 'Keyboard input for the game');
        let up = null;
        for (const until = Date.now() + KEYBOARD_WAIT_MS; (up = await keyboardUp()) !== want && Date.now() < until;) {
          await page.waitForTimeout(100);
        }
        log(`keyboard ${up ? 'up' : 'down'}`);
        if (up !== want) errors.push(`keyboard: not ${value}`);
      } else if (kind === 'label') {
        // label:NAME=TEXT[@seconds]: the control reads TEXT within the time, its label whole inside its padding.
        const [named, seconds] = value.split('@');
        const [control, text] = named.split('=');
        const read = () => page.evaluate((id) => {
          const element = document.querySelector(`#controls [data-control="${id}"]`);
          if (!element) return null;
          const style = getComputedStyle(element);
          const range = document.createRange();
          range.selectNodeContents(element);
          const room = element.clientWidth - parseFloat(style.paddingLeft) - parseFloat(style.paddingRight);
          return { text: element.textContent, fits: range.getBoundingClientRect().width <= room + 0.5,
            size: style.fontSize, width: element.clientWidth };
        }, control);
        let label = null;
        for (const until = Date.now() + Number(seconds ?? LABEL_WAIT_S) * 1000;
          (label = await read())?.text !== text && Date.now() < until;) {
          await page.waitForTimeout(100);
        }
        log(`label ${control}: ${JSON.stringify(label)}`);
        if (label?.text !== text) errors.push(`label: ${control} reads ${JSON.stringify(label?.text)}, not ${text}`);
        else if (!label.fits) errors.push(`label: ${control}'s "${text}" does not fit its button`);
      } else if (kind === 'packet') {
        const [wanted, seconds] = value.split('@');
        await awaitPacket(step, (event) => `${event.dir} ${event.name}` === wanted
          || `${event.dir} ${event.name}`.startsWith(`${wanted} `), seconds ? Number(seconds) * 1000 : PACKET_WAIT_MS);
      } else if (kind === 'said') {
        const [text, seconds] = value.split('@');
        await awaitPacket(step, (event) => event.dir === 'out' && event.text === text,
          seconds ? Number(seconds) * 1000 : PACKET_WAIT_MS);
      } else if (kind === 'type') {
        await page.keyboard.type(value, { delay: 50 });
      } else if (kind === 'key') {
        await page.keyboard.press(value);
      } else if (kind === 'wait') {
        await page.waitForTimeout(Number(value));
      } else if (kind === 'shot') {
        await shot(value);
      } else if (kind === 'pageshot') {
        await page.screenshot({ path: join(outDir, `${name}-page-${value}.png`) });
      } else if (kind === 'osk') {
        const { width, height } = page.viewportSize();
        fullHeight ??= height;
        await page.setViewportSize({ width, height: fullHeight - Number(value) });
        await page.waitForTimeout(500);
      } else if (kind === 'turn') {
        // The phone turned: the screen's width and height swap (an osk: step's shortening undone first).
        const { width, height } = page.viewportSize();
        await page.setViewportSize({ width: fullHeight ?? height, height: width });
        fullHeight = null;
        await page.waitForTimeout(800);
      } else if (kind === 'at') {
        const until = Date.now() + Number(value || WALKED_WAIT_S) * 1000;
        while (!(mark = await ownTile()) && Date.now() < until) {
          await page.waitForTimeout(100);
        }
        if (!mark) throw new Error('at: the own figure is not standing on the map');
        log(`at ${mark.x},${mark.y}`);
      } else if (kind === 'free') {
        const [list, seconds] = value.split('@');
        const candidates = list.trim().split(/\s+/).map((pair) => pair.split(',').map(Number));
        free = null;
        for (const until = Date.now() + Number(seconds ?? FREE_WAIT_S) * 1000; !free && Date.now() < until;) {
          const world = await page.evaluate(() => window.Module?.verityWorld ?? null);
          const own = world?.players.find((player) => player.own);
          const pick = own && !own.walking ? candidates.find(([dx, dy]) => isFree(world, own, dx, dy)) : null;
          if (pick) free = { dx: pick[0], dy: pick[1], x: own.x, y: own.y };
          else await page.waitForTimeout(250);
        }
        if (!free) throw new Error(`free: none of ${list} came free`);
        mark = { x: free.x, y: free.y };
        log(`free: ${free.dx},${free.dy} from ${free.x},${free.y}`);
      } else if (kind === 'walked') {
        const [delta, seconds] = value.split('@');
        const [dx, dy] = delta === 'free' ? [freeTile().dx, freeTile().dy] : delta.split(',').map(Number);
        const want = { x: mark.x + dx, y: mark.y + dy };
        let now = null;
        for (const until = Date.now() + Number(seconds ?? WALKED_WAIT_S) * 1000; Date.now() < until;) {
          now = await ownTile();
          if (now?.x === want.x && now?.y === want.y) break;
          await page.waitForTimeout(100);
        }
        log(`walked to ${now ? `${now.x},${now.y}` : 'none'} (wanted ${want.x},${want.y})`);
        if (now?.x !== want.x || now?.y !== want.y) errors.push(`walked: not at ${want.x},${want.y}`);
      } else if (kind === 'attack') {
        // Melee with the controls only (lib/hunt.mjs): a tap walks beside the npc, the pad turns her to it, Attack
        // swings, until the server says it died.
        const kill = await huntNpc(page, {
          packets, ids: new Set(value.split(',').map(Number)), wantDrop: false, timeoutMs: ATTACK_WAIT_MS,
          click: async (x, y) => touch(...(await screenPoint(`${x},${y}`)), 40),
          face: (arrow) => touchElement('#controls .pad', FACE_TOUCH_MS, PAD_ARMS[ARROW_ARMS[arrow]]),
          swing: () => touchElement('#controls [data-control="attack"]', SWING_TOUCH_MS),
        });
        log(`attack: npc ${kill.npc} died (damage ${kill.damage})`);
      } else if (kind === 'moved') {
        let now = null;
        for (const until = Date.now() + Number(value || WALKED_WAIT_S) * 1000; Date.now() < until;) {
          now = await ownTile();
          if (now && (now.x !== mark.x || now.y !== mark.y)) break;
          await page.waitForTimeout(100);
        }
        log(`moved to ${now ? `${now.x},${now.y}` : 'none'} (from ${mark.x},${mark.y})`);
        if (!now || (now.x === mark.x && now.y === mark.y)) errors.push(`moved: still at ${mark.x},${mark.y}`);
      } else if (kind === 'call') {
        // A server event of lib/reconnect.mjs on the server this run started: server-restart, server-crash,
        // server-expire (gone past the resume window: the client falls back to the original lost-connection path).
        if (!reconnect[value]) throw new Error(`call:${value}: no such hook (it needs --server)`);
        await reconnect[value](page);
      } else if (kind === 'throttle') {
        await cdp.send('Emulation.setCPUThrottlingRate', { rate: Number(value) });
      } else if (kind === 'cpu') {
        // The page's main thread: busy time (tasks) per second of wall time since the last cpu step.
        if (!cpuMark) await cdp.send('Performance.enable');
        const { metrics } = await cdp.send('Performance.getMetrics');
        const read = (key) => metrics.find((metric) => metric.name === key)?.value ?? 0;
        const now = { busy: read('TaskDuration'), at: read('Timestamp') };
        if (cpuMark) {
          const share = (now.busy - cpuMark.busy) / Math.max(0.001, now.at - cpuMark.at);
          log(`cpu ${(share * 100).toFixed(1)}% of the main thread over ${(now.at - cpuMark.at).toFixed(1)} s`);
        }
        cpuMark = now;
      } else if (kind === 'eval') {
        log(`eval ${value} = ${JSON.stringify(await page.evaluate(value))}`);
      } else {
        throw new Error(`unknown step ${step}`);
      }
    }
  } finally {
    await browser.close();
    if (web) web.server.close();
    if (holder.game) {
      await holder.game.stop();
      console.log(`server pid ${holder.game.pid} stopped`);
    }
  }
  for (const error of errors) log(`page error: ${error}`);
  writeFileSync(join(outDir, `${name}.log`), lines.join('\n') + '\n');
  const ok = errors.length === 0;
  console.log(ok ? 'MOBILE RESULT ok' : 'MOBILE RESULT FAIL');
  process.exitCode = ok ? 0 : 1;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
