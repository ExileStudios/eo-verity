// The data a World loads, authored by the tests: pub records (items, npcs, spells, classes) written as the server's
// own loaders read them (Itemvalues.cpp, Npcvalues.cpp, Skillvalues.cpp, Classvalues.cpp Load), with nothing taken
// from the licensed game data. A field a record does not set is 0.
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace verity::test {

struct PubRecord {
    std::string name;
    std::map<std::string, long> fields; // by the loader's parameter names (Itemvalues.h AddItem ...)
    std::string chant;                  // spells only
};

// One npc spawn of a map: `amount` npcs of ENF id `npc` at (x, y), spawn type and respawn time as the EMF has them.
struct NpcSpawn {
    int x = 0;
    int y = 0;
    int npc = 1;
    int spawnType = 7; // 7 stands still; 0 to 6 walk
    int time = 1;      // seconds before the first spawn and between respawns
    int amount = 1;
};

// A tile with a special code (MapTileSpec_*, Mapcontrol.h): a wall (1), a chair, a chest ...
struct TileSpec {
    int x = 0;
    int y = 0;
    int code = 1;
};

// A warp on a map (8 bytes in the EMF): from (x, y) to `map` at (toX, toY), for players of `level` and up; a `door`
// of 1 is a door with no key.
struct WarpSpec {
    int x = 0;
    int y = 0;
    int map = 1;
    int toX = 0;
    int toY = 0;
    int level = 0;
    int door = 0;
};

// A map as Mapcontrol.cpp LoadMap reads maps/<id>.emf: the 46-byte header (size, type, relog), then the npc
// spawns, no door keys, no chest spawns, the special tiles by row, the warps by row.
struct MapSpec {
    int width = 10;
    int height = 10;
    int timedEffect = 0; // the header's byte 33: 1 HP drain, 2 TP drain, 3 to 6 quakes (Mapcontrol.cpp LoadMap)
    std::vector<NpcSpawn> npcs;
    std::vector<TileSpec> tiles;
    std::vector<WarpSpec> warps;
};

struct WorldData {
    std::vector<PubRecord> items;
    std::vector<PubRecord> npcs;
    std::vector<PubRecord> spells;
    std::vector<PubRecord> classes{PubRecord{"Peasant", {}, {}}}; // class 1: every new character's
    // Map 1, where a new character starts (server.ini's startmap, startx and starty default to 1, 1 and 1).
    std::map<int, MapSpec> maps{{1, MapSpec{}}};
};

// Writes pub/dat001.eif, dtn001.enf, dsl001.esf and dat001.ecf for `data` (each list in one file; an empty one has
// a header with count 0, which ends its loader), and maps/<id>.emf for each map. Fails the test on a field name its
// kind does not have.
void WritePubFiles(const std::filesystem::path& root, const WorldData& data);
// One map's bytes as LoadMap reads them.
std::string EncodeMap(const MapSpec& map);
// One record's bytes as its loader reads them (for tests of the writer itself).
std::string EncodeRecord(const char* kind, const PubRecord& record);

} // namespace verity::test
