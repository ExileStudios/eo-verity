// A-WARPLEVELS: [game] ignore_warp_levels. Every warp of every map loses its level requirement, by changing the map
// files' bytes as the server reads them: the server's own checks then pass (Packets.cpp Walk_Execute and
// Player_CheckIdleWarp compare the player's level with the parsed level), and the clients, which make the same check
// from their own copy of the map (Ctrl_game.cpp, Pathfinder.cpp, both GameClients), get the changed copy through the
// original's own map download, since the changed file carries a changed id. No map file on disk is touched.
#pragma once

#include <string>

namespace verity::maps {

// Sets the level byte of every warp record in `emf` (a maps/<id>.emf file, laid out as Mapcontrol.cpp LoadMap reads
// it) to 0, and when any warp had a level, changes the file's id (the checksum in its header, bytes 4 to 7, which
// the server sends in WELCOME and every warp to another map, and the client compares with its own file's) to
// ChangedMapId of it, so that a client holding the original file downloads this one. A file with no levelled warp,
// or one this walk cannot read to the end of its warps (not EMF, or cut short), is left as it is. Returns whether it
// changed anything. Calling it again on its own result changes nothing.
bool ClearWarpLevels(std::string& emf);

// A map id as two numbers, the header's checksum at bytes 4-5 and 6-7 (EO numbers of two bytes, 0 to 64008).
struct MapId {
    int high = 0;
    int low = 0;
    bool operator==(const MapId&) const = default;
};
// The id a file with its warp levels cleared carries: the high half moved by half of the range, the low half kept.
// Never the original id, and the same every time, so a client downloads the changed file once.
MapId ChangedMapId(MapId original);

} // namespace verity::maps
