// A-ARENAS: the arenas of pub/dta001.eaf (ArenaFile.h), added where the original adds its built-in ones, and the
// seconds between each arena's rounds. Built with the units it calls (MapContainer), as src/viewedge is.
#include <vcl.h>

#include "Map.h"
#include "Mapcontrol.h"
#include "verity_port.h"

#include "ArenaFile.h"

#include <map>
#include <optional>
#include <string>
#include <tuple>

namespace verity::arenas {

namespace {

// Set by AddFileArenas at each start-up (a World of the tests is one), read by the event tick.
std::map<int, int> gSeconds; // map id -> seconds between rounds, for the file's active arenas only
std::string gRefusal;
std::string gDescription = "built in";

std::string tile(int x, int y)
{
    return "(" + std::to_string(x) + ", " + std::to_string(y) + ")";
}

// What the loaded maps refuse in the file: a map that is not loaded, a tile outside its map, a map twice.
std::string checkMaps(const ArenaFile& file, MapContainer* map_control)
{
    std::map<int, int> seen; // map id -> the arena (from 1) that names it
    for (std::size_t i = 0; i < file.arenas.size(); ++i) {
        const Arena& arena = file.arenas[i];
        const std::string record = "arena " + std::to_string(i + 1);
        const int id = arena.map;
        if (id < 1 || id > static_cast<int>(map_control->maps.size()) || map_control->maps[id - 1].width == 0) {
            std::string name = std::to_string(id);
            name.insert(0, name.size() < 5 ? 5 - name.size() : 0, '0');
            return record + ": map " + std::to_string(id) + " is not one of the server's maps (no maps/" + name +
                   ".emf loaded, up to server.ini's maxmaps)";
        }
        if (const auto [it, added] = seen.emplace(id, static_cast<int>(i + 1)); !added) {
            return record + ": map " + std::to_string(id) + " is already arena " + std::to_string(it->second);
        }
        const MapItem& map = map_control->maps[id - 1];
        const auto inside = [&map](int x, int y) { return x < map.width && y < map.height; };
        for (std::size_t s = 0; s < arena.spawns.size(); ++s) {
            const ArenaSpawn& spawn = arena.spawns[s];
            for (const auto& [what, x, y] : {std::tuple{"origin", spawn.originX, spawn.originY},
                                             std::tuple{"destination", spawn.destinationX, spawn.destinationY}}) {
                if (!inside(x, y)) {
                    return record + " (map " + std::to_string(id) + "), spawn " + std::to_string(s + 1) + ": the " +
                           what + " " + tile(x, y) + " is outside the map, whose tiles are (0, 0) to " +
                           tile(map.width - 1, map.height - 1);
                }
            }
        }
    }
    return {};
}

} // namespace

int AddFileArenas(MapContainer* map_control)
{
    gSeconds.clear();
    gRefusal.clear();
    gDescription = "built in (no pub/" + std::string(kFileName) + ")";
    std::optional<ArenaFile> file;
    try {
        file = Load("pub");
    } catch (const ArenaFileError& e) {
        gRefusal = e.what();
    }
    if (gRefusal.empty() && !file) {
        return 0;
    }
    if (gRefusal.empty()) {
        if (const std::string problem = checkMaps(*file, map_control); !problem.empty()) {
            gRefusal = "pub/" + std::string(kFileName) + ": " + problem;
        }
    }
    if (!gRefusal.empty()) {
        Application->Terminate();
        return -1;
    }
    // an arena that is off adds nothing; its seconds are set before its spawns, which draw the countdown, random(S)
    int active = 0;
    for (const Arena& arena : file->arenas) {
        if (arena.active == 0) {
            continue;
        }
        ++active;
        gSeconds[arena.map] = Seconds(arena.spawnTime);
        // the original's calls, in its order: each spawn (the first makes the map an arena with block 4 and each draws
        // the countdown again), then the block
        for (const ArenaSpawn& spawn : arena.spawns) {
            map_control->AddArenaSpawn(arena.map, spawn.originX, spawn.originY, spawn.destinationX, spawn.destinationY);
        }
        map_control->SetArenaBlock(arena.map, arena.minPlayers);
    }
    gDescription = std::to_string(file->arenas.size()) + " from pub/" + std::string(kFileName) + " (" +
                   std::to_string(active) + " active)";
    return 1;
}

int RoundSeconds(int map_id)
{
    const auto it = gSeconds.find(map_id);
    return it == gSeconds.end() ? kOriginalSeconds : it->second;
}

std::string Refusal()
{
    return gRefusal;
}

std::string Describe()
{
    return gDescription;
}

} // namespace verity::arenas
