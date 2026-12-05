// A-ARENAS: the original's built-in arenas as an arena file holds them, in the order MainForm.cpp FormCreate adds
// them (AddArenaSpawn for each spawn, then SetArenaBlock for the two rooms). Written from those lines, so a file made
// from this list is the built-in set exactly: spawn_time 60 (the original's round), min_players 4 (AddArenaSpawn's
// arena_block) or 2 (SetArenaBlock), every arena active.
#pragma once

#include "arenas/ArenaFile.h"

#include <vector>

namespace verity::test {

inline arenas::ArenaFile BuiltInArenas()
{
    using arenas::Arena;
    using arenas::ArenaSpawn;
    const std::vector<ArenaSpawn> mainArena{{11, 44, 12, 24}, {13, 44, 12, 17}, {15, 44, 12, 10}, {17, 44, 18, 24},
                                            {19, 44, 18, 10}, {21, 44, 24, 24}, {23, 44, 24, 17}, {25, 44, 24, 10}};
    const std::vector<ArenaSpawn> room{{17, 9, 14, 10}, {17, 11, 6, 10}};
    const std::vector<ArenaSpawn> smallArena{
        {18, 39, 16, 12}, {20, 39, 16, 28}, {22, 39, 22, 20}, {24, 39, 28, 28}, {26, 39, 28, 12}};
    arenas::ArenaFile file;
    file.version = 1; // as Data Studio writes it (rid 0: the server does not read it)
    file.arenas.push_back(Arena{46, 1, 60, 4, mainArena});   // MapId_PvpMainArena, the default block
    file.arenas.push_back(Arena{137, 1, 60, 2, room});       // MapId_PvpRoom1, SetArenaBlock(.., 2)
    file.arenas.push_back(Arena{138, 1, 60, 2, room});       // MapId_PvpRoom2, SetArenaBlock(.., 2)
    file.arenas.push_back(Arena{183, 1, 60, 4, smallArena}); // MapId_SmallArena2, the default block
    file.arenas.push_back(Arena{184, 1, 60, 4, smallArena}); // MapId_SmallArena1, the default block
    return file;
}

} // namespace verity::test
