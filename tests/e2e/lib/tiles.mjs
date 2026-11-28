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
