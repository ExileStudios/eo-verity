// Unit test of client/web/verity-touch.js's touch and typing decisions, with synthetic event times on a fake clock:
// a page that stalls can run the long-press timer before a lift or a move the finger made earlier (a browser may order
// them either way; Safari is not driven here), and what the finger did must still win; each button rests on the
// finger's tile before it goes down; a second tap near the first is the desktop double click; and a typed key is let
// go in the task it went down in. The script runs in a node vm with a stub page (a canvas, a window and a hidden field
// that keep their listeners, timers on a hand-driven clock); the mouse events it gives SDL are read from
// window.verityTouchLog and the key events from what it dispatches on the canvas.
// Run: node --test "tests/e2e/unit/*.test.mjs"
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
  const keys = []; // the key events the script dispatched on the canvas
  const created = [];
  let context = null;
  const element = () => {
    const own = new Map();
    const made = {
      style: {}, value: '', setAttribute() {},
      addEventListener: (type, listener) => own.set(type, [...(own.get(type) ?? []), listener]),
      fire: (type, event = {}) => {
        for (const listener of own.get(type) ?? []) listener({ preventDefault() {}, stopPropagation() {}, ...event });
      },
      focus() { context.document.activeElement = made; },
      blur() {
        if (context.document.activeElement !== made) return;
        context.document.activeElement = null;
        made.fire('blur');
      },
      dispatchEvent(event) {
        if (event instanceof context.KeyboardEvent) {
          keys.push({ type: event.type, key: event.key, shift: event.shiftKey, alt: event.altKey, at: now });
        }
      },
      getBoundingClientRect: () => ({ left: 0, top: 0, width: 640, height: 480 }), setPointerCapture() {},
    };
    created.push(made);
    return made;
  };
  const canvas = element();
  canvas.id = 'canvas';
  context = {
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
  const field = created.find((made) => made.type === 'text'); // the hidden keyboard field

  const flush = () => new Promise((done) => setImmediate(done));
  return {
    // The finger's event, as the browser hands it over now, stamped with the time the finger did it.
    async finger(type, stamp, x = 300, y = 200) {
      const event = { type, pointerType: 'touch', pointerId: 7, target: canvas, clientX: x, clientY: y,
        timeStamp: stamp, preventDefault() {}, stopPropagation() {} };
      for (const listener of listeners.get(type) ?? []) listener(event);
      await flush();
    },
    // A whole tap at `stamp` (down and up), the clock moved there first.
    async tap(stamp, x = 300, y = 200) {
      await this.runTo(stamp);
      await this.finger('pointerdown', stamp, x, y);
      await this.finger('pointerup', stamp, x, y);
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
    // The phone keyboard changed the hidden field's text to `text`.
    async typed(text) {
      field.value = text;
      field.fire('input');
      await flush();
    },
    // A window event (blur, pagehide; verity-edit with its detail).
    windowEvent(type, extra = {}) {
      for (const listener of listeners.get(type) ?? []) listener({ type, ...extra });
    },
    // The game's text boxes as the program sends them (client/web_hooks/EditFocus.cpp), in game pixels.
    boxes(boxes) {
      this.windowEvent('verity-edit', { detail: { boxes } });
    },
    // A key on the phone keyboard, as the hidden field sees it.
    fieldKey(key) {
      field.fire('keydown', { key });
    },
    // The player closing the keyboard with the system's button: the field loses the focus by itself.
    playerClosesKeyboard() {
      field.blur();
    },
    keyboardUp: () => context.document.activeElement === field,
    enterKeyHint: () => field.enterKeyHint,
    controls: () => context.verityKeys,
    // (Array.from of this realm: the page's arrays are another realm's, which deepEqual tells apart.)
    sdl: () => Array.from(context.verityTouchLog, (event) => `${event.type.replace('pointer', '')}${event.button}`),
    // Each mouse event with its time and place.
    sdlAt: () => Array.from(context.verityTouchLog, (event) => [`${event.type.replace('pointer', '')}${event.button}`,
      event.at, event.x, event.y]),
    // The key events ("down a", "up Shift"), and the time each went out.
    keys: () => keys.map((key) => `${key.type.replace('key', '')} ${key.key}${key.shift ? ' +shift' : ''}`
      + `${key.alt ? ' +alt' : ''}`),
    keyTimes: () => keys.map((key) => key.at),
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

test('a tap: the pointer rests 130 ms on the finger before the left button, which goes up 50 ms later', async () => {
  const at = page();
  await at.finger('pointerdown', 0);
  await at.runTo(120);
  await at.finger('pointerup', 120);
  await at.runTo(3000);
  assert.deepEqual(at.sdlAt(), [['move-1', 120, 300, 200], ['down0', 250, 300, 200], ['up0', 300, 300, 200]]);
});

test('a long press: the pointer at 500 ms, the right button 300 ms later, up when the finger lifts', async () => {
  const at = page();
  await at.finger('pointerdown', 0);
  await at.runTo(1000);
  await at.finger('pointerup', 1000);
  await at.runTo(3000);
  assert.deepEqual(at.sdlAt(), [['move-1', 500, 300, 200], ['down2', 800, 300, 200], ['up2', 1000, 300, 200]]);
});

test('a finger kept within 10 px is still a long press; one that moves further is a drag', async () => {
  const still = page();
  await still.finger('pointerdown', 0, 300, 200);
  await still.runTo(200);
  await still.finger('pointermove', 200, 306, 206); // 8.5 px away
  await still.runTo(1000);
  await still.finger('pointerup', 1000, 306, 206);
  await still.runTo(3000);
  assert.deepEqual(still.sdl(), ['move-1', 'down2', 'up2']);

  const moved = page();
  await moved.finger('pointerdown', 0, 300, 200);
  await moved.runTo(200);
  await moved.finger('pointermove', 200, 311, 200);
  await moved.runTo(400);
  await moved.finger('pointermove', 400, 340, 210);
  await moved.finger('pointerup', 400, 340, 210);
  await moved.runTo(3000);
  // The press where the finger went down, after the rest; then the finger's path with the button held.
  assert.deepEqual(moved.sdlAt(), [['move-1', 200, 300, 200], ['down0', 330, 300, 200], ['move-1', 330, 311, 200],
    ['move-1', 400, 340, 210], ['up0', 400, 340, 210]]);
});

test('a second tap within 500 ms and 24 px lands where the first did; a later or farther one where it is', async () => {
  const places = (log) => log.filter(([event]) => event === 'down0').map(([, , x, y]) => [x, y]);
  const near = page();
  await near.tap(0, 300, 200);
  await near.tap(400, 315, 210); // 18 px away, 400 ms later
  await near.tap(800, 330, 220); // a third tap starts a new pair: its own place
  await near.runTo(3000);
  assert.deepEqual(places(near.sdlAt()), [[300, 200], [300, 200], [330, 220]]);

  const late = page();
  await late.tap(0, 300, 200);
  await late.tap(501, 305, 200);
  await late.runTo(3000);
  assert.deepEqual(places(late.sdlAt()), [[300, 200], [305, 200]]);

  const far = page();
  await far.tap(0, 300, 200);
  await far.tap(100, 325, 200);
  await far.runTo(3000);
  assert.deepEqual(places(far.sdlAt()), [[300, 200], [325, 200]]);
});

test('a typed key goes up in the task it went down in, the next 40 ms later; Shift wraps a capital', async () => {
  const at = page();
  await at.typed('aB');
  await at.runTo(1000);
  assert.deepEqual(at.keys(), ['down a', 'up a', 'down Shift +shift', 'down B +shift', 'up B +shift', 'up Shift']);
  assert.deepEqual(at.keyTimes(), [0, 0, 40, 40, 40, 40]);
});

test('a page that stalls after a keydown still has the key up at once, never held through the stall', async () => {
  const at = page();
  await at.typed('t');
  at.stall(700); // a long task right after the key went down
  await at.typed('te');
  await at.runTo(2000);
  assert.deepEqual(at.keys(), ['down t', 'up t', 'down e', 'up e']);
  const times = at.keyTimes();
  assert.equal(times[1] - times[0], 0);
  assert.equal(times[3] - times[2], 0);
});

test('Backspaces for removed text, keys for added text; characters no US key types are dropped', async () => {
  const at = page();
  await at.typed('ab');
  await at.typed('ac'); // a suggestion replaced the last letter
  await at.typed('acé!'); // an accented letter has no US key; '!' is Shift+1
  await at.runTo(2000);
  assert.deepEqual(at.keys().filter((key) => key.startsWith('down')),
    ['down a', 'down b', 'down Backspace', 'down c', 'down Shift +shift', 'down ! +shift']);
});

test('two Tabs go 408 ms apart (34 of the 12 ms ticks), as the original ignores a quicker one', async () => {
  const at = page();
  at.controls().press('Tab');
  at.controls().press('Tab');
  await at.runTo(2000);
  const times = at.keyTimes();
  const downs = at.keys().flatMap((key, i) => (key === 'down Tab' ? [times[i]] : []));
  assert.deepEqual(downs, [0, 408]);
});

test('an Alt shortcut: Alt goes down before the letter and up after it; Shift likewise', async () => {
  const at = page();
  at.controls().press('KeyP', { alt: true });
  at.controls().press('F1', { shift: true });
  await at.runTo(1000);
  assert.deepEqual(at.keys(), ['down Alt +alt', 'down p +alt', 'up p +alt', 'up Alt',
    'down Shift +shift', 'down F1 +shift', 'up F1 +shift', 'up Shift']);
});

test('a held control key goes up when the page is put away, and only once', async () => {
  const at = page();
  at.controls().hold('ArrowUp');
  at.controls().hold('ArrowUp'); // held already: nothing more
  at.windowEvent('blur');
  assert.deepEqual(at.keys(), ['down ArrowUp', 'up ArrowUp']);
  at.controls().release('ArrowUp'); // let go already: nothing more
  assert.deepEqual(at.keys(), ['down ArrowUp', 'up ArrowUp']);
});

test('a tap right after typing waits until the typed keys are in', async () => {
  const at = page();
  await at.typed('abc');
  await at.finger('pointerdown', 0);
  await at.finger('pointerup', 0);
  await at.runTo(2000);
  const lastKey = Math.max(...at.keyTimes());
  assert.equal(lastKey, 80);
  const [[event, time]] = at.sdlAt();
  assert.equal(event, 'move-1');
  assert.ok(time >= lastKey + 40, `the tap's pointer at ${time} ms, the last key at ${lastKey} ms`);
});

// The login form's two boxes and the chat line (Sys_edits.h ids; places as the forms add them).
const ACCOUNT = { id: 1, x: 402, y: 315, width: 141, height: 20 };
const PASSWORD = { id: 2, x: 402, y: 351, width: 141, height: 20 };
const CHAT = { id: 11, x: 120, y: 440, width: 400, height: 16 };
const focused = (box) => ({ ...box, focused: true });

test('the keyboard opens when a box takes the focus and closes when the focus leaves every box', async () => {
  const at = page();
  assert.equal(at.keyboardUp(), false);
  at.boxes([focused(ACCOUNT), PASSWORD]);
  assert.equal(at.keyboardUp(), true);
  assert.equal(at.enterKeyHint(), 'next');
  at.boxes([ACCOUNT, focused(PASSWORD)]);
  assert.equal(at.keyboardUp(), true);
  assert.equal(at.enterKeyHint(), 'go');
  at.boxes([]);
  assert.equal(at.keyboardUp(), false);
});

test("Next on the login form's account name is the original's Tab; Enter on the password is Enter", async () => {
  const at = page();
  at.boxes([focused(ACCOUNT), PASSWORD]);
  at.fieldKey('Enter');
  at.boxes([ACCOUNT, focused(PASSWORD)]);
  at.fieldKey('Enter');
  await at.runTo(2000);
  assert.deepEqual(at.keys().filter((key) => key.startsWith('down')), ['down Tab', 'down Enter']);
});

test('the chat line has the keyboard only when asked for, and Enter says the line and puts it away', async () => {
  const at = page();
  at.boxes([focused(CHAT)]);
  assert.equal(at.keyboardUp(), false);
  assert.equal(at.enterKeyHint(), 'send');
  await at.tap(0, 200, 448); // on the chat line
  assert.equal(at.keyboardUp(), true);
  at.fieldKey('Enter');
  assert.equal(at.keyboardUp(), false);
  at.controls().chat(); // the Chat control
  assert.equal(at.keyboardUp(), true);
  await at.tap(1000, 300, 100); // a tap in the game, off every box
  assert.equal(at.keyboardUp(), false);
});

test('a keyboard the player put away stays away until a box is tapped; the page put away closes it', async () => {
  const at = page();
  at.boxes([focused(ACCOUNT), PASSWORD]);
  at.playerClosesKeyboard();
  at.boxes([focused(ACCOUNT), PASSWORD]); // the same focus again: still away
  assert.equal(at.keyboardUp(), false);
  await at.tap(0, 450, 360); // on the password box
  assert.equal(at.keyboardUp(), true);
  at.windowEvent('pagehide');
  assert.equal(at.keyboardUp(), false);
  at.controls().dismiss(); // another control: nothing to put away
  assert.equal(at.keyboardUp(), false);
});
