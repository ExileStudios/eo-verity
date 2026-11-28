// The corner bar's settings: a gear that shows or hides its items, which are buttons of the bar itself (so they too
// stay clear of the game, verity-present.js). Nothing here ever draws in the game's area or interrupts it.
//
// "Drawing: Classic / Modern": Classic draws the game as the original did, about 8 pictures a second; Modern draws on
// every display refresh with walking and the map's scrolling moved smoothly between the original's steps
// (client/adapt/DrawRate.cpp). The game itself runs the same in both. The site decides the default (Modern as shipped)
// and whether players may choose (verity-site.json, verity-site.js): with a choice, the player's own, kept in this
// browser only, wins over the site's default; without one, the item is gone and every player draws at the default.
'use strict';

(function () {
  // An earlier build kept a player's own gm.dls in this database; nothing reads it now.
  try {
    indexedDB.deleteDatabase('eoweb-settings');
  } catch {
    // No IndexedDB here: nothing was kept.
  }

  const gear = window.verityOverlay.add('⚙', () => setOpen(gear.getAttribute('aria-expanded') !== 'true'));
  gear.title = 'Settings';
  gear.setAttribute('aria-label', 'Settings');
  gear.setAttribute('aria-expanded', 'false');

  const RATE_KEY = 'verity-draw-rate';
  // Builds from before the EO Verity rename kept the choice as eoweb-draw-rate: it moves over once.
  try {
    const old = localStorage.getItem('eoweb-draw-rate');
    if (old !== null) {
      if (localStorage.getItem(RATE_KEY) === null) localStorage.setItem(RATE_KEY, old);
      localStorage.removeItem('eoweb-draw-rate');
    }
  } catch {
    // No storage here: nothing was kept.
  }
  // The rate this browser's player chose, or null when none was kept.
  function savedRate() {
    try {
      const saved = localStorage.getItem(RATE_KEY);
      return saved === 'modern' || saved === 'classic' ? saved : null;
    } catch {
      return null;
    }
  }
  const rateItem = window.verityOverlay.add('', () => {
    const rate = window.Module.verityDrawRate === 'modern' ? 'classic' : 'modern';
    try {
      localStorage.setItem(RATE_KEY, rate);
    } catch {
      // Not kept: the choice lasts until the page closes.
    }
    setRate(rate);
  });
  rateItem.title = 'Classic draws as the original did; Modern moves walking and scrolling smoothly';
  function setRate(rate) {
    window.Module.verityDrawRate = rate;
    rateItem.textContent = rate === 'modern' ? 'Drawing: Modern (smooth)' : 'Drawing: Classic (original)';
    rateItem.setAttribute('aria-pressed', rate === 'modern' ? 'true' : 'false');
  }
  // Until the site's settings are read (a small file, long before the game draws), the shipped default.
  setRate(savedRate() ?? window.veritySiteShipped.drawing.default);

  let items = [rateItem];
  function setOpen(open) {
    gear.setAttribute('aria-expanded', open ? 'true' : 'false');
    for (const item of items) item.hidden = !open;
  }
  setOpen(false);

  window.veritySite.then((site) => {
    const { default: siteRate, playerChoice } = site.drawing;
    if (playerChoice) {
      setRate(savedRate() ?? siteRate);
      return;
    }
    setRate(siteRate);
    items = items.filter((item) => item !== rateItem);
    rateItem.hidden = true;
    // A gear with nothing in it would open nothing.
    gear.hidden = items.length === 0;
  });
})();
