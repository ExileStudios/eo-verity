// The settings a player changes in game, kept in this browser (docs/client/SETUP_INI.md, "What the browser keeps").
//
// The desktop client reads them from its own config/setup.ini, a file on the player's disk. On the page setup.ini is
// the site's (it names the server), fetched fresh on every visit, so a switch flipped in game was gone at the next
// load. The game hands the page its settings after each change (client/web_hooks/GameSettings.cpp: the event
// verity-game-settings, setup.ini lines); the ones the player changed are kept in localStorage under STORAGE_KEY,
// per client version, and the loader puts them into the site's setup.ini before the game starts (apply), as lines the
// game's own parser reads (Config::LoadSettings). So the game starts with them, before it makes a sound: music the
// player turned off is never started. A setting the player never changed follows the site's file, and a browser that
// kept nothing gets the site's file byte for byte. Only these settings are kept: never an account name or password.
//
// Missing, unreadable or invalid storage (private browsing, storage turned off, a hand-edited value) keeps nothing
// and the site's file applies; a write the browser refuses is dropped, so the change lasts for the visit as before.
'use strict';

(function () {
  // Versioned: a later build that keeps them differently takes a new key, and this one's is simply not read.
  const STORAGE_KEY = 'verity-game-settings-v1';

  const onOff = (value) => value === 'on' || value === 'off';
  const upTo = (max) => (value) => /^(?:0|[1-9]\d{0,2})$/.test(value) && Number(value) <= max;
  const SWITCHES = ['HearWhisper', 'ShowBaloons', 'ShowShadows', 'Filter', 'FilterAll', 'LogChat', 'Interaction'];
  // Each client's settings, by the setup.ini key the game reads them from (both trees' Configuration.cpp), with the
  // values the game can hold. 0.0.28: the settings panel's switches. 0.3.29K: the panel's (Sound and Music are
  // volumes there, which the panel steps 100, 0, 50) and the window menu's Widget, Minimap and Game items.
  const SETTINGS = {
    '0.0.28': {
      Sound: onOff, Music: onOff, Keyboard: upTo(3), Language: upTo(3),
      ...Object.fromEntries(SWITCHES.map((key) => [key, onOff])),
    },
    '0.3.29k': {
      Sound: upTo(100), Music: upTo(100), Keyboard: upTo(3), Language: upTo(3),
      ...Object.fromEntries(SWITCHES.map((key) => [key, onOff])),
      StatusWidget: upTo(3), MinimapMode: upTo(2),
      ...Object.fromEntries(['MinimapIcons', 'MinimapGrid', 'AutoDropGamebarsDamage', 'AutoDropGamebarsRecover',
        'AutoDropGamebarsExp', 'ElementalIcons', 'ExtendedTooltip', 'ShowBaloonName', 'ShowGridCursor', 'WasdKeys',
        'AlwaysGhost'].map((key) => [key, onOff])),
    },
  };

  // Everything kept, by client version; {} when there is nothing to read or it is not ours.
  function readAll() {
    try {
      const parsed = JSON.parse(window.localStorage.getItem(STORAGE_KEY) ?? '{}');
      return parsed && typeof parsed === 'object' && !Array.isArray(parsed) ? parsed : {};
    } catch {
      return {};
    }
  }

  // The client's kept settings that it can hold, each a string as setup.ini writes it.
  function kept(client) {
    const valid = SETTINGS[client];
    const stored = readAll()[client];
    const settings = {};
    if (!valid || !stored || typeof stored !== 'object') return settings;
    for (const [key, check] of Object.entries(valid)) {
      if (Object.hasOwn(stored, key) && typeof stored[key] === 'string' && check(stored[key])) {
        settings[key] = stored[key];
      }
    }
    return settings;
  }

  function keep(client, settings) {
    const all = readAll();
    all[client] = settings;
    try {
      window.localStorage.setItem(STORAGE_KEY, JSON.stringify(all));
    } catch {
      // Not kept: the change lasts until the page closes.
    }
  }

  // A setup.ini line's key as both parsers take it: what comes before the first '=', spaces out, upper case.
  function keyOf(line) {
    const equals = line.indexOf('=');
    return equals < 0 ? null : line.slice(0, equals).replace(/[ \r]/g, '').toUpperCase();
  }

  // "Key=value" lines (the game's report) as { Key: value }.
  function parseLines(text) {
    const settings = {};
    for (const line of String(text).split('\n')) {
      const equals = line.indexOf('=');
      if (equals > 0) settings[line.slice(0, equals)] = line.slice(equals + 1).trim();
    }
    return settings;
  }

  // The client's player settings for one page: `apply` puts the kept ones into the site's setup.ini (bytes in, bytes
  // out), with `extra` (the page's own choices for the game, such as the theme: verity-settings.js) over them, and
  // from then on the settings the game reports changed are kept.
  function forClient(client) {
    const valid = SETTINGS[client] ?? {};
    let reported = null;
    window.addEventListener('verity-game-settings', (event) => {
      const now = parseLines(event.detail && event.detail.lines);
      // The first report is what the game read at its start: nothing the player changed.
      const before = reported;
      reported = now;
      if (!before) return;
      const changed = Object.keys(now).filter((key) => now[key] !== before[key] && valid[key] && valid[key](now[key]));
      if (changed.length === 0) return;
      const settings = kept(client);
      for (const key of changed) settings[key] = now[key];
      keep(client, settings);
    });
    return {
      apply(bytes, extra = {}) {
        const settings = { ...kept(client), ...extra };
        const keys = Object.keys(settings);
        if (keys.length === 0) return bytes;
        // Latin-1 both ways, so every other byte of the site's file comes through as it was.
        let text = Array.from(bytes, (byte) => String.fromCharCode(byte)).join('');
        // The site's lines for the same keys go: 0.0.28's parser can only turn a setting away from its default, so
        // a site's Music=off line would win over a kept Music=on whatever came after it.
        const ours = new Set(keys.map((key) => key.toUpperCase()));
        text = text.split('\n').filter((line) => !ours.has(keyOf(line))).join('\n');
        if (text.length > 0 && !text.endsWith('\n')) text += '\n';
        text += '# Kept by this browser: the settings the player changed in game (verity-game-settings.js)\n';
        for (const key of keys) text += `${key}=${settings[key]}\n`;
        return Uint8Array.from(text, (char) => char.charCodeAt(0));
      },
    };
  }

  window.verityGameSettings = { STORAGE_KEY, forClient, kept };
})();
