// A newer build of the site. An open page keeps running the build it loaded, so after a deploy a player stays on the
// old one until they reload. While the page is open this checks the site's build id and, when it has changed, shows a
// small note at the top of the page (never inside the game) with a Reload button. It never reloads by itself: the
// player may be mid-fight or mid-trade.
//
// The build id is two small files the site already serves fresh: the page's verity-version.json (a digest of the
// program and the page files, written by each build: client/cmake/BuildId.cmake) and the assets'
// verity/manifest-id.json (a digest of the asset manifest, written by verity-assets with the manifest), so a deploy of
// either the page or the game data changes it. The page's own id is read when it opens (with the loader's own
// downloads); then it is read again every CHECK_MS, and when the tab is shown again, with one low-priority no-store
// request per file. A hidden tab asks nothing. A check the network failed waits twice as long each time (up to
// BACKOFF_MAX_MS) and says nothing on the console. A missing id file (an assets folder from before 1.3.1) is the empty
// id, the same at every check.
//
// The note is a status region (read out by a screen reader, never taking the focus); its two buttons are reachable
// with the keyboard, and Escape on it dismisses it. Dismissed, it stays away for that build id; a later id shows it
// again.
'use strict';

(function () {
  const CHECK_MS = 5 * 60 * 1000;
  const BACKOFF_MAX_MS = 60 * 60 * 1000;
  // A tab shown again checks at once, unless it checked this recently or the network is failing.
  const VISIBLE_GAP_MS = 60 * 1000;
  const PAGE_ID = 'verity-version.json';
  const ASSETS_ID = 'verity/manifest-id.json';
  const MESSAGE = "A new version of EO Verity is available. Reload when you're ready.";

  // The site's client's assets folder (verity-loader.js); none when the loader stopped before the game (a browser
  // that cannot run it), and then there is nothing to update.
  if (!window.verityAssetBase) return;

  // One id file's id: '' when the site has none (not there, or not an id file); a throw when the site could not be
  // reached or failed (5xx, 429).
  async function readId(url, key) {
    const response = await fetch(url, { cache: 'no-store', priority: 'low' });
    if (response.status >= 500 || response.status === 429) throw new Error(`HTTP ${response.status}`);
    if (!response.ok) return '';
    try {
      const body = await response.json();
      return body && typeof body[key] === 'string' ? body[key] : '';
    } catch {
      return '';
    }
  }

  // The note.
  function button(label, onClick) {
    const element = document.createElement('button');
    element.type = 'button';
    element.textContent = label;
    // A tap must not take the focus from the game (or from the touch layer's keyboard field).
    element.addEventListener('pointerdown', (event) => event.preventDefault());
    element.addEventListener('click', onClick);
    return element;
  }
  const toast = document.createElement('div');
  toast.id = 'update';
  toast.setAttribute('role', 'status');
  toast.hidden = true;
  const text = document.createElement('span');
  const reload = button('Reload', () => location.reload());
  const close = button('×', dismiss);
  close.title = 'Dismiss';
  close.setAttribute('aria-label', 'Dismiss');
  toast.appendChild(text);
  toast.appendChild(reload);
  toast.appendChild(close);
  toast.addEventListener('keydown', (event) => {
    if (event.key === 'Escape') dismiss();
  });
  document.body.appendChild(toast);

  const dismissed = new Set();
  let shownFor = null;
  function show(id) {
    shownFor = id;
    if (!toast.hidden) return;
    toast.hidden = false;
    text.textContent = MESSAGE; // set once shown, so a screen reader reads it out
  }
  function hide() {
    shownFor = null;
    toast.hidden = true;
    text.textContent = '';
  }
  function dismiss() {
    if (shownFor !== null) dismissed.add(shownFor);
    hide();
  }

  // The checks.
  let base = '';
  let loaded = null; // the build this page loaded: "page assets"
  let errors = 0;
  let timer = 0;
  let nextAt = 0;
  let lastAt = -Infinity;
  let checking = false;
  const now = () => performance.now();
  function schedule(ms) {
    clearTimeout(timer);
    nextAt = now() + ms;
    timer = setTimeout(() => {
      timer = 0;
      check();
    }, ms);
  }
  async function check() {
    // The page's own id is read when it opens, shown or not; after that a hidden tab asks nothing.
    if (checking || (document.hidden && loaded !== null)) return;
    checking = true;
    lastAt = now();
    try {
      const [page, assets] = await Promise.all([readId(PAGE_ID, 'build'), readId(base + ASSETS_ID, 'id')]);
      errors = 0;
      const id = `${page} ${assets}`;
      if (loaded === null) loaded = id;
      else if (id === loaded) hide(); // the site went back to this page's build
      else if (!dismissed.has(id)) show(id);
      schedule(CHECK_MS);
    } catch {
      errors += 1;
      schedule(Math.min(CHECK_MS * 2 ** errors, BACKOFF_MAX_MS));
    } finally {
      checking = false;
    }
  }
  document.addEventListener('visibilitychange', () => {
    if (document.hidden || base === '') return;
    if (now() >= nextAt || (errors === 0 && now() - lastAt >= VISIBLE_GAP_MS)) check();
  });
  window.verityAssetBase.then((assets) => {
    base = assets;
    check();
  });
})();
