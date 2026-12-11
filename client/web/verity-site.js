// The site's own settings: verity-site.json beside index.html, which the host who serves the page edits
// (docs/OPERATING.md, "Site configuration"). The game's setup.ini keeps the original's format and lines; this file
// holds only what a site decides about the page around the game.
//
// window.veritySite is a promise of the settings, each option checked against SITE_OPTIONS: a value of the wrong type
// or out of its list keeps that option's shipped value, an unknown section or option is ignored, and a missing file,
// one that is not JSON or not an object keeps every shipped value; each case is a console warning, never an error the
// page stops on. The file is fetched fresh on every visit (no-store), so a host's change applies at the next load.
'use strict';

(function () {
  // An option that takes one of a list of values.
  const oneOf = (...values) => ({
    valid: (value) => values.includes(value),
    expected: `one of ${JSON.stringify(values)}`,
  });

  // The path a WebSocket may be routed on: "/" or "/" and segments of letters, digits, "-", ".", "_", "~" and %XX
  // escapes, single slashes between them and an optional one at the end, no "." or ".." segment, at most 256
  // characters. The client's own check is the same (platform/src/net/WebSocketUrl.cpp, IsValidWebSocketPath).
  const SEGMENT = /^(?:[A-Za-z0-9\-._~]|%[0-9A-Fa-f]{2})+$/;
  const MAX_PATH = 256;
  function isWebSocketPath(value) {
    if (typeof value !== 'string' || !value.startsWith('/') || value.length > MAX_PATH) return false;
    if (value === '/') return true;
    const segments = value.slice(1).split('/');
    if (segments.length > 1 && segments[segments.length - 1] === '') segments.pop();
    return segments.every((segment) => SEGMENT.test(segment) && segment !== '.' && segment !== '..');
  }

  // Every site option: its section, its name, the values it takes and the value the shipped file has. A new option
  // (the mobile controls on or off, for one) is one more entry here and in verity-site.json.
  const SITE_OPTIONS = {
    client: {
      // The archived client the page runs: "0.0.28", the original and 1.0.0's only one, or "0.3.29k". The page loads
      // that version's build and its assets folder (assets/ for 0.0.28, assets-0.3.29k/); the server's [game] clients
      // must accept it.
      version: { ...oneOf('0.0.28', '0.3.29k'), shipped: '0.0.28' },
    },
    drawing: {
      // The drawing rate a player starts with: "modern" (smooth, the author's default) or "classic" (the original's
      // rate; verity-settings.js).
      default: { ...oneOf('classic', 'modern'), shipped: 'modern' },
      // Whether the player may change it from the gear menu; false keeps every player on the site's default.
      playerChoice: { ...oneOf(true, false), shipped: true },
    },
    fixes: {
      // The clients' opt-in fixes (client/adapt/Fixes.h; docs/client/ADAPTATIONS.md, A030-A034, A042-A044), each off
      // as shipped: off plays as the original did, its faults included. All but systemTabWrap,
      // warpClosesQuestDialog, actionTimerCountsDate and mapNameFull are 0.3.29K's: the 0.0.28 client ignores them. npcBalloonQueue: an npc speaking while its balloon shows no longer ends in a fault (our
      // 0.3.29L).
      npcBalloonQueue: { ...oneOf(true, false), shipped: false },
      // spellPopupGuard: a discover spell at an npc missing from the npc file shows no popup instead of a fault
      // (0.3.29L).
      spellPopupGuard: { ...oneOf(true, false), shipped: false },
      // discoverSpellTarget: a discover spell takes a target and shows the npc's weakness (0.3.29L).
      discoverSpellTarget: { ...oneOf(true, false), shipped: false },
      // fkeySpellFallback: F1 to F8 with an empty hotkey cast the spell in that column of the spell panel, Shift the
      // second row (0.3.29M).
      fkeySpellFallback: { ...oneOf(true, false), shipped: false },
      // spellIconUntilCast: the armed-spell icon on the map stays until the spell is cast or dropped (a player's
      // suggestion).
      spellIconUntilCast: { ...oneOf(true, false), shipped: false },
      // systemTabWrap: the chat's system tab wraps a line too long for the panel, as the other tabs do, instead of
      // running it under the scrollbar (a player's report; both clients).
      systemTabWrap: { ...oneOf(true, false), shipped: false },
      // warpClosesQuestDialog: a quest dialog open when a warp is accepted closes, as the shop and bank do, so a
      // later click on its link can no longer drop the connection (the idle warp beside a quest npc; both clients).
      warpClosesQuestDialog: { ...oneOf(true, false), shipped: false },
      // actionTimerCountsDate: the action timer counts the date, so a page left open overnight walks the next day
      // instead of refusing every step until the clock passes the last one's time of day (both clients).
      actionTimerCountsDate: { ...oneOf(true, false), shipped: false },
      // mapNameFull: a map's name is read from all 24 bytes of its file's name field, so a name of 17 to 24
      // characters shows whole instead of cut to 16 (0.0.28) or 23 (0.3.29K) (a tester's report; both clients).
      mapNameFull: { ...oneOf(true, false), shipped: false },
    },
    server: {
      // The path of the game server's WebSocket, after setup.ini's Host= and Port=: "/" for a server reached
      // directly, or the path a reverse proxy forwards (the server's ws_path). The scheme follows the page: wss://
      // on an https page, ws:// on an http one (platform/src/net/WebSocketTransport.cpp).
      path: { valid: isWebSocketPath, expected: 'a path such as "/" or "/game"', shipped: '/' },
    },
  };
  const SITE_FILE = 'verity-site.json';

  function shippedSettings() {
    const settings = {};
    for (const [section, options] of Object.entries(SITE_OPTIONS)) {
      settings[section] = {};
      for (const [name, option] of Object.entries(options)) settings[section][name] = option.shipped;
    }
    return settings;
  }

  const isObject = (value) => typeof value === 'object' && value !== null && !Array.isArray(value);

  // The file's values over the shipped ones, option by option; what it gets wrong is reported and left shipped.
  function checked(raw) {
    const settings = shippedSettings();
    if (!isObject(raw)) {
      console.warn(`${SITE_FILE}: not a JSON object; the shipped settings apply`);
      return settings;
    }
    for (const [section, values] of Object.entries(raw)) {
      const options = SITE_OPTIONS[section];
      if (!options) {
        console.warn(`${SITE_FILE}: unknown section "${section}" ignored`);
        continue;
      }
      if (!isObject(values)) {
        console.warn(`${SITE_FILE}: "${section}" is not an object; its shipped settings apply`);
        continue;
      }
      for (const [name, value] of Object.entries(values)) {
        const option = options[name];
        if (!option) {
          console.warn(`${SITE_FILE}: unknown option "${section}.${name}" ignored`);
        } else if (!option.valid(value)) {
          console.warn(`${SITE_FILE}: "${section}.${name}" must be ${option.expected}, not ${JSON.stringify(value)}; `
            + `${JSON.stringify(option.shipped)} applies`);
        } else {
          settings[section][name] = value;
        }
      }
    }
    return settings;
  }

  // The shipped values, at once: what the page uses until the file is read.
  window.veritySiteShipped = shippedSettings();
  window.veritySite = fetch(SITE_FILE, { cache: 'no-store' })
    .then((response) => {
      if (!response.ok) throw new Error(`HTTP ${response.status}`);
      return response.json();
    })
    .then(checked, (error) => {
      console.warn(`${SITE_FILE}: not read (${error.message}); the shipped settings apply`);
      return shippedSettings();
    });
})();
