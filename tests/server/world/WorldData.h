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

struct WorldData {
    std::vector<PubRecord> items;
    std::vector<PubRecord> npcs;
    std::vector<PubRecord> spells;
    std::vector<PubRecord> classes{PubRecord{"Peasant", {}, {}}}; // class 1: every new character's
};

// Writes pub/dat001.eif, dtn001.enf, dsl001.esf and dat001.ecf for `data` (each list in one file; an empty one has
// a header with count 0, which ends its loader). Fails the test on a field name its kind does not have.
void WritePubFiles(const std::filesystem::path& root, const WorldData& data);
// One record's bytes as its loader reads them (for tests of the writer itself).
std::string EncodeRecord(const char* kind, const PubRecord& record);

} // namespace verity::test
