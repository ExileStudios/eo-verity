// Dialog coverage: every dialog an npc or a map tile (chest, locker, board, jukebox) opens in the original, and the
// paperdoll, each in its own session against one local game server. A first session makes the player
// (flows/new-player.steps) and closes its one-time safety comment; then, per dialog, the character is put below that
// npc or tile in the game data (lib/seed.mjs), logs in, clicks it, and closes the dialog with its own button. A
// dialog passes when a server reply of its family arrived (NAME-packets.json), its button closed it (NAME-open.png
// and NAME-closed.png differ in at least CLOSED_CHANGE of their pixels), and the session had no page error. The
// places come from the game data's pub/dtn001.enf (types: Npcvalues.h NpcType_*) and maps/*.emf (npc spawns and
// special tiles, server/src/game/Mapcontrol.cpp).
//
// Usage: node dialogs.mjs <build dir> [--out DIR] [--only name,name] [--reuse]
// --reuse keeps the last run's server folder and its player (no new-player session).
// Prints "DIALOGS RESULT ok" when every dialog opened and closed.
import { execFileSync } from 'node:child_process';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { decodePng } from './lib/png.mjs';
import { tilePixel } from './lib/tiles.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');
const SESSION_TIMEOUT_MS = 600_000;
const ATTEMPTS = 2;
// The share of pixels that must change between the open and the closed frame: the window went away.
const CLOSED_CHANGE = 0.02;
// A figure's middle above its tile's (Sys_mouse.cpp: the player menu's hit box runs 58 pixels up).
const FIGURE_ABOVE_TILE = 25;

// The share of pixels that differ between two screenshots of the game's frame.
function changed(a, b) {
  if (!existsSync(a) || !existsSync(b)) return 0;
  const one = decodePng(a);
  const two = decodePng(b);
  if (one.pixels.length !== two.pixels.length) return 1;
  let differ = 0;
  for (let i = 0; i < one.pixels.length; i += one.channels) {
    if (one.pixels[i] !== two.pixels[i] || one.pixels[i + 1] !== two.pixels[i + 1]
      || one.pixels[i + 2] !== two.pixels[i + 2]) differ++;
  }
  return differ / (one.pixels.length / one.channels);
}

// One npc per service type (its id in pub/dtn001.enf: the step npc:ID finds it wherever it has walked) and one tile
// per kind: where it is (map, x, y), how far below it the player stands (the server opens a chest or a locker only
// from an adjacent tile), the family of the reply that opens its dialog, and the dialog's button that closes it.
// The buttons, as each window draws them: the large list window's Cancel (Ctrl_dialog.cpp), the small one's, the
// barber's, the chest's, the board's, and a message box's OK.
const CANCEL = [190, 280];
const SMALL_CANCEL = [322, 240];
const BARBER_CANCEL = [425, 218];
const CHEST_CANCEL = [172, 265];
const BOARD_CANCEL = [502, 282];
const JUKEBOX_CANCEL = [322, 225];
const BOX_OK = [418, 197];
const PAPERDOLL_OK = [455, 280];
export const DIALOGS = [
  { name: 'shop', npc: 22, what: 'Shop Bob', map: 24, x: 5, y: 2, opens: 'in OP_SHOP ', close: CANCEL },
  { name: 'inn', npc: 156, what: 'Estaq Innkeeper', map: 68, x: 3, y: 4, opens: 'in OP_INN ', close: CANCEL },
  { name: 'bank', npc: 16, what: 'Bank Bob', map: 84, x: 9, y: 5, opens: 'in OP_BANK ', close: SMALL_CANCEL },
  { name: 'barber', npc: 32, what: 'Babs Haircutter', map: 51, x: 4, y: 7, opens: 'in OP_BARBER ',
    close: BARBER_CANCEL },
  { name: 'guild', npc: 46, what: 'Guild Bob', map: 108, x: 8, y: 2, opens: 'in OP_GUILD ', close: CANCEL },
  { name: 'priest', npc: 114, what: 'Priest', map: 15, x: 6, y: 8, opens: 'in OP_PRIEST ', close: BOX_OK },
  { name: 'law', npc: 115, what: 'Law Bob', map: 157, x: 5, y: 2, opens: 'in OP_LAW ', close: CANCEL },
  { name: 'trainer', npc: 116, what: 'Aeven Skill Master', map: 156, x: 6, y: 7, opens: 'in OP_SKILL ',
    close: CANCEL },
  { name: 'quest', npc: 266, what: 'Aeven Captain', map: 2, x: 4, y: 6, opens: 'in OP_QUEST ', close: CANCEL },
  { name: 'chest', what: 'a chest', map: 14, x: 5, y: 12, below: 1, opens: 'in OP_CHEST ',
    close: CHEST_CANCEL },
  { name: 'locker', what: 'a locker', map: 84, x: 14, y: 1, below: 1, opens: 'in OP_LOCKER ', close: CANCEL },
  { name: 'board', what: 'a board', map: 5, x: 12, y: 43, opens: 'in OP_MSGBOARD ', close: BOARD_CANCEL },
  { name: 'jukebox', what: 'the jukebox', map: 14, x: 16, y: 1, opens: 'in OP_MUSIC AC_OPEN',
    close: JUKEBOX_CANCEL },
  // The paperdoll: a right click on the player's own figure asks for it (Sys_mouse.cpp); a right click on an npc
  // opens nothing in the original (the player menu is for players only), so no paperdoll may be asked for.
  // Another player's paperdoll, through the player menu, is in duo.mjs's flows.
  { name: 'paperdoll-own', what: 'her own figure', map: 24, x: 5, y: 2, act: 'rclick:own',
    opens: 'in OP_PAPERDOLL ', close: PAPERDOLL_OK },
  { name: 'paperdoll-npc', npc: 22, what: 'Shop Bob, right click', map: 24, x: 5, y: 2, act: 'npc:22@right',
    never: 'out OP_PAPERDOLL ' },
];

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

function session(build, outDir, args) {
  try {
    const text = execFileSync(process.execPath, [join(HERE, 'client.mjs'), build, '--server', '--out', outDir,
      ...args], { cwd: HERE, encoding: 'utf8', timeout: SESSION_TIMEOUT_MS, windowsHide: true });
    return { ok: /CLIENT RESULT ok/.test(text), text };
  } catch (error) {
    return { ok: false, text: `${error.stdout || ''}${error.stderr || ''}${error.message}` };
  }
}

function main() {
  const build = process.argv[2];
  if (!build || build.startsWith('--')) throw new Error('usage: node dialogs.mjs <build dir> [--out DIR]');
  const outDir = resolve(option('--out', join(REPO, 'out', 'e2e-dialogs')));
  mkdirSync(outDir, { recursive: true });
  const only = option('--only', '').split(',').filter(Boolean);
  if (!process.argv.includes('--reuse')) {
    const made = session(build, outDir, ['--name', 'dialogs-player', '--steps-file', 'flows/new-player.steps',
      '--steps', 'click:418,197;wait:1000']); // the one-time safety comment's OK
    if (!made.ok) throw new Error(`dialogs: the player was not made:\n${made.text.slice(-2000)}`);
  }
  const results = [];
  for (const dialog of DIALOGS.filter((entry) => !only.length || only.includes(entry.name))) {
    const below = dialog.below || 2;
    const seed = join(outDir, `${dialog.name}.seed.json`);
    const at = { nav_map: dialog.map, nav_x: dialog.x, nav_y: dialog.y + below };
    writeFileSync(seed, JSON.stringify({ heroine: at }));
    const [ownX, ownY] = tilePixel(0, 0);
    const click = dialog.act === 'rclick:own' ? `rclick:${ownX},${ownY - FIGURE_ABOVE_TILE}`
      : dialog.act || (dialog.npc ? `npc:${dialog.npc}` : `click:${tilePixel(0, -below).join(',')}`);
    const close = dialog.close ? [`click:${dialog.close[0]},${dialog.close[1]}`] : [];
    const steps = ['wait:1500', click, 'wait:2500', 'shot:open', ...close, 'wait:1000', 'shot:closed'].join(';');
    const name = `dialog-${dialog.name}`;
    // Npcs walk, and another figure can stand where one was clicked: a case whose window did not open gets one more
    // session.
    let run;
    let counts;
    let opened;
    for (let attempt = 1; attempt <= ATTEMPTS; attempt++) {
      run = session(build, outDir, ['--server-reuse', '--seed', seed, '--name', name,
        '--steps-file', 'flows/enter-game.steps', '--steps', steps]);
      const packets = join(outDir, `${name}-packets.json`);
      counts = existsSync(packets) ? JSON.parse(readFileSync(packets, 'utf8')).counts : {};
      // A case with `never` passes when no packet of that kind went: nothing opened, so nothing closes.
      const sent = (prefix) => Object.keys(counts).some((key) => key.startsWith(prefix));
      opened = dialog.never ? !sent(dialog.never) : sent(dialog.opens);
      if (opened || dialog.never) break;
      console.log(`dialog ${dialog.name}: did not open on attempt ${attempt}`);
    }
    const change = changed(join(outDir, `${name}-open.png`), join(outDir, `${name}-closed.png`));
    const closed = dialog.never ? true : change >= CLOSED_CHANGE;
    results.push({ dialog: dialog.name, what: dialog.what, session: run.ok, opened, closed, change });
    const pass = run.ok && opened && closed;
    console.log(`dialog ${dialog.name} (${dialog.what}, map ${dialog.map}): ${pass ? 'ok' : 'FAIL'}`
      + `${opened ? '' : dialog.never ? ` (${dialog.never} went)` : ` (no ${dialog.opens})`}`
      + `${closed ? '' : ` (not closed: ${(100 * change).toFixed(1)}% changed)`}`
      + `${run.ok ? '' : ' (session failed)'}`);
    if (!run.ok) writeFileSync(join(outDir, `${name}.log`), run.text);
  }
  writeFileSync(join(outDir, 'dialogs.json'), JSON.stringify(results, null, 1) + '\n');
  const ok = results.length > 0 && results.every((result) => result.session && result.opened && result.closed);
  console.log(ok ? 'DIALOGS RESULT ok' : 'DIALOGS RESULT FAIL');
  process.exitCode = ok ? 0 : 1;
}

main();
