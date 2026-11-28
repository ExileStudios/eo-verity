// Touch devices only: the original's keyboard as on-screen controls, in the bands beside (or below) the game picture
// that verity-present.js keeps for them (window.verityRegions().controls), never over the picture.
//
// - Left: a movement pad. The finger's side of its centre holds that arrow key down, one at a time, as the arrow keys
//   walk in the original; sliding to another side lets the first go before the next goes down.
// - Right: Attack (Ctrl, held while touched; the largest button), Sit (F11, which the original toggles; it reads Stand
//   while the own character sits, on the floor or on a chair, as the game holds it: the program's verity-sit event,
//   client/web_hooks/SitState.cpp, which follows the server's replies, not the tap), Chat (the keyboard on the chat
//   line, verity-touch.js), Refresh (F12), and two pages in the same place: Spells (F1 to F8 on a tap; held 500 ms,
//   Shift with it, the original's way to the second row of the spell bar) and Emotes (the number pad keys; Drunk has
//   no key in the original and none here).
// - 0.3.29K (the site's client.version): the F keys are its hotkey bar (F1 to F8, held for Shift: the second row,
//   Sys_keyboard.cpp, as the spell bar's in 0.0.28), so the page is named Hotkeys; and a More page holds the keys
//   0.3.29K added that no tap on the game reaches: Map (Tab toggles the minimap), Esc (closes the open popup), and its
//   Alt shortcuts (Alt+P the paperdoll, Alt+H the hotkey window, Alt+Q the quest progress, Alt+E every game bar's
//   text, Alt+F status, Alt+G group, Alt+I inventory, Alt+S spells, Alt+A skills, Alt+W players, Alt+O settings).
//   Its Alt+0 to Alt+9 emotes are the number pad's emotes, which the Emote page sends.
// Every control sends only a key the original reads (window.verityKeys, verity-touch.js). The controls look like the
// game's own buttons (bevelled brown boxes in the colours of its frame and panels, white outlined italic labels; see
// index.html), at least 56 px and 70% opaque, shown once the game runs, laid out again on every layout change (a
// turn, the keyboard opening), and left out when their band is too small for them. Every control but Chat puts the
// phone keyboard away; a control held while the page is put away (another app, a locked screen) lets go then.
'use strict';

(function () {
  if (!matchMedia('(pointer: coarse)').matches) return;

  const MARGIN_PX = 6;
  const CELL_MAX_PX = 64;
  const CELL_MIN_PX = 56; // a finger's target: no control is smaller
  const LABEL_MIN_PX = 9;
  const GAP_PX = 4; // between buttons (index.html, --gap)
  const PAD_FRAME_PX = 2;
  const DEAD_ZONE = 0.2; // of the pad's radius: the centre holds nothing
  const LONG_PRESS_MS = 500; // as a long press on the game (verity-touch.js)

  const EMOTES = [
    ['Happy', 'Numpad1'], ['Depressed', 'Numpad2'], ['Sad', 'Numpad3'], ['Angry', 'Numpad4'],
    ['Confused', 'Numpad5'], ['Surprised', 'Numpad6'], ['Hearts', 'Numpad7'], ['Moon', 'Numpad8'],
    ['Suicidal', 'Numpad9'], ['Playful', 'Numpad0'], ['Embarrassed', 'NumpadDecimal'],
  ];
  // 0.3.29K's More page: label, key, with Alt (Sys_keyboard.cpp HandleGameKeys).
  const K_MORE = [
    ['Map', 'Tab', false], ['Esc', 'Escape', false], ['Paperdoll', 'KeyP', true], ['Hotkeys', 'KeyH', true],
    ['Quests', 'KeyQ', true], ['Bars', 'KeyE', true], ['Status', 'KeyF', true], ['Group', 'KeyG', true],
    ['Inventory', 'KeyI', true], ['Spells', 'KeyS', true], ['Skills', 'KeyA', true], ['Players', 'KeyW', true],
    ['Settings', 'KeyO', true],
  ];
  const keys = window.verityKeys;

  const root = document.createElement('div');
  root.id = 'controls';
  root.setAttribute('aria-label', 'Game controls');
  document.body.appendChild(root);

  // The pad: four arms around an empty centre.
  const pad = document.createElement('div');
  pad.className = 'pad';
  pad.dataset.control = 'pad';
  const ARMS = { ArrowUp: '▲', ArrowLeft: '◀', ArrowRight: '▶', ArrowDown: '▼' };
  const arms = {};
  for (const [name, glyph] of Object.entries(ARMS)) {
    const arm = document.createElement('span');
    arm.className = `arm ${name}`;
    arm.textContent = glyph;
    arms[name] = arm;
    pad.appendChild(arm);
  }
  root.appendChild(pad);

  let padFinger = null;
  let padKey = null;
  function padDirection(event) {
    const rect = pad.getBoundingClientRect();
    const dx = event.clientX - (rect.left + rect.width / 2);
    const dy = event.clientY - (rect.top + rect.height / 2);
    if (Math.hypot(dx, dy) < (DEAD_ZONE * rect.width) / 2) return null;
    if (Math.abs(dx) > Math.abs(dy)) return dx < 0 ? 'ArrowLeft' : 'ArrowRight';
    return dy < 0 ? 'ArrowUp' : 'ArrowDown';
  }
  function steer(name) {
    if (name === padKey) return;
    if (padKey) {
      keys.release(padKey);
      arms[padKey].classList.remove('on');
    }
    padKey = name;
    if (name) {
      keys.hold(name);
      arms[name].classList.add('on');
    }
  }
  pad.addEventListener('pointerdown', (event) => {
    event.preventDefault();
    keys.dismiss();
    if (padFinger !== null) return;
    padFinger = event.pointerId;
    pad.setPointerCapture?.(event.pointerId);
    steer(padDirection(event));
  });
  pad.addEventListener('pointermove', (event) => {
    if (event.pointerId === padFinger) steer(padDirection(event));
  });
  function padLetGo() {
    padFinger = null;
    steer(null);
  }
  for (const type of ['pointerup', 'pointercancel', 'lostpointercapture']) {
    pad.addEventListener(type, (event) => {
      if (event.pointerId === padFinger) padLetGo();
    });
  }
  // Whatever lets go of the page lets go of the controls (their fingers' ups never come): see letGoAll below.
  const letGoes = [padLetGo];

  // The buttons, on pages that take turns in the right band.
  const actions = document.createElement('div');
  actions.className = 'actions';
  root.appendChild(actions);
  const pages = {};
  let page = 'main';

  function button(pageName, id, label, { big = false } = {}) {
    const element = document.createElement('button');
    element.type = 'button';
    element.textContent = label;
    element.dataset.control = id;
    if (big) element.classList.add('big');
    // A control never takes the focus (the keyboard field keeps it while typing), and all but Chat put the keyboard
    // away (a phone may show it again for any tap while the field has the focus).
    element.addEventListener('pointerdown', (event) => {
      event.preventDefault();
      if (id !== 'chat') keys.dismiss();
    });
    (pages[pageName] ??= []).push(element);
    return element;
  }
  function onTap(element, action) {
    element.addEventListener('click', action);
    return element;
  }
  // A held control: its key is down from the touch until the finger lifts.
  function onHold(element, name) {
    let finger = null;
    element.addEventListener('pointerdown', (event) => {
      if (finger !== null) return;
      finger = event.pointerId;
      element.setPointerCapture?.(event.pointerId);
      element.classList.add('on');
      keys.hold(name);
    });
    function letGo() {
      if (finger === null) return;
      finger = null;
      element.classList.remove('on');
      keys.release(name);
    }
    for (const type of ['pointerup', 'pointercancel', 'lostpointercapture']) {
      element.addEventListener(type, (event) => {
        if (event.pointerId === finger) letGo();
      });
    }
    letGoes.push(letGo);
    return element;
  }
  // A spell key: F1 to F8 on a tap; held LONG_PRESS_MS, Shift with it (the second row of the spell bar,
  // Sys_keyboard.cpp), sent when the time is up.
  function onSpell(element, name) {
    let timer = null;
    let shifted = false;
    const stop = () => {
      clearTimeout(timer);
      timer = null;
      element.classList.remove('on');
    };
    element.addEventListener('pointerdown', () => {
      stop();
      shifted = false;
      timer = setTimeout(() => {
        stop();
        shifted = true;
        navigator.vibrate?.(15);
        keys.press(name, { shift: true });
      }, LONG_PRESS_MS);
      element.classList.add('on');
    });
    for (const type of ['pointercancel', 'lostpointercapture']) element.addEventListener(type, stop);
    element.addEventListener('click', () => {
      stop();
      if (!shifted) keys.press(name);
      shifted = false;
    });
    letGoes.push(() => {
      stop();
      shifted = false;
    });
    return element;
  }
  function show(name) {
    page = name;
    actions.replaceChildren(...pages[name]);
    actions.dataset.page = name;
    layout();
  }

  const spellsButton = onTap(button('main', 'spells', 'Spells'), () => show('spells'));
  onTap(button('main', 'emotes', 'Emote'), () => show('emotes'));
  onTap(button('main', 'chat', 'Chat'), () => keys.chat());
  const sitButton = onTap(button('main', 'sit', 'Sit'), () => keys.press('F11'));
  onHold(button('main', 'attack', 'Attack', { big: true }), 'Control');
  onTap(button('main', 'refresh', 'Refresh'), () => keys.press('F12'));

  for (let i = 1; i <= 8; i += 1) {
    const spell = onSpell(button('spells', `F${i}`, `F${i}`), `F${i}`);
    spell.title = `F${i}; hold for Shift+F${i}`;
  }
  onTap(button('spells', 'back', 'Back'), () => show('main'));

  for (const [label, name] of EMOTES) {
    onTap(button('emotes', `emote-${label.toLowerCase()}`, label), () => {
      keys.press(name);
      show('main');
    });
  }
  onTap(button('emotes', 'back', 'Back'), () => show('main'));

  // 0.3.29K's page and its button on the main page, once the site's settings say it is the client (verity-site.js).
  for (const [label, name, alt] of K_MORE) {
    const id = `more-${label.toLowerCase()}`;
    onTap(button('more', id, label), () => {
      keys.press(name, { alt });
      show('main');
    });
  }
  onTap(button('more', 'back', 'Back'), () => show('main'));
  const moreButton = onTap(button('main', 'more', 'More'), () => show('more'));
  pages.main.pop();
  // verity-site.js runs after this file: its promise is there once the document is parsed.
  const parsed = document.readyState === 'loading'
    ? new Promise((resolve) => document.addEventListener('DOMContentLoaded', resolve, { once: true }))
    : Promise.resolve();
  parsed.then(() => window.veritySite).then((site) => {
    if (site?.client?.version !== '0.3.29k') return;
    spellsButton.textContent = 'Hotkeys';
    pages.main.push(moreButton);
    show(page);
  }).catch(() => {});

  // Placed in the bands on every layout change: the pad in the left band, the buttons (three columns) in the right,
  // each cell as large as the band allows from CELL_MIN_PX up to CELL_MAX_PX, centred beside the picture or at the top
  // of the band below it (bands.align); a part whose band is too small is left out.
  function place(element, band, width, height, align) {
    const top = align === 'top' ? band.top + MARGIN_PX : band.top + (band.height - height) / 2;
    Object.assign(element.style, { left: `${band.left + (band.width - width) / 2}px`, top: `${top}px`,
      width: `${width}px`, height: `${height}px` });
  }
  // A label too wide for its button, side padding kept clear (index.html), is set smaller until it fits (Refresh, the
  // emotes' longer names).
  const labelWidth = (element) => {
    const range = document.createRange();
    range.selectNodeContents(element);
    return range.getBoundingClientRect().width;
  };
  function fitLabels() {
    for (const element of actions.children) {
      element.style.fontSize = '';
      const style = getComputedStyle(element);
      const room = element.clientWidth - parseFloat(style.paddingLeft) - parseFloat(style.paddingRight);
      let size = parseFloat(style.fontSize);
      while (labelWidth(element) > room && size > LABEL_MIN_PX) {
        size -= 1;
        element.style.fontSize = `${size}px`;
      }
    }
  }
  function layout() {
    const bands = window.verityRegions?.()?.controls;
    if (!bands) return;
    // The pad: three arms' width across, inside its 2 px frame.
    const padSize = Math.min(3 * CELL_MAX_PX, bands.left.width - 2 * MARGIN_PX, bands.left.height - 2 * MARGIN_PX);
    pad.hidden = padSize < 3 * CELL_MIN_PX + 2 * PAD_FRAME_PX;
    if (!pad.hidden) place(pad, bands.left, padSize, padSize, bands.align);
    const rows = Math.ceil(pages[page].reduce((cells, element) => cells + (element.classList.contains('big') ? 4 : 1),
      0) / 3);
    const cell = Math.floor(Math.min(CELL_MAX_PX, (bands.right.width - 2 * MARGIN_PX - 2 * GAP_PX) / 3,
      (bands.right.height - 2 * MARGIN_PX - (rows - 1) * GAP_PX) / rows));
    actions.hidden = cell < CELL_MIN_PX;
    actions.style.setProperty('--cell', `${cell}px`);
    if (actions.hidden) return;
    place(actions, bands.right, 3 * cell + 2 * GAP_PX, rows * cell + (rows - 1) * GAP_PX, bands.align);
    fitLabels();
  }
  addEventListener('verity-layout', layout);

  // The Sit control reads Stand while the own character sits, on the floor or on a chair, as the game holds it (the
  // program's verity-sit event, client/web_hooks/SitState.cpp: set by the server's replies, never by the tap). It
  // sends F11 either way, which the original toggles.
  addEventListener('verity-sit', (event) => {
    const label = event.detail?.sitting ? 'Stand' : 'Sit';
    if (sitButton.textContent === label) return;
    sitButton.textContent = label;
    layout();
  });

  // The page put away mid-touch (another app, the system, a locked screen): every held control lets go, so the next
  // touch starts afresh (verity-touch.js lets go of the keys themselves).
  const letGoAll = () => letGoes.forEach((letGo) => letGo());
  addEventListener('blur', letGoAll);
  addEventListener('pagehide', letGoAll);
  document.addEventListener('visibilitychange', () => {
    if (document.visibilityState === 'hidden') letGoAll();
  });

  // Shown once the game runs (the start panel gone).
  const start = document.getElementById('start');
  const running = () => {
    root.hidden = !start.hidden;
    layout();
  };
  new MutationObserver(running).observe(start, { attributes: true, attributeFilter: ['hidden'] });
  show('main');
  running();
})();
