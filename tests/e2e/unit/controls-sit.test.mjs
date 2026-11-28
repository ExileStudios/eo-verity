// Unit test of client/web/verity-controls.js's Sit control: its label follows the game's verity-sit event
// (client/web_hooks/SitState.cpp), Stand while the own character sits and Sit otherwise, and a tap changes nothing but
// sends F11 (the original toggles sitting on it, and only the server's reply changes the state). The script runs in a
// node vm with a stub page: elements that keep their listeners, a window whose events the test fires, and
// window.verityKeys recording what the controls send.
// Run: node --test "tests/e2e/unit/*.test.mjs"
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

const SCRIPT = resolve(dirname(fileURLToPath(import.meta.url)), '../../../client/web/verity-controls.js');
const SOURCE = readFileSync(SCRIPT, 'utf8');

// A page with verity-controls.js loaded; the site is 0.0.28 (no veritySite).
function page() {
  const listeners = new Map(); // window event type -> [listener]
  const sent = [];
  const element = (tag) => {
    const own = new Map();
    const classes = new Set();
    const made = {
      tagName: tag.toUpperCase(), style: { setProperty() {} }, dataset: {}, children: [], hidden: false,
      textContent: '',
      classList: { add: (name) => classes.add(name), remove: (name) => classes.delete(name),
        contains: (name) => classes.has(name) },
      setAttribute() {},
      appendChild: (child) => made.children.push(child),
      replaceChildren: (...children) => {
        made.children = children;
      },
      addEventListener: (type, listener) => own.set(type, [...(own.get(type) ?? []), listener]),
      fire: (type, event = {}) => {
        for (const listener of own.get(type) ?? []) {
          listener({ preventDefault() {}, stopPropagation() {}, pointerId: 1, ...event });
        }
      },
      getBoundingClientRect: () => ({ left: 0, top: 0, width: 64, height: 64 }),
    };
    return made;
  };
  const start = element('div');
  start.hidden = true; // the game runs
  const body = element('body');
  const context = {
    matchMedia: () => ({ matches: true }),
    setTimeout: () => 0,
    clearTimeout() {},
    navigator: {},
    document: {
      readyState: 'complete', body, createElement: element, getElementById: () => start, addEventListener() {},
      visibilityState: 'visible',
    },
    MutationObserver: class { observe() {} },
    addEventListener: (type, listener) => listeners.set(type, [...(listeners.get(type) ?? []), listener]),
    verityKeys: {
      press: (name, options) => sent.push({ name, ...options }), hold() {}, release() {}, dismiss() {}, chat() {},
    },
  };
  context.window = context;
  context.self = context;
  vm.createContext(context);
  vm.runInContext(SOURCE, context);
  const root = body.children.find((child) => child.id === 'controls');
  const actions = root.children.find((child) => child.className === 'actions');
  const control = (id) => actions.children.find((child) => child.dataset.control === id);
  const fire = (type, detail) => {
    for (const listener of listeners.get(type) ?? []) listener({ type, detail });
  };
  return { control, fire, sent };
}

test('the Sit control reads Sit until the game says she sits', () => {
  const { control } = page();
  assert.equal(control('sit').textContent, 'Sit');
});

test('the label follows the game: Stand while sitting, Sit once she stands', () => {
  const { control, fire } = page();
  fire('verity-sit', { sitting: true });
  assert.equal(control('sit').textContent, 'Stand');
  fire('verity-sit', { sitting: true });
  assert.equal(control('sit').textContent, 'Stand');
  fire('verity-sit', { sitting: false });
  assert.equal(control('sit').textContent, 'Sit');
});

test('a tap sends F11 and leaves the label to the game', () => {
  const { control, fire, sent } = page();
  control('sit').fire('click');
  assert.deepEqual(sent.map((key) => key.name), ['F11']);
  assert.equal(control('sit').textContent, 'Sit'); // a sit the server refuses never shows Stand
  fire('verity-sit', { sitting: true });
  control('sit').fire('click');
  assert.deepEqual(sent.map((key) => key.name), ['F11', 'F11']); // standing up is the same key
  assert.equal(control('sit').textContent, 'Stand');
});

test('the label is kept while another page of controls is shown', () => {
  const { control, fire } = page();
  control('emotes').fire('click');
  fire('verity-sit', { sitting: true });
  const back = control('back');
  back.fire('click');
  assert.equal(control('sit').textContent, 'Stand');
});
