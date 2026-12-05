// Key input played inside the page, off the harness's timing path. A step's whole key sequence goes to the page as
// one schedule; the page dispatches each key event from its own timers and stamps it with the time it was meant for
// (event.timeStamp, which the client reads as the key's time, SEMANTICS.md #13), as a keyboard's events carry the
// time the key moved. A starved harness process can delay when a sequence starts, never stretch a hold inside it;
// a busy page dispatches late but with the intended stamps, as the browser does for real keys.

// US layout: the character a key types, unshifted and shifted, by KeyboardEvent.code.
const LAYOUT = [
  ['Backquote', '`', '~', 192], ['Digit1', '1', '!', 49], ['Digit2', '2', '@', 50], ['Digit3', '3', '#', 51],
  ['Digit4', '4', '$', 52], ['Digit5', '5', '%', 53], ['Digit6', '6', '^', 54], ['Digit7', '7', '&', 55],
  ['Digit8', '8', '*', 56], ['Digit9', '9', '(', 57], ['Digit0', '0', ')', 48], ['Minus', '-', '_', 189],
  ['Equal', '=', '+', 187], ['BracketLeft', '[', '{', 219], ['BracketRight', ']', '}', 221],
  ['Backslash', '\\', '|', 220], ['Semicolon', ';', ':', 186], ['Quote', "'", '"', 222], ['Comma', ',', '<', 188],
  ['Period', '.', '>', 190], ['Slash', '/', '?', 191], ['Space', ' ', ' ', 32],
  ...'abcdefghijklmnopqrstuvwxyz'.split('').map((c) => [`Key${c.toUpperCase()}`, c, c.toUpperCase(),
    c.toUpperCase().charCodeAt(0)]),
];

// Named keys (Playwright's names, as the flows use them): code, key, keyCode.
const NAMED = {
  Tab: ['Tab', 'Tab', 9], Enter: ['Enter', 'Enter', 13], Escape: ['Escape', 'Escape', 27],
  Backspace: ['Backspace', 'Backspace', 8], Shift: ['ShiftLeft', 'Shift', 16], Control: ['ControlLeft', 'Control', 17],
  Alt: ['AltLeft', 'Alt', 18],
  ArrowLeft: ['ArrowLeft', 'ArrowLeft', 37], ArrowUp: ['ArrowUp', 'ArrowUp', 38],
  ArrowRight: ['ArrowRight', 'ArrowRight', 39], ArrowDown: ['ArrowDown', 'ArrowDown', 40],
  ScrollLock: ['ScrollLock', 'ScrollLock', 145], PrintScreen: ['PrintScreen', 'PrintScreen', 44],
  NumpadDecimal: ['NumpadDecimal', '.', 110],
  ...Object.fromEntries([...Array(12)].map((_, i) => [`F${i + 1}`, [`F${i + 1}`, `F${i + 1}`, 112 + i]])),
  ...Object.fromEntries([...Array(10)].map((_, i) => [`Numpad${i}`, [`Numpad${i}`, String(i), 96 + i]])),
};

/** The key that types `char` on a US keyboard: { code, key, keyCode, shift }. */
function keyForChar(char) {
  for (const [code, plain, shifted, keyCode] of LAYOUT) {
    if (char === plain) return { code, key: plain, keyCode, shift: false };
    if (char === shifted) return { code, key: shifted, keyCode, shift: true };
  }
  throw new Error(`no US key types ${JSON.stringify(char)}`);
}

function keyForName(name) {
  const named = NAMED[name];
  if (named) return { code: named[0], key: named[1], keyCode: named[2], shift: false };
  if (name.length === 1) return keyForChar(name);
  // A letter or digit key by its code (KeyV, Digit1), as a chord names it.
  const typed = LAYOUT.find(([code]) => code === name);
  if (typed) return { code: typed[0], key: typed[1], keyCode: typed[3], shift: false };
  throw new Error(`unknown key ${name}`);
}

// The modifiers a chord may hold (key:Alt+Digit1, key:Control+KeyV), and the event flag each sets.
const MODIFIERS = { Alt: 'alt', Control: 'ctrl', Shift: 'shift' };
const CHORD_STEP_MS = 30;

const SHIFT = { code: 'ShiftLeft', key: 'Shift', keyCode: 16 };

/**
 * The schedule for typing `text`: each key pressed alone (Shift around a shifted one), held `holdMs`, then
 * `gapMs` before the next. With `stallMs`, the page's thread is held that long just before each key-up, which then
 * comes after the stall with its own stamp. With `stepMs`, keys overlap (rolloverSchedule). With `batchMs`, the
 * events reach the page only every batchMs, together, each still stamped with its own time: input held up on its way
 * to the page (a machine under heavy load) while the page's thread runs on. Times are milliseconds from the
 * schedule's start.
 */
export function typeSchedule(text, { holdMs, gapMs, stallMs = 0, stepMs = 0, batchMs = 0 }) {
  const events = stepMs ? rolloverSchedule(text, { holdMs, stepMs }) : pressSchedule(text, { holdMs, gapMs, stallMs });
  if (batchMs) for (const event of events) event.deliverAt = Math.ceil(event.at / batchMs) * batchMs;
  return events;
}

function pressSchedule(text, { holdMs, gapMs, stallMs }) {
  const events = [];
  let at = 0;
  for (const char of text) {
    const key = keyForChar(char);
    if (key.shift) events.push({ at, type: 'keydown', ...SHIFT, shift: true });
    events.push({ at, type: 'keydown', ...key });
    if (stallMs) events.push({ at: at + holdMs - Math.min(50, holdMs), type: 'stall', ms: stallMs });
    events.push({ at: at + holdMs, type: 'keyup', ...key });
    if (key.shift) events.push({ at: at + holdMs, type: 'keyup', ...SHIFT, shift: false });
    at += holdMs + gapMs + stallMs; // the next key starts after a stall, as a person waits on a held machine
  }
  return events;
}

/**
 * A practised typist's schedule: a key goes down every `stepMs` and is held `holdMs` (longer), so each key is still
 * down when the next goes down (rollover). Shift is held through a run of shifted characters: it goes down
 * SHIFT_GAP_MS after the key before the run is up and SHIFT_LEAD_MS before the run's first key, and up SHIFT_GAP_MS
 * after the run's last key is up, SHIFT_GAP_MS before the next key. A key typed twice in a row goes down again
 * REPRESS_GAP_MS after its release. Each key is the only typing key down for 2 * stepMs - holdMs, which is over one
 * 12 ms tick, so the original, polling in real time, typed every key (it types a key only while it is the one
 * typing key down, Sys_keyboard.cpp).
 */
const SHIFT_LEAD_MS = 30;
const SHIFT_GAP_MS = 15;
const REPRESS_GAP_MS = 40;
function rolloverSchedule(text, { holdMs, stepMs }) {
  const events = [];
  const keys = [...text].map(keyForChar);
  let at = 0;
  let lastUp = -Infinity;
  keys.forEach((key, index) => {
    const previous = keys[index - 1];
    const next = keys[index + 1];
    if (previous && previous.code === key.code) at = Math.max(at, lastUp + REPRESS_GAP_MS);
    if (key.shift && !previous?.shift) {
      const shiftDown = Math.max(at - SHIFT_LEAD_MS, lastUp + SHIFT_GAP_MS);
      events.push({ at: shiftDown, type: 'keydown', ...SHIFT, shift: true });
      at = shiftDown + SHIFT_LEAD_MS;
    }
    events.push({ at, type: 'keydown', ...key });
    lastUp = at + holdMs;
    events.push({ at: lastUp, type: 'keyup', ...key });
    at += stepMs;
    if (key.shift && !next?.shift) {
      events.push({ at: lastUp + SHIFT_GAP_MS, type: 'keyup', ...SHIFT, shift: false });
      at = Math.max(at, lastUp + 2 * SHIFT_GAP_MS);
    }
  });
  return events.sort((a, b) => a.at - b.at);
}

/** One named key held `holdMs` (walking, Tab, F11 ...). */
export function keySchedule(name, holdMs) {
  const parts = name.length > 1 ? name.split('+') : [name];
  const key = keyForName(parts.pop());
  if (!parts.length) {
    return [
      { at: 0, type: 'keydown', ...key },
      { at: holdMs, type: 'keyup', ...key },
    ];
  }
  // A chord: the modifiers down first, the key held while they are, then all up in reverse order.
  const flags = Object.fromEntries(parts.map((part) => {
    if (!MODIFIERS[part]) throw new Error(`unknown modifier ${part} in ${name}`);
    return [MODIFIERS[part], true];
  }));
  const down = parts.map((part, i) => ({ at: i * CHORD_STEP_MS, type: 'keydown', ...keyForName(part), ...flags }));
  const pressed = parts.length * CHORD_STEP_MS;
  const up = parts.reverse().map((part, i) => ({ at: pressed + holdMs + (i + 1) * CHORD_STEP_MS, type: 'keyup',
    ...keyForName(part) }));
  return [...down, { at: pressed, type: 'keydown', ...key, ...flags },
    { at: pressed + holdMs, type: 'keyup', ...key, ...flags }, ...up];
}

// Runs in the page: dispatches the schedule on the canvas (the events bubble to the window, where the client's
// listeners are), each at its time (or its delivery time) and stamped with its time. Resolves when the last is out.
function playInPage(events) {
  const canvas = document.getElementById('canvas');
  // The original ignores a Tab for 32 ticks of 12 ms after one moved the focus (Sys_keyboard.cpp, tab_delay), so a
  // person tabbing faster loses the Tab there too. A schedule that starts with a Tab waits until 34 ticks after the
  // last Tab's stamp (2 ticks of margin), so the flows type only what the original accepts.
  const TAB_GAP_MS = 34 * 12;
  let base = performance.now();
  if (events.length && events[0].code === 'Tab' && window.verityLastTab !== undefined) {
    base = Math.max(base, window.verityLastTab + TAB_GAP_MS);
  }
  let index = 0;
  return new Promise((resolve) => {
    const next = () => {
      const due = (item) => base + (item.deliverAt ?? item.at);
    while (index < events.length && performance.now() >= due(events[index])) {
        const item = events[index++];
        if (item.type === 'stall') {
          const end = performance.now() + item.ms;
          while (performance.now() < end) {
            // the page's thread held
          }
          continue;
        }
        const event = new KeyboardEvent(item.type, {
          key: item.key,
          code: item.code,
          shiftKey: Boolean(item.shift),
          altKey: Boolean(item.alt),
          repeat: Boolean(item.repeat),
          ctrlKey: Boolean(item.ctrl),
          bubbles: true,
          cancelable: true,
        });
        const stamp = base + item.at;
        Object.defineProperty(event, 'timeStamp', { value: stamp });
        Object.defineProperty(event, 'keyCode', { value: item.keyCode });
        Object.defineProperty(event, 'which', { value: item.keyCode });
        canvas.dispatchEvent(event);
        if (item.code === 'Tab' && item.type === 'keydown') window.verityLastTab = stamp;
      }
      if (index >= events.length) resolve();
      else setTimeout(next, Math.max(0, due(events[index]) - performance.now()));
    };
    next();
  });
}

/** Plays a schedule in the page and waits until it is done. */
export async function playKeys(page, events) {
  await page.evaluate(playInPage, events);
}
