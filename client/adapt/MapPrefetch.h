// A map's graphics before its first frame (docs/client/ADAPTATIONS.md, A013).
#pragma once

// Called at the end of PacketProcessor::ParseNearbyEntities, which follows the map file's load on entering the game
// and on every warp: gets every bitmap the loaded map draws (its ground, overlay, wall, object, mask, top and shadow
// tiles) and those of the npcs and items around the player here before the game draws the map, so it draws from
// memory as the original drew from its disk. The game waits meanwhile, on the screen it shows while loading. Then
// the bitmaps of the maps this one warps to start coming at low priority, so the next warp most likely finds them.
void VerityPrefetchMapGraphics();
