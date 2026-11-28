// Unit test of client/web/verity-touch.js's touch decisions under a late long-press timer, with synthetic event
// times: a page that stalls can run the timer before a lift or a move the finger made earlier (a browser may order
// them either way; Safari is not driven here), and what the finger did must still win. The script runs in a node vm
// with a stub page (a canvas, a window that keeps its listeners, timers on a hand-driven clock), and the mouse
// events it gives SDL are read from window.verityTouchLog.
// Run: node --test tests/e2e/unit/
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

const SCRIPT = resolve(dirname(fileURLToPath(import.meta.url)), '../../../client/web/verity-touch.js');
const SOURCE = readFileSync(SCRIPT, 'utf8');

// A page with verity-touch.js loaded, on a clock that moves only when the test says.
function page() {
  let now = 0;
  let nextId = 1;
  const timers = new Map(); // id -> { at, run }
  const listeners = new Map(); // type -> [listener]
  const element = () => ({
    style: {}, setAttribute() {}, addEventListener() {}, focus() {}, blur() {}, dispatchEvent() {},
    getBoundingClientRect: () => ({ left: 0, top: 0, width: 640, height: 480 }), setPointerCapture() {},
  });
  const canvas = element();
  canvas.id = 'canvas';
  const context = {
    matchMedia: () => ({ matches: true }),
    performance: { now: () => now },
    setTimeout: (run, ms = 0) => {
      const id = nextId++;
      timers.set(id, { at: now + ms, run });
      return id;
    },
    clearTimeout: (id) => timers.delete(id),
    navigator: {},
    innerWidth: 640,
    innerHeight: 480,
    document: {
      getElementById: () => canvas, createElement: element, body: { appendChild() {} }, addEventListener() {},
      activeElement: null, visibilityState: 'visible',
    },
    KeyboardEvent: class { constructor(type, init) { Object.assign(this, init, { type }); } },
    PointerEvent: class { constructor(type, init) { Object.assign(this, init, { type }); } },
    addEventListener: (type, listener) => listeners.set(type, [...(listeners.get(type) ?? []), listener]),
  };
  context.window = context;
  context.self = context;
  context.self.verityTestHooks = true;
  vm.createContext(context);
  vm.runInContext(SOURCE, context);

  const flush = () => new Promise((done) => setImmediate(done));
  return {
    // The finger's event, as the browser hands it over now, stamped with the time the finger did it.
    async finger(type, stamp, x = 300, y = 200) {
      const event = { type, pointerType: 'touch', pointerId: 7, target: canvas, clientX: x, clientY: y,
        timeStamp: stamp, preventDefault() {}, stopPropagation() {} };
      for (const listener of listeners.get(type) ?? []) listener(event);
      await flush();
    },
    // Moves the clock to `to`, running each timer due by then (in order, with the promises after each).
    async runTo(to) {
      for (;;) {
        const due = [...timers.entries()].filter(([, timer]) => timer.at <= to).sort((a, b) => a[1].at - b[1].at)[0];
        if (!due) break;
        timers.delete(due[0]);
        now = Math.max(now, due[1].at);
        due[1].run();
        await flush();
      }
      now = to;
      await flush();
    },
    // The stall: the clock jumps, and nothing runs until the test hands over what came in meanwhile.
    stall(to) {
      now = to;
    },
    // Runs only the timers due by now (the late long-press timer), before the finger's queued events.
    async lateTimers() {
      await this.runTo(now);
    },
    // (Array.from of this realm: the page's arrays are another realm's, which deepEqual tells apart.)
    sdl: () => Array.from(context.verityTouchLog, (event) => `${event.type.replace('pointer', '')}${event.button}`),
  };
}

const TAP = ['move-1', 'down0', 'up0'];
// A late timer runs before the finger's events are handed over, and its long press's first event, the pointer to the
// press (no button), has gone out by then: that alone stays, the right button never goes down.
const LATE_TIMER_MOVE = ['move-1'];

test('a tap lifted at 120 ms: a tap, whether the timer came first or not', async () => {
  for (const timerFirst of [false, true]) {
    const at = page();
    await at.finger('pointerdown', 0);
    at.stall(900); // the finger lifted at 120 ms, during the stall
    if (timerFirst) await at.lateTimers();
    await at.finger('pointerup', 120);
    await at.runTo(3000);
    assert.deepEqual(at.sdl(), [...(timerFirst ? LATE_TIMER_MOVE : []), ...TAP], `timer first: ${timerFirst}`);
  }
});

test('a press lifted at 900 ms: a right press, whether the timer came first or not', async () => {
  for (const timerFirst of [false, true]) {
    const at = page();
    await at.finger('pointerdown', 0);
    if (!timerFirst) {
      await at.runTo(1200); // no stall: the timer at 500 ms, the lift at 900 ms
      await at.finger('pointerup', 900);
    } else {
      at.stall(1200);
      await at.lateTimers();
      await at.finger('pointerup', 900);
    }
    await at.runTo(3000);
    assert.deepEqual(at.sdl(), ['move-1', 'down2', 'up2'], `timer first: ${timerFirst}`);
  }
});

test('a finger moved away at 150 ms: a drag, whether the timer came first or not', async () => {
  for (const timerFirst of [false, true]) {
    const at = page();
    await at.finger('pointerdown', 0, 300, 200);
    at.stall(900);
    if (timerFirst) await at.lateTimers();
    await at.finger('pointermove', 150, 360, 200);
    await at.finger('pointerup', 200, 360, 200);
    await at.runTo(3000);
    const drag = ['move-1', 'down0', 'move-1', 'up0'];
    assert.deepEqual(at.sdl(), [...(timerFirst ? LATE_TIMER_MOVE : []), ...drag], `timer first: ${timerFirst}`);
  }
});

test('a lift that comes after the right button went down leaves the right press as it is', async () => {
  const at = page();
  await at.finger('pointerdown', 0);
  at.stall(900);
  await at.lateTimers(); // the right button rests 300 ms, then goes down
  await at.runTo(1300);
  await at.finger('pointerup', 120); // stamped early, but handed over only now
  await at.runTo(3000);
  assert.deepEqual(at.sdl(), ['move-1', 'down2', 'up2']);
});
