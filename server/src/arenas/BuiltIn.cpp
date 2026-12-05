#include "arenas/BuiltIn.h"

#include <cstddef>
#include <vector>

namespace verity::arenas {

ArenaFile BuiltIn()
{
    // [code: MainForm.cpp FormCreate] the original's 22 AddArenaSpawn and 2 SetArenaBlock lines
    const std::vector<ArenaSpawn> mainArena{{11, 44, 12, 24}, {13, 44, 12, 17}, {15, 44, 12, 10}, {17, 44, 18, 24},
                                            {19, 44, 18, 10}, {21, 44, 24, 24}, {23, 44, 24, 17}, {25, 44, 24, 10}};
    const std::vector<ArenaSpawn> room{{17, 9, 14, 10}, {17, 11, 6, 10}};
    const std::vector<ArenaSpawn> smallArena{
        {18, 39, 16, 12}, {20, 39, 16, 28}, {22, 39, 22, 20}, {24, 39, 28, 28}, {26, 39, 28, 12}};
    ArenaFile file;
    file.version = 1;                                                                        // as Data Studio writes it
    file.arenas.push_back(Arena{46, 1, kOriginalSeconds, kOriginalMinPlayers, mainArena});   // MapId_PvpMainArena
    file.arenas.push_back(Arena{137, 1, kOriginalSeconds, 2, room});                         // MapId_PvpRoom1
    file.arenas.push_back(Arena{138, 1, kOriginalSeconds, 2, room});                         // MapId_PvpRoom2
    file.arenas.push_back(Arena{183, 1, kOriginalSeconds, kOriginalMinPlayers, smallArena}); // MapId_SmallArena2
    file.arenas.push_back(Arena{184, 1, kOriginalSeconds, kOriginalMinPlayers, smallArena}); // MapId_SmallArena1
    return file;
}

bool RunsAsBuiltIn(const ArenaFile& file)
{
    const ArenaFile builtIn = BuiltIn();
    if (file.arenas.size() != builtIn.arenas.size()) {
        return false;
    }
    for (std::size_t i = 0; i < file.arenas.size(); ++i) {
        const Arena& a = file.arenas[i];
        const Arena& b = builtIn.arenas[i];
        if (a.map != b.map || (a.active != 0) != (b.active != 0) || Seconds(a.spawnTime) != Seconds(b.spawnTime) ||
            a.minPlayers != b.minPlayers || a.spawns != b.spawns) {
            return false;
        }
    }
    return true;
}

} // namespace verity::arenas
