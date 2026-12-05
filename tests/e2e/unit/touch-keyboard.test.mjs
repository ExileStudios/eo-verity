// Unit test of client/web/verity-touch.js's phone keyboard after a lost connection and through a turn of the phone
// (A-LOGINRETYPE). A phone shows its keyboard only when the hidden field takes the focus afresh, so a field that kept
// its focus while the phone hid the keyboard shows nothing; these tests count the field's fresh focuses (each one a
// keyboard a phone would show) instead of reading the focus alone, as the browser harness (mobile.mjs) does. The
// script runs in a node vm with a stub page: a canvas, a window, a visual viewport that the test resizes (an
// on-screen keyboard, a turn), and the hidden field, which counts its focuses.
// Run: node --test "tests/e2e/unit/*.test.mjs"
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

const SCRIPT = resolve(dirname(fileURLToPath(import.meta.url)), '../../../client/web/verity-touch.js');
const SOURCE = readFileSync(SCRIPT, 'utf8');

// K's boxes (client/game-0.3.29k/Packetcontrols.cpp, the login form after a connection; the chat line).
const ACCOUNT = { id: 1, x: 402, y: 309, width: 141, height: 20 };
const PASSWORD = { id: 2, x: 402, y: 340, width: 141, height: 20 };
const CHAT = { id: 11, x: 120, y: 309, width: 470, height: 20 };
const focusedOn = (focused, ...list) => list.map((box) => ({ ...box, focused: box.id === focused }));

// A landscape phone: 915 x 412 CSS pixels, its keyboard 220 high.
const WIDE = 915;
const SHORT = 412;
const KEYBOARD = 220;

function page() {
  let now = 0;
  let nextId = 1;
  const timers = new Map();
  const listeners = new Map();
  const viewportListeners = [];
  const created = [];
  const sdlKeys = [];
  let context = null;
  const rect = { left: 0, top: 0, width: 640, height: 480 }; // the game's rectangle on the screen
  const element = () => {
    const own = new Map();
    const made = {
      style: {}, value: '', focuses: 0, setAttribute() {},
      addEventListener: (type, listener) => own.set(type, [...(own.get(type) ?? []), listener]),
      fire: (type, event = {}) => {
        for (const listener of own.get(type) ?? []) listener({ preventDefault() {}, stopPropagation() {}, ...event });
      },
      focus() {
        if (context.document.activeElement === made) return; // a field that has the focus takes none afresh
        context.document.activeElement?.blur();
        context.document.activeElement = made;
        made.focuses += 1;
      },
      blur() {
        if (context.document.activeElement !== made) return;
        context.document.activeElement = null;
        made.fire('blur');
      },
      dispatchEvent(event) {
        if (event instanceof context.KeyboardEvent) {
          sdlKeys.push(`${event.type.replace('key', '')} ${event.key}`);
        }
      },
      getBoundingClientRect: () => ({ ...rect }), setPointerCapture() {},
    };
    created.push(made);
    return made;
  };
  const canvas = element();
  canvas.id = 'canvas';
  const visualViewport = {
    width: WIDE, height: SHORT, offsetLeft: 0, offsetTop: 0,
    addEventListener: (type, listener) => viewportListeners.push(listener),
  };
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
    visualViewport,
    innerWidth: WIDE,
    innerHeight: SHORT,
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
  const field = created.find((made) => made.type === 'text');
  const flush = () => new Promise((done) => setImmediate(done));

  const at = {
    field,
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
    // A tap on the game at game pixel x, y (the canvas is 640 x 480 CSS pixels, at 0, 0 until it is moved);
    // `meanwhile` runs once the finger has lifted, before the mouse events' waits are over.
    async tap(x, y, meanwhile = () => {}) {
      for (const type of ['pointerdown', 'pointerup']) {
        const event = { type, pointerType: 'touch', pointerId: 7, target: canvas, clientX: x, clientY: y,
          timeStamp: now, preventDefault() {}, stopPropagation() {} };
        for (const listener of listeners.get(type) ?? []) listener(event);
        await flush();
      }
      meanwhile();
      await at.runTo(now + 1000);
    },
    boxes(list) {
      for (const listener of listeners.get('verity-edit') ?? []) listener({ detail: { caret: true, boxes: list } });
    },
    // The visible area changed (the keyboard shown or hidden, the phone turned).
    viewport(width, height) {
      Object.assign(visualViewport, { width, height });
      for (const listener of viewportListeners) listener();
    },
    async typed(text) {
      field.value = text;
      field.fire('input');
      await at.runTo(now + 2000);
    },
    // The game moved on the screen (the page lifts it above the phone keyboard).
    moveGame(top) {
      rect.top = top;
    },
    // The mouse events SDL got: type and button, and the screen point.
    sdlAt: () => Array.from(context.verityTouchLog, (event) => [`${event.type.replace('pointer', '')}${event.button}`,
      event.x, event.y]),
    up: () => context.document.activeElement === field,
    sdlKeys: () => [...sdlKeys],
  };
  return at;
}

test('a turn with the keyboard up keeps it up, and the back key still puts it away after the turn', async () => {
  const at = page();
  at.boxes(focusedOn(1, ACCOUNT, PASSWORD));
  await at.tap(470, 314);
  assert.ok(at.up());
  at.viewport(WIDE, SHORT - KEYBOARD); // the keyboard shows
  at.viewport(SHORT, WIDE - KEYBOARD); // the phone turned, the keyboard still up
  assert.ok(at.up(), 'a turn is not the keyboard going');
  at.viewport(WIDE, SHORT - KEYBOARD); // and back
  assert.ok(at.up(), 'nor is a turn back');
  at.viewport(WIDE, SHORT); // the back key: the keyboard hidden, the field still focused
  assert.ok(!at.up(), 'the back key puts it away');
  await at.tap(470, 345);
  assert.ok(at.up(), 'a tap on Password brings it back');
});

test('a turn with the keyboard up to a width not seen yet keeps it up; the back key there puts it away', async () => {
  const at = page();
  at.boxes(focusedOn(1, ACCOUNT, PASSWORD));
  await at.tap(470, 314);
  at.viewport(WIDE, SHORT - KEYBOARD);
  at.viewport(SHORT, WIDE - 300); // first time portrait, the keyboard up
  assert.ok(at.up());
  at.viewport(SHORT, WIDE); // the keyboard hidden: the area grows, now known as the whole height
  at.viewport(SHORT, WIDE - 300); // a tap brought it back
  assert.ok(at.up());
  at.viewport(SHORT, WIDE);
  assert.ok(!at.up(), 'the back key at the new width puts it away');
});

test('the login form after a lost connection takes the field afresh, though the field kept the focus', async () => {
  const at = page();
  // In game: the chat line asked for, the keyboard up (the Chat control's tap).
  at.boxes(focusedOn(11, CHAT));
  await at.tap(300, 315);
  assert.ok(at.up());
  const before = at.field.focuses;
  await at.typed('hello');
  // The connection lost: the game's box over the chat line, then OK (Logout) and Play Game in one pass each, and
  // the phone hid its keyboard meanwhile with no word to the page (the field kept the focus). Here the login form
  // replaces the chat line in one report.
  at.boxes(focusedOn(1, ACCOUNT, PASSWORD));
  assert.ok(at.up());
  assert.equal(at.field.focuses, before + 1, 'the form takes the field afresh: a phone shows its keyboard');
  assert.equal(at.field.value, '', 'the chat line\'s text is not the login form\'s');
  const keysBefore = at.sdlKeys().length;
  await at.typed('tester');
  assert.deepEqual(at.sdlKeys().slice(keysBefore).filter((key) => key.startsWith('down')),
    ['down t', 'down e', 'down s', 'down t', 'down e', 'down r'], 'the whole name is typed, none of "hello" removed');
});

test('a tap on each login box gives the field afresh, after the box OK and Play Game', async () => {
  const at = page();
  at.boxes(focusedOn(11, CHAT));
  await at.tap(300, 315);
  at.boxes(focusedOn(11, CHAT)); // the lost-connection box: the chat line stays under it
  await at.tap(418, 197); // its OK: the keyboard goes
  assert.ok(!at.up());
  at.boxes([]); // the menu
  await at.tap(115, 340); // Play Game
  at.boxes(focusedOn(1, ACCOUNT, PASSWORD));
  const shown = at.field.focuses;
  await at.tap(470, 314);
  assert.ok(at.up());
  assert.ok(at.field.focuses > shown, 'a tap on the account box: a fresh focus');
  const tapped = at.field.focuses;
  await at.tap(470, 345);
  assert.ok(at.field.focuses > tapped, 'a tap on Password: a fresh focus');
});

test('a tap on a box lands on it though the keyboard it opens lifts the game before the button goes down', async () => {
  const at = page();
  at.boxes(focusedOn(1, ACCOUNT, PASSWORD));
  // The keyboard is down; a tap on Password opens it, and the page lifts the game 220 px within the button's rest.
  await at.tap(470, 345, () => at.moveGame(-220));
  assert.ok(at.up());
  // The pointer went to the finger at once, before the lift; the button, after its rest, where the lifted game has
  // the finger's pixel now (before: at the finger's old screen point, 220 game px below Password).
  assert.deepEqual(at.sdlAt(), [['move-1', 470, 345], ['down0', 470, 125], ['up0', 470, 125]]);
});
