// Unit test of the browser host's waits (platform/src/host/SdlHost.cpp: WaitForWake and YieldToPage, the JavaScript
// of their EM_ASYNC_JS), on a clock that moves only when the test says, as a hidden page's throttled timers do: a
// WebSocket message (the transport's WakeTheLoop calls Module.verityWake) must end every wait of the application loop
// without a timer, or the game reads none of the messages a hidden page receives until the browser next runs a timer,
// once a minute under Chrome's intensive throttling (the author on eshost, Dec 8 2026: the keep-alive unanswered, the
// session closed by the server, the backlog all at once).
// Run: node --test "tests/e2e/unit/*.test.mjs"
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

// VERITY_HOST_SOURCE: another copy of SdlHost.cpp to test (an older one, to see the tests fail on it).
const HOST = process.env.VERITY_HOST_SOURCE
  ?? resolve(dirname(fileURLToPath(import.meta.url)), '../../../platform/src/host/SdlHost.cpp');
const SOURCE = readFileSync(HOST, 'utf8');

// The body and parameter names of one EM_ASYNC_JS function of SdlHost.cpp.
function asyncJs(name) {
  const match = new RegExp(`EM_ASYNC_JS\\(void, ${name}, \\(([^)]*)\\), \\{\\n([\\s\\S]*?)\\n\\}\\);`).exec(SOURCE);
  assert.ok(match, `${name} not found in SdlHost.cpp`);
  const params = match[1].split(',').map((p) => p.trim().split(/\s+/).pop()).filter(Boolean);
  return { params, body: match[2] };
}

// A page whose timers and animation frames run only when the test calls run(); hidden or shown.
function page({ hidden }) {
  const timers = new Map();
  let nextId = 1;
  const context = {
    Module: { verityPresenting: false },
    performance: { now: () => 0 },
    document: { hidden },
    setTimeout: (run, ms) => {
      const id = nextId++;
      timers.set(id, { run, ms });
      return id;
    },
    clearTimeout: (id) => timers.delete(id),
    requestAnimationFrame: (run) => {
      const id = nextId++;
      timers.set(id, { run, ms: 0, frame: true });
      return id;
    },
    cancelAnimationFrame: (id) => timers.delete(id),
  };
  vm.createContext(context);
  const call = (name, ...args) => {
    const { params, body } = asyncJs(name);
    const fn = vm.runInContext(`(async (${params.join(', ')}) => {\n${body}\n})`, context);
    let done = false;
    const promise = fn(...args).then(() => {
      done = true;
    });
    return { promise, done: () => done };
  };
  // The browser runs every timer that is waiting (a throttled page's next wake-up).
  const runTimers = () => {
    const due = [...timers.entries()];
    timers.clear();
    for (const [, timer] of due) timer.run();
  };
  // A WebSocket message arrives: WebSocketTransport.cpp's WakeTheLoop.
  const message = () => {
    if (context.Module.verityWake) context.Module.verityWake();
  };
  return { context, call, runTimers, message, timers };
}

const settle = () => new Promise((done) => setImmediate(done));

test('a hidden page takes no turn after a late wait: the messages it received are read at once', async () => {
  const p = page({ hidden: true });
  const turn = p.call('YieldToPage');
  await settle();
  assert.equal(turn.done(), true, 'YieldToPage waited on a timer in a hidden page');
  assert.equal(p.timers.size, 0);
});

test('a shown page\'s turn ends with a message, before the browser runs its timer', async () => {
  const p = page({ hidden: false });
  const turn = p.call('YieldToPage');
  await settle();
  assert.equal(turn.done(), false, 'the turn is a turn of the page: it waits for its timer or a wake');
  assert.equal(typeof p.context.Module.verityWake, 'function', 'nothing could end the turn early');
  p.message();
  await settle();
  assert.equal(turn.done(), true, 'a WebSocket message did not end the turn');
  assert.equal(p.context.Module.verityWake, null);
  assert.equal(p.timers.size, 0, 'the turn\'s timer was left running');
});

test('a shown page\'s turn still ends by its timer when nothing arrives', async () => {
  const p = page({ hidden: false });
  const turn = p.call('YieldToPage');
  await settle();
  p.runTimers();
  await settle();
  assert.equal(turn.done(), true);
  assert.equal(p.context.Module.verityWake, null);
});

test('the loop\'s wait for a message ends with a message while its timers are held (a throttled page)', async () => {
  const p = page({ hidden: true });
  p.context.Module.verityPresenting = true;
  p.context.Module.verityFrame = { serial: 2 };
  p.context.Module.verityShownSerial = 1; // the frame drawn last is not on the screen: a hidden page shows none
  p.context.Module.verityWakeSoon = () => p.message();
  const wait = p.call('WaitForWake', 1, 1, 0);
  await settle();
  assert.equal(wait.done(), false);
  p.message();
  await settle();
  assert.equal(wait.done(), true, 'a WebSocket message did not end the loop\'s wait');
  // The pass after it: the wait ended late (by the message, long after its timer was due), so it yields; a hidden
  // page goes straight on to the pass that reads the message.
  const turn = p.call('YieldToPage');
  await settle();
  assert.equal(turn.done(), true);
});
