// Touch devices only (a coarse pointer, as phones and tablets report): what a canvas cannot do there by itself.
//
// 1. Size: verity-present.js fits the game into the visible area on every device (and keeps it there when the
//    keyboard opens or the phone turns), beside a band for the controls (verity-controls.js); SDL maps pointer
//    positions through the canvas's rectangle, so a touch lands on the game pixel under the finger.
// 2. The mouse. The original was played with a two-button mouse and Shift. Touches are turned into that mouse's
//    events (pointer events of type 'mouse', which SDL delivers as the mouse): a tap is a left click; a second tap
//    within the Windows double-click time (500 ms) near the first lands exactly where the first did, so it is the
//    desktop double click (the game itself decides what two clicks mean: two clicks on one inventory cell within
//    3 of its 127 ms ticks use the item, Ctrl_inventory.cpp); a finger that moves drags with the left button held; a
//    press held 500 ms in place is the right button, held until the finger lifts. What the finger did is read from
//    its own events' times: the long-press timer only notices, and a timer that fires late (the page stalled) may run
//    before a lift or a move the finger made earlier; then it was a tap or a drag after all, and the right button
//    that timer queued is dropped if it has not gone down yet. Each button goes down REST_MS after
//    the pointer moved to the finger: the original reads the map tile under the pointer from the last move its timer
//    handled (every 10th 12 ms tick), and a finger has no hover, so without the rest a tap on a drop, a door or a walk
//    target acted on the last tap's tile. A long press's right button rests RIGHT_REST_MS (0.3.29K acts on a right
//    click on a figure only once its name shows).
// 3. Keys. window.verityKeys gives the controls the original's keys: held (an arrow, Ctrl) and pressed once (F11, a
//    number pad emote, F1 to F8 with or without Shift; for 0.3.29K also Tab, Escape and a letter with Alt, its Alt
//    shortcuts); a held key is let go when the page is put away.
// 4. Typing. A canvas never brings up the on-screen keyboard: a hidden text field does, and it follows the game's own
//    text boxes (client/web_hooks/EditFocus.cpp sends them, verity-edit): it opens when a box takes the game's focus
//    (the chat line only when asked for: a tap on it, or the Chat control) and closes when the focus leaves the boxes,
//    on a tap outside every box, on a tap on any other control, when the phone puts its keyboard away or the page
//    is put away, and after Enter on the chat line. On the login form the phone's Next key (Enter) on the account
//    name is the original's Tab, which moves to the password. What is typed there is replayed on the canvas as key
//    presses of a US keyboard, one key at a time, each let go in the same task it went down in: the program holds
//    the release until a 12 ms keyboard poll has seen the key down (KeyPacing.h), and the original types a held key
//    once, again after its 480 ms key repeat, and nothing while two keys are down. A release sent later, on a timer,
//    would come late whenever the page stalls (a slow frame, a collection), and the game would see the key held
//    through the stall and repeat it. A touch's mouse events wait for the keys typed before them. Enter, Backspace,
//    Tab, Escape and the arrows are passed on as keys.
// Desktop browsers (a fine pointer) get none of this.
'use strict';

(function () {
  if (!matchMedia('(pointer: coarse)').matches) return;

  const GAP_MS = 40;
  const TAB_GAP_MS = 34 * 12; // the original ignores a Tab within 32 ticks of the last one (Sys_keyboard.cpp)
  const ACCOUNT_BOX = 1; // EditId_AccountName (Sys_edits.h)
  const PASSWORD_BOX = 2; // EditId_Password
  const CHAT_BOX = 11; // EditId_Chat

  const canvas = document.getElementById('canvas');
  canvas.style.touchAction = 'none';

  // US layout, as the e2e harness types (tests/e2e/lib/keys.mjs): code, unshifted, shifted, keyCode.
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
  // The named keys: code, key, keyCode, location (1: the left one of a pair, 3: the number pad).
  const NAMED = {
    Enter: ['Enter', 'Enter', 13, 0], Backspace: ['Backspace', 'Backspace', 8, 0], Tab: ['Tab', 'Tab', 9, 0],
    Escape: ['Escape', 'Escape', 27, 0], ArrowLeft: ['ArrowLeft', 'ArrowLeft', 37, 0],
    ArrowUp: ['ArrowUp', 'ArrowUp', 38, 0], ArrowRight: ['ArrowRight', 'ArrowRight', 39, 0],
    ArrowDown: ['ArrowDown', 'ArrowDown', 40, 0], Control: ['ControlLeft', 'Control', 17, 1],
    NumpadDecimal: ['NumpadDecimal', '.', 110, 3],
    ...Object.fromEntries([...Array(12)].map((_, i) => [`F${i + 1}`, [`F${i + 1}`, `F${i + 1}`, 112 + i, 0]])),
    ...Object.fromEntries([...Array(10)].map((_, i) => [`Numpad${i}`, [`Numpad${i}`, String(i), 96 + i, 3]])),
  };
  const SHIFT = { code: 'ShiftLeft', key: 'Shift', keyCode: 16, location: 1 };
  const ALT = { code: 'AltLeft', key: 'Alt', keyCode: 18, location: 1 };

  function keyForChar(char) {
    // Typographic quotes and dashes a phone keyboard may substitute
    const plain = { '‘': "'", '’': "'", '“': '"', '”': '"', '–': '-', '—': '-' };
    char = plain[char] || char;
    for (const [code, lower, upper, keyCode] of LAYOUT) {
      if (char === lower) return { code, key: lower, keyCode, shift: false };
      if (char === upper) return { code, key: upper, keyCode, shift: true };
    }
    return null; // not on a US keyboard: the original could not type it either
  }

  function keyForName(name) {
    const named = NAMED[name];
    if (named) {
      const [code, key, keyCode, location] = named;
      return { code, key, keyCode, location, shift: false };
    }
    // A letter or digit key by its code (KeyP, Digit1): the Alt shortcuts.
    const typed = LAYOUT.find(([code]) => code === name);
    if (!typed) throw new Error(`no key named ${name}`);
    const [code, key, , keyCode] = typed;
    return { code, key, keyCode, location: 0, shift: false };
  }

  // A key event on the canvas (its events bubble to the window, where SDL listens).
  function send(type, key, shift, alt = false) {
    const event = new KeyboardEvent(type, {
      key: key.key, code: key.code, location: key.location ?? 0, shiftKey: shift, altKey: alt, bubbles: true,
      cancelable: true,
    });
    Object.defineProperty(event, 'keyCode', { value: key.keyCode });
    Object.defineProperty(event, 'which', { value: key.keyCode });
    canvas.dispatchEvent(event);
  }

  // The queue of key presses, played one at a time.
  const queue = [];
  let playing = null; // settles once the queue is empty
  let lastTab = -Infinity;

  const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

  async function play() {
    while (queue.length) {
      const key = queue.shift();
      if (key.code === 'Tab') {
        const early = lastTab + TAB_GAP_MS - performance.now();
        if (early > 0) await wait(early);
      }
      if (key.alt) send('keydown', ALT, false, true);
      if (key.shift) send('keydown', SHIFT, true, key.alt);
      send('keydown', key, key.shift, key.alt);
      if (key.code === 'Tab') lastTab = performance.now();
      send('keyup', key, key.shift, key.alt); // no wait between: see item 4
      if (key.shift) send('keyup', SHIFT, false, key.alt);
      if (key.alt) send('keyup', ALT, false, false);
      await wait(GAP_MS);
    }
  }

  function press(key) {
    if (!key) return;
    queue.push(key);
    playing ??= play().finally(() => {
      playing = null;
    });
  }

  // Keys the controls hold down (an arrow, Ctrl) until they let go: each goes down and up at once, outside the queue.
  const held = new Map();
  function hold(name) {
    if (held.has(name)) return;
    const key = keyForName(name);
    held.set(name, key);
    send('keydown', key, false);
  }
  function release(name) {
    const key = held.get(name);
    if (!key) return;
    held.delete(name);
    send('keyup', key, false);
  }
  // Nothing stays held when the page is put away (another app, the system, a locked screen): the finger's own up
  // never comes then. letGo also drops the game finger (item 2) and puts the keyboard away (item 4: a phone hides it
  // with the page but may give the field its focus back, and a focused field shows no keyboard for a tap on a box);
  // verity-controls.js lets its own fingers go.
  function letGo() {
    for (const name of [...held.keys()]) release(name);
    dropFinger();
    dismiss();
  }
  addEventListener('blur', letGo);
  addEventListener('pagehide', letGo);
  document.addEventListener('visibilitychange', () => {
    if (document.visibilityState === 'hidden') letGo();
  });

  // The hidden field: on screen (a field off screen may not get the keyboard), inside the visible area (so the browser
  // has no reason to scroll to it), invisible and tiny. 16px text keeps iOS from zooming the page when it takes the
  // focus.
  const field = document.createElement('input');
  field.type = 'text';
  field.setAttribute('autocomplete', 'off');
  field.setAttribute('autocorrect', 'off');
  field.setAttribute('autocapitalize', 'off');
  field.setAttribute('spellcheck', 'false');
  field.setAttribute('aria-label', 'Keyboard input for the game');
  Object.assign(field.style, {
    position: 'fixed', left: '0', top: '0', width: '1px', height: '1px', opacity: '0', border: '0',
    padding: '0', fontSize: '16px', zIndex: '-1',
  });
  document.body.appendChild(field);
  const placeField = () => {
    const visible = window.visualViewport;
    field.style.left = `${visible ? visible.offsetLeft : 0}px`;
    field.style.top = `${visible ? visible.offsetTop : 0}px`;
  };
  addEventListener('verity-layout', placeField);

  // The keyboard follows the game's text boxes (item 4 above). boxes: the game's visible boxes, in game pixels.
  let boxes = [];
  let focusedBox = null;
  let chatAsked = false; // the player asked to type on the chat line
  let dismissed = false; // the player put the keyboard away while the focus stayed on a box
  let ownBlur = false;
  const keyboardWanted = () => Boolean(focusedBox) && !dismissed && (focusedBox.id !== CHAT_BOX || chatAsked);

  function openKeyboard() {
    if (document.activeElement === field) return;
    field.value = '';
    shown = '';
    placeField();
    field.focus({ preventScroll: true });
  }
  function closeKeyboard() {
    if (document.activeElement !== field) return;
    ownBlur = true;
    field.blur();
    ownBlur = false;
  }
  function follow() {
    if (keyboardWanted()) openKeyboard();
    else closeKeyboard();
  }

  // What the field holds is compared with what it held: removed characters become Backspaces, added ones key
  // presses (a keyboard's word suggestions replace text, so a diff is the one reading that is always right).
  let shown = '';
  field.addEventListener('input', () => {
    const now = field.value;
    let same = 0;
    while (same < shown.length && same < now.length && shown[same] === now[same]) same += 1;
    for (let i = same; i < shown.length; i += 1) press(keyForName('Backspace'));
    for (const char of now.slice(same)) press(keyForChar(char));
    shown = now;
  });

  // The field's own key events never reach the game (the text comes through the diff); the named keys are sent.
  const PASSED = ['Enter', 'Tab', 'Escape', 'ArrowLeft', 'ArrowUp', 'ArrowRight', 'ArrowDown'];
  field.addEventListener('keyup', (event) => event.stopPropagation());
  field.addEventListener('keydown', (event) => {
    event.stopPropagation();
    const name = event.key;
    if (name === 'Backspace') {
      if (!field.value) press(keyForName('Backspace')); // an empty field has nothing for the diff to remove
      return;
    }
    if (!PASSED.includes(name)) return;
    event.preventDefault();
    // The phone's Next on the login form's account name: the original's Tab, to the password (its Enter does nothing
    // there; on the password it logs in).
    const next = name === 'Enter' && nextOnEnter();
    press(keyForName(next ? 'Tab' : name));
    if (name !== 'Enter' || next) return;
    field.value = '';
    shown = '';
    if (focusedBox?.id === CHAT_BOX) {
      chatAsked = false; // the line is said: the keyboard goes
      follow();
    }
  });

  // The phone keyboard's Enter key reads as what it does in the focused box: Next on the login form's account name
  // (the password box beside it), Send on the chat line, Go on the password, Enter elsewhere.
  const nextOnEnter = () => focusedBox?.id === ACCOUNT_BOX && boxes.some((box) => box.id === PASSWORD_BOX);
  function labelEnterKey() {
    field.enterKeyHint = nextOnEnter() ? 'next' : focusedBox?.id === CHAT_BOX ? 'send'
      : focusedBox?.id === PASSWORD_BOX ? 'go' : 'enter';
  }

  // The player closing the keyboard (the system's own button) keeps it closed until the focus moves or a box is tapped.
  function putAway() {
    dismissed = Boolean(focusedBox);
    chatAsked = false;
  }
  field.addEventListener('blur', () => {
    if (!ownBlur) putAway();
  });
  // Android's back key hides the keyboard but leaves the field focused, and a later tap anywhere (a control) would
  // bring it back: once the visible area is whole again (the keyboard gone), the field lets go too. tallest: the
  // visible height with no keyboard, at this width. A turn of the phone (a new width) is not the keyboard going: the
  // keyboard stays up through it, so a turn only reads whether the area at the new width is short (kept per width, so
  // turning back and forth still tells). Before, a turn with the keyboard up read as the keyboard gone: the field let
  // go, the keyboard stayed away and the box counted as put away.
  const tallestAt = new Map();
  let tallest = { width: 0, height: 0 };
  let shrunk = false;
  function keyboardGone() {
    const visible = window.visualViewport ?? { width: innerWidth, height: innerHeight };
    const turned = Math.abs(visible.width - tallest.width) >= 1;
    if (turned) tallest = { width: visible.width, height: tallestAt.get(Math.round(visible.width)) ?? 0 };
    tallest.height = Math.max(tallest.height, visible.height);
    tallestAt.set(Math.round(visible.width), tallest.height);
    if (document.activeElement !== field) {
      shrunk = false;
      return;
    }
    if (turned) shrunk = visible.height < tallest.height * 0.85;
    else if (visible.height < tallest.height * 0.85) shrunk = true;
    else if (shrunk && visible.height >= tallest.height - 1) {
      shrunk = false;
      putAway();
      closeKeyboard();
    }
  }
  (window.visualViewport ?? window).addEventListener('resize', keyboardGone);
  keyboardGone();
  addEventListener('verity-edit', (event) => {
    const before = boxes;
    boxes = event.detail.boxes;
    const focused = boxes.find((box) => box.focused) ?? null;
    if (focused?.id !== focusedBox?.id) {
      dismissed = false;
      if (focused?.id !== CHAT_BOX) chatAsked = false;
    }
    focusedBox = focused;
    labelEnterKey();
    // A form that shows (the login form after a lost connection, a dialog's box) gets the field afresh: a field that
    // kept the focus from before (the phone may have hidden its keyboard meanwhile without a word to the page) shows no
    // keyboard for it, and its text and the phone's word state are the last box's.
    const shownNow = focused && focused.id !== CHAT_BOX && !before.some((box) => box.id === focused.id);
    if (shownNow && keyboardWanted()) closeKeyboard();
    follow();
  });

  // A tap in the game, at game pixel x, y, handled in the tap's own event (a phone opens its keyboard only for a focus
  // given there): on a text box the keyboard opens (the game gives that box the focus with the click); anywhere else
  // it closes.
  function tappedGame(x, y) {
    const box = boxes.find((at) => x >= at.x && x < at.x + at.width && y >= at.y && y < at.y + at.height);
    if (box) {
      dismissed = false;
      if (box.id === CHAT_BOX) chatAsked = true;
      closeKeyboard(); // a phone shows its keyboard for a focus given now, not for a field that kept the focus
      openKeyboard();
    } else {
      chatAsked = false;
      dismissed = Boolean(focusedBox);
      closeKeyboard();
    }
  }
  // The Chat control: the keyboard on the chat line.
  function chat() {
    dismissed = false;
    chatAsked = true;
    if (focusedBox?.id === CHAT_BOX) openKeyboard();
  }

  // Every other control puts the keyboard away, as a tap outside the boxes does.
  function dismiss() {
    putAway();
    closeKeyboard();
  }

  window.verityKeys = {
    hold, release, chat, dismiss,
    press: (name, { shift = false, alt = false } = {}) => press({ ...keyForName(name), shift, alt }),
  };
  if (self.verityTestHooks) {
    window.verityKeyboard = { up: () => document.activeElement === field, boxes: () => boxes, open: openKeyboard,
      close: closeKeyboard };
  }

  // Touches as the mouse (item 2 above). Each event SDL gets is also kept in window.verityTouchLog for the tests.
  const SLOP_PX = 10; // CSS pixels a finger may wander and still tap or long-press
  const LONG_PRESS_MS = 500;
  const DOUBLE_CLICK_MS = 500; // Windows' default double-click time (SPI_GETDOUBLECLICKTIME)
  const DOUBLE_SLOP_PX = 24; // a second tap this close to the first is on the same spot (finger, not mouse, precision)
  const CLICK_HOLD_MS = 50; // a tap's button is let go this long after it went down, as a quick mouse click
  // The pointer rests this long before a button goes down: one full Mouser::HandleMove period (every 10th 12 ms tick,
  // TMainForm.cpp) and a margin. Ticks run in input-time order (SEMANTICS 13), so one always lies in between.
  const REST_MS = 130;
  // A long press rests longer: a right click on a figure may act only once the hover has shown its name (0.3.29K
  // opens a player's menu, or asks for the own paperdoll, only when that player's name label shows: Sys_mouse.cpp,
  // hover_label_shown, set by the timer's hover pass after the move).
  const RIGHT_REST_MS = 300;
  const touchLog = [];
  if (self.verityTestHooks) window.verityTouchLog = touchLog; // test builds only
  let finger = null;
  let lastTap = null;

  // Where a finger was on the game, as fractions of the game's rectangle then, and that spot on the screen now. The
  // mouse events wait (the rest before a button, the keys typed before them) and the game may have moved meanwhile:
  // the phone keyboard that a tap on a text box opens lifts the game above it. An event that kept the finger's screen
  // point landed that far from the box (on the login form, below Password), so the box never took the focus and what
  // was typed went into the other one; each event now lands on the game pixel the finger was on.
  function spotOf(x, y) {
    const rect = canvas.getBoundingClientRect();
    return { fx: (x - rect.left) / rect.width, fy: (y - rect.top) / rect.height };
  }
  function screenOf(spot) {
    const rect = canvas.getBoundingClientRect();
    return [rect.left + spot.fx * rect.width, rect.top + spot.fy * rect.height];
  }

  function mouse(type, spot, button, buttons) {
    const [x, y] = screenOf(spot);
    const at = Math.round(performance.now());
    if (self.verityTestHooks) touchLog.push({ type, x: Math.round(x), y: Math.round(y), button, at });
    canvas.dispatchEvent(new PointerEvent(type, {
      pointerType: 'mouse', pointerId: 1, isPrimary: true, clientX: x, clientY: y, button, buttons,
      bubbles: true, cancelable: true, composed: true,
    }));
  }
  const far = (ax, ay, bx, by, limit) => Math.hypot(ax - bx, ay - by) > limit;
  // The mouse events in order, each after its own delay from the one before, and after the keys typed before them (a
  // tap on the password box right after typing the account name lands once the name is all in).
  let queued = Promise.resolve();
  function mouseAfter(delayMs, ...event) {
    queued = queued.then(() => playing).then(() => (delayMs > 0 ? wait(delayMs) : null)).then(() => mouse(...event));
  }
  // The same, for the events of a long press's right button: dropped if `right` was called off before their turn.
  function rightAfter(right, delayMs, ...event) {
    queued = queued.then(() => playing).then(() => (delayMs > 0 ? wait(delayMs) : null)).then(() => {
      if (right.off) return;
      if (event[0] === 'pointerdown') right.sent = true;
      mouse(...event);
    });
  }
  // Whether the finger's event came before the long press was due, by the event's own time (see item 2).
  const beforeLongPress = (finger, event) => event.timeStamp - finger.t0 < LONG_PRESS_MS;
  // A late long-press timer made `finger` a right press, but its event says it lifted or moved before the press was
  // due: the right button is called off, unless it has already gone down (then the right press stands).
  function callOffRight(finger, event) {
    if (finger.mode !== 'right' || finger.right.sent || !beforeLongPress(finger, event)) return false;
    finger.right.off = true;
    finger.mode = 'pending';
    return true;
  }
  // The page put away mid-touch (letGo above): a held button is let go, and the next touch starts afresh.
  function dropFinger() {
    if (!finger) return;
    clearTimeout(finger.timer);
    if (finger.mode === 'drag') mouseAfter(0, 'pointerup', finger.spot, 0, 0);
    else if (finger.mode === 'right') mouseAfter(0, 'pointerup', finger.spot, 2, 0);
    finger = null;
  }
  const gamePixel = (spot) => [Math.floor(spot.fx * 640), Math.floor(spot.fy * 480)];

  // Only the finger that went down on the game; the controls' fingers are theirs (verity-controls.js).
  function onTouch(event) {
    if (event.pointerType !== 'touch') return;
    if (event.type === 'pointerdown' ? event.target !== canvas : !finger || event.pointerId !== finger.id) return;
    event.stopPropagation(); // SDL sees only the mouse made from it
    if (event.type === 'pointerdown') {
      event.preventDefault(); // no compatibility mouse events, and the keyboard field keeps the focus
      if (finger) return; // a second finger does nothing
      const spot = spotOf(event.clientX, event.clientY);
      finger = { id: event.pointerId, x0: event.clientX, y0: event.clientY, x: event.clientX, y: event.clientY,
        spot0: spot, spot, t0: event.timeStamp, mode: 'pending' };
      canvas.setPointerCapture?.(event.pointerId);
      finger.timer = setTimeout(() => {
        if (finger?.mode !== 'pending') return;
        finger.mode = 'right';
        finger.right = { off: false, sent: false };
        navigator.vibrate?.(15);
        rightAfter(finger.right, 0, 'pointermove', finger.spot0, -1, 0);
        rightAfter(finger.right, RIGHT_REST_MS, 'pointerdown', finger.spot0, 2, 2);
      }, LONG_PRESS_MS);
      return;
    }
    finger.x = event.clientX;
    finger.y = event.clientY;
    finger.spot = spotOf(event.clientX, event.clientY);
    if (event.type === 'pointermove') {
      if (far(finger.x, finger.y, finger.x0, finger.y0, SLOP_PX)) callOffRight(finger, event);
      if (finger.mode === 'pending' && far(finger.x, finger.y, finger.x0, finger.y0, SLOP_PX)) {
        clearTimeout(finger.timer);
        finger.mode = 'drag';
        mouseAfter(0, 'pointermove', finger.spot0, -1, 0);
        mouseAfter(REST_MS, 'pointerdown', finger.spot0, 0, 1);
      }
      if (finger.mode === 'drag') mouseAfter(0, 'pointermove', finger.spot, -1, 1);
      else if (finger.mode === 'right') rightAfter(finger.right, 0, 'pointermove', finger.spot, -1, 2);
      return;
    }
    // pointerup or pointercancel: the finger lifted
    clearTimeout(finger.timer);
    const done = finger;
    finger = null;
    callOffRight(done, event);
    if (done.mode === 'drag') {
      mouseAfter(0, 'pointerup', done.spot, 0, 0);
    } else if (done.mode === 'right') {
      mouseAfter(0, 'pointerup', done.spot, 2, 0);
    } else if (event.type === 'pointerup') {
      const now = performance.now();
      let spot = done.spot0;
      if (lastTap && now - lastTap.at <= DOUBLE_CLICK_MS
        && !far(done.x0, done.y0, ...screenOf(lastTap.spot), DOUBLE_SLOP_PX)) {
        spot = lastTap.spot;
        lastTap = null; // a third tap starts a new pair, as a third click does
      } else {
        lastTap = { spot, at: now };
      }
      tappedGame(...gamePixel(spot));
      mouseAfter(0, 'pointermove', spot, -1, 0);
      mouseAfter(REST_MS, 'pointerdown', spot, 0, 1);
      mouseAfter(CLICK_HOLD_MS, 'pointerup', spot, 0, 0);
    }
  }
  for (const type of ['pointerdown', 'pointermove', 'pointerup', 'pointercancel']) {
    window.addEventListener(type, onTouch, { capture: true, passive: false });
  }

  // A tap on the game keeps the keyboard up while it is up (taps reach the game through pointer events either way).
  canvas.addEventListener('mousedown', (event) => {
    if (document.activeElement === field) event.preventDefault();
  });
})();
