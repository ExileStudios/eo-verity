// Melee against npcs, as a player fights (test builds: the npcs and players in view come from Module.verityWorld,
// client/test_hooks/TestWorld.cpp): walk to a tile beside the nearest npc of the given ids, face it, swing with Ctrl,
// and keep at it, following the npc as it walks, until the server says it died. Used by lib/session.mjs (attack:).
import { decodeNumber } from './packets.mjs';
import { keySchedule, playKeys } from './keys.mjs';
import { tilePixel } from './tiles.mjs';

// The kill replies to the attacker (Packets.cpp, Attack_Execute): AC_CONFIRM when the kill levels the player up.
const KILL_REPLIES = new Set(['OP_NPC AC_HIT', 'OP_NPC AC_CONFIRM']);
// Any answer to a swing at an npc: its damage (a miss too), or the kill.
const HIT_REPLIES = new Set(['OP_NPC AC_RESULT', ...KILL_REPLIES]);
// A swing the server does not carry to the npc gets no answer at all (Attack_Execute stops at a tile it counts as
// blocked, and the client's view of the npc can lag the server's); seen as 95 unanswered swings at one snake. After
// this many unanswered swings that npc is left alone for SKIP_MS and the next nearest is fought.
const UNANSWERED_SWINGS = 3;
const SKIP_MS = 20_000;
// The kill reply's numbers in order: player, direction, npc index, the drop's id on the ground (0: no drop), its
// item, its tile x and y, its amount, the damage.
const KILL_FIELDS = [['player', 2], ['direction', 1], ['npc', 2], ['dropId', 2], ['item', 2], ['x', 1], ['y', 1],
  ['amount', 4], ['damage', 3]];
// The tiles beside an npc, tried in turn when one cannot be reached; the arrow that faces the npc from each.
const SIDES = [[-1, 0, 'ArrowRight'], [1, 0, 'ArrowLeft'], [0, -1, 'ArrowDown'], [0, 1, 'ArrowUp']];
const FACE_TAP_MS = 40;
const SWING_HOLD_MS = 100;
// A swing's animation and the original's action delay, before the next look at the world.
const SWING_SETTLE_MS = 600;
const WALK_SETTLE_MS = 700;
const POLL_MS = 150;
// The part of the 640 x 480 frame that shows the map, above the panels.
const MAP_BOTTOM = 300;

function readKill(data) {
  const kill = {};
  let at = 0;
  for (const [field, size] of KILL_FIELDS) {
    kill[field] = decodeNumber(data.slice(at, at + size));
    at += size;
  }
  return kill;
}

/**
 * Fights the nearest npc whose id is in `ids` until one dies (with `wantDrop`, until one dies and leaves a drop),
 * within `timeoutMs`. `click(x, y)` clicks a game pixel; `face(arrow)` turns her with a short tap of that arrow key
 * and `swing()` swings once with Ctrl (the keyboard by default; a phone's controls in mobile.mjs). Returns the kill:
 * { npc, dropId, item, x, y, amount, ... }.
 */
export async function huntNpc(page, { packets, ids, wantDrop, timeoutMs, click,
  face = (arrow) => playKeys(page, keySchedule(arrow, FACE_TAP_MS)),
  swing = () => playKeys(page, keySchedule('Control', SWING_HOLD_MS)) }) {
  const deadline = Date.now() + timeoutMs;
  let read = packets.events.length;
  let side = 0;
  let unanswered = 0;
  const skipped = new Map();
  for (;;) {
    for (; read < packets.events.length; read += 1) {
      const event = packets.events[read];
      if (event.dir !== 'in' || !HIT_REPLIES.has(event.name)) continue;
      unanswered = 0;
      if (!KILL_REPLIES.has(event.name) || !event.data) continue;
      const kill = readKill(event.data);
      if (!wantDrop || kill.dropId > 0) return kill;
    }
    if (Date.now() > deadline) {
      throw new Error(`no ${wantDrop ? 'kill with a drop' : 'kill'} of npc ${[...ids].join(',')} in ${timeoutMs} ms`);
    }
    const world = await page.evaluate(() => window.Module && Module.verityWorld);
    const own = world?.players.find((player) => player.own);
    const now = Date.now();
    const targets = (world?.npcs ?? [])
      .filter((npc) => ids.has(npc.id) && !(skipped.get(`${npc.x},${npc.y}`) > now));
    if (!own || own.walking || targets.length === 0) {
      await page.waitForTimeout(POLL_MS);
      continue;
    }
    const distance = (npc) => Math.abs(npc.x - own.x) + Math.abs(npc.y - own.y);
    const near = targets.reduce((best, npc) => (distance(npc) < distance(best) ? npc : best));
    const beside = SIDES.find(([dx, dy]) => near.x + dx === own.x && near.y + dy === own.y);
    if (beside) {
      if (near.walking) {
        await page.waitForTimeout(POLL_MS);
        continue;
      }
      if (unanswered >= UNANSWERED_SWINGS) {
        skipped.set(`${near.x},${near.y}`, now + SKIP_MS);
        unanswered = 0;
        continue;
      }
      unanswered += 1;
      // A short tap turns without stepping (the npc's tile is taken anyway); Ctrl swings the way she faces.
      await face(beside[2]);
      await page.waitForTimeout(POLL_MS);
      await swing();
      await page.waitForTimeout(SWING_SETTLE_MS);
      continue;
    }
    // Walk to a tile beside it: a click on that tile (the path finder); the next side when that one is off the map
    // view or cannot be reached.
    const [dx, dy] = SIDES[side % SIDES.length];
    side += 1;
    const [x, y] = tilePixel(near.x + dx - world.x, near.y + dy - world.y);
    if (x < 0 || x >= 640 || y < 0 || y >= MAP_BOTTOM) continue;
    await click(x, y);
    await page.waitForTimeout(WALK_SETTLE_MS);
  }
}
