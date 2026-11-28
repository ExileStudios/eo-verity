// Map tiles on the game's 640 x 480 frame.

/**
 * The game pixel whose tile is (dx, dy) from the tile the view is centred on (the player's, standing): the inverse
 * of MapController::UpdateCursorTile (client/game/MapProtection.cpp), at the middle of the tile's range.
 */
export function tilePixel(dx, dy) {
  const a = 16 * (dx + dy + 49) + 14;
  const b = 16 * (dx - dy + 29) + 2;
  return [2 * b - 620, a - 640];
}

/**
 * Whether a left click at game pixel [x, y] lands on the npc instead of the map, with the player standing at own:
 * the box GameController's click test (client/game/Sys_mouse.cpp) gives an npc, frame_width wide about its tile's
 * middle and up to 70 high above its foot, from Module.verityWorld's w and h. Such a click talks to the npc or does
 * nothing; it never walks, so a tile under another npc's box is not one a tap can walk to.
 */
export function npcTakesClick(npc, own, [x, y]) {
  if (!(npc.w > 0 && npc.h > 0)) return false;
  const dx = npc.x - own.x;
  const dy = npc.y - own.y;
  const npcX = 32 * (dx - dy) + 319;
  const npcY = 16 * (dx + dy) + 160;
  const half = Math.trunc(npc.w / 2);
  return npcX - half <= x && npcX + half >= x && npcY - Math.min(npc.h, 70) <= y && npcY + 5 >= y;
}
