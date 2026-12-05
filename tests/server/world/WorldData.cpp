#include "world/WorldData.h"

#include "world/Protocol.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>

namespace verity::test {

namespace {

struct Field {
    const char* name;
    int offset; // 1-based, after the name (and the chant): the loader's name_end + offset
    int width;
};

struct Kind {
    const char* file;
    const char* magic;
    int fieldBytes;
    std::vector<Field> fields;
};

// The offsets and widths are the loaders' DecodeNumber(data.SubString(name_end + offset, width)) calls, in their
// parameter order. EIF's class requirement (40, 2) and strength requirement (41, 2) overlap in the original loader;
// the writer writes them in that order, as a file the original read would have them.
const Kind& kind(const std::string& name)
{
    static const Kind eif{"dat001.eif",
                          "EIF",
                          58,
                          {{"graphic_id", 1, 2},
                           {"type", 3, 1},
                           {"subtype", 4, 1},
                           {"special", 5, 1},
                           {"hp", 6, 2},
                           {"tp", 8, 2},
                           {"min_damage", 10, 2},
                           {"max_damage", 12, 2},
                           {"accuracy", 14, 2},
                           {"evade", 16, 2},
                           {"armor", 18, 2},
                           {"return_damage", 20, 1},
                           {"strength", 21, 1},
                           {"intelligence", 22, 1},
                           {"wisdom", 23, 1},
                           {"agility", 24, 1},
                           {"constitution", 25, 1},
                           {"charisma", 26, 1},
                           {"light_resistance", 27, 1},
                           {"dark_resistance", 28, 1},
                           {"earth_resistance", 29, 1},
                           {"air_resistance", 30, 1},
                           {"water_resistance", 31, 1},
                           {"fire_resistance", 32, 1},
                           {"spec_value", 33, 3},
                           {"spec2", 36, 1},
                           {"spec3", 37, 1},
                           {"level_requirement", 38, 2},
                           {"class_requirement", 40, 2},
                           {"strength_requirement", 41, 2},
                           {"intelligence_requirement", 44, 2},
                           {"wisdom_requirement", 46, 2},
                           {"agility_requirement", 48, 2},
                           {"constitution_requirement", 50, 2},
                           {"charisma_requirement", 52, 2},
                           {"element", 54, 1},
                           {"element_damage", 55, 1},
                           {"weight", 56, 1},
                           {"weapon_target_area", 57, 1},
                           {"size", 58, 1}}};
    static const Kind enf{"dtn001.enf",
                          "ENF",
                          39,
                          {{"graphic_id", 1, 2},
                           {"race", 3, 1},
                           {"boss", 4, 2},
                           {"child", 6, 2},
                           {"npc_type", 8, 2},
                           {"behavior_id", 10, 2},
                           {"hp", 12, 3},
                           {"tp", 15, 2},
                           {"min_damage", 17, 2},
                           {"max_damage", 19, 2},
                           {"accuracy", 21, 2},
                           {"evade", 23, 2},
                           {"armor", 25, 2},
                           {"return_damage", 27, 1},
                           {"element", 28, 2},
                           {"element_damage", 30, 2},
                           {"element_weakness", 32, 2},
                           {"element_weakness_damage", 34, 2},
                           {"level", 36, 1},
                           {"experience", 37, 3}}};
    // ESF: base = name_length + chant_length + 2; the fields at base + 1 ... (Skillvalues.cpp AddRecord's order)
    static const Kind esf{"dsl001.esf",
                          "ESF",
                          50,
                          {{"icon_id", 1, 2},
                           {"graphic_id", 3, 2},
                           {"tp_cost", 5, 2},
                           {"sp_cost", 7, 2},
                           {"cast_time", 9, 1},
                           {"nature", 10, 1},
                           {"esf_constant", 11, 1},
                           {"skill_type", 12, 3},
                           {"element", 15, 1},
                           {"element_power", 16, 2},
                           {"target_restrict", 18, 1},
                           {"target_type", 19, 1},
                           {"target_time", 20, 1},
                           {"skill_range_area", 21, 1},
                           {"max_skill_level", 22, 2},
                           {"min_damage", 24, 2},
                           {"max_damage", 26, 2},
                           {"accuracy", 28, 2},
                           {"evade", 30, 2},
                           {"armor", 32, 2},
                           {"return_damage", 34, 1},
                           {"hp_heal", 35, 2},
                           {"tp_heal", 37, 2},
                           {"sp_heal", 39, 1},
                           {"str", 40, 2},
                           {"intl", 42, 2},
                           {"wis", 44, 2},
                           {"agi", 46, 2},
                           {"con", 48, 2},
                           {"cha", 50, 2}}};
    static const Kind ecf{"dat001.ecf",
                          "ECF",
                          14,
                          {{"parent_type", 1, 1},
                           {"stat_group", 2, 1},
                           {"str", 3, 2},
                           {"intl", 5, 2},
                           {"wis", 7, 2},
                           {"agi", 9, 2},
                           {"con", 11, 2},
                           {"cha", 13, 2}}};
    if (name == "eif") {
        return eif;
    }
    if (name == "enf") {
        return enf;
    }
    if (name == "esf") {
        return esf;
    }
    return ecf;
}

} // namespace

std::string EncodeRecord(const char* kindName, const PubRecord& record)
{
    const Kind& k = kind(kindName);
    std::string fields(static_cast<std::size_t>(k.fieldBytes), static_cast<char>(eo::kEmpty)); // every field 0
    for (const auto& [name, value] : record.fields) {
        const Field* found = nullptr;
        for (const Field& f : k.fields) {
            if (name == f.name) {
                found = &f;
            }
        }
        if (found == nullptr) {
            ADD_FAILURE() << kindName << " has no field " << name;
            continue;
        }
        fields.replace(static_cast<std::size_t>(found->offset - 1), static_cast<std::size_t>(found->width),
                       eo::EncodeNumber(static_cast<unsigned long>(value), found->width));
    }
    std::string out = eo::EncodeNumber(record.name.size(), 1);
    if (std::string(kindName) == "esf") {
        out += eo::EncodeNumber(record.chant.size(), 1) + record.name + record.chant;
    } else {
        out += record.name;
    }
    return out + fields;
}

void WritePubFiles(const std::filesystem::path& root, const WorldData& data)
{
    std::filesystem::create_directories(root / "pub");
    const std::pair<const char*, const std::vector<PubRecord>*> all[] = {
        {"eif", &data.items}, {"enf", &data.npcs}, {"esf", &data.spells}, {"ecf", &data.classes}};
    for (const auto& [name, records] : all) {
        const Kind& k = kind(name);
        std::string file = std::string(k.magic) + eo::EncodeNumber(1, 2) + eo::EncodeNumber(1, 2) +
                           eo::EncodeNumber(records->size(), 2) + eo::EncodeNumber(1, 1);
        for (const PubRecord& r : *records) {
            file += EncodeRecord(name, r);
        }
        std::ofstream(root / "pub" / k.file, std::ios::binary) << file;
    }
    std::filesystem::create_directories(root / "maps");
    for (const auto& [id, map] : data.maps) {
        std::string name = std::to_string(id);
        name.insert(0, 5 - std::min<std::size_t>(5, name.size()), '0');
        std::ofstream(root / "maps" / (name + ".emf"), std::ios::binary) << EncodeMap(map);
    }
}

std::string EncodeMap(const MapSpec& map)
{
    auto n = [](int value, int width) { return eo::EncodeNumber(static_cast<unsigned long>(value), width); };
    // The header, 1-based as LoadMap's SubString reads it: "EMF", the checksum (4, 2) and (6, 2), the type (32), the
    // timed effect (33), width - 1 (38), height - 1 (39), scrolling (43), the relog tile (44, 45); 0 elsewhere.
    std::string header(46, static_cast<char>(eo::kEmpty));
    header.replace(0, 3, "EMF");
    header.replace(3, 2, n(1, 2));
    header.replace(5, 2, n(1, 2));
    header.replace(32, 1, n(map.timedEffect, 1));
    header.replace(37, 1, n(map.width - 1, 1));
    header.replace(38, 1, n(map.height - 1, 1));
    header.replace(42, 1, n(1, 1));
    std::string out = header + n(static_cast<int>(map.npcs.size()), 1);
    for (const NpcSpawn& s : map.npcs) {
        out += n(s.x, 1) + n(s.y, 1) + n(s.npc, 2) + n(s.spawnType, 1) + n(s.time, 2) + n(s.amount, 1);
    }
    out += n(0, 1) + n(0, 1); // no door keys, no chest spawns
    std::map<int, std::vector<TileSpec>> rows;
    for (const TileSpec& t : map.tiles) {
        rows[t.y].push_back(t);
    }
    out += n(static_cast<int>(rows.size()), 1);
    for (const auto& [y, tiles] : rows) {
        out += n(y, 1) + n(static_cast<int>(tiles.size()), 1);
        for (const TileSpec& t : tiles) {
            out += n(t.x, 1) + n(t.code, 1);
        }
    }
    // The warps by row: the row's y and count, then 8 bytes a warp: x, the map (2), x and y there, the level it needs,
    // the key (2; 0, none)
    std::map<int, std::vector<WarpSpec>> warpRows;
    for (const WarpSpec& w : map.warps) {
        warpRows[w.y].push_back(w);
    }
    out += n(static_cast<int>(warpRows.size()), 1);
    for (const auto& [y, warps] : warpRows) {
        out += n(y, 1) + n(static_cast<int>(warps.size()), 1);
        for (const WarpSpec& w : warps) {
            out += n(w.x, 1) + n(w.map, 2) + n(w.toX, 1) + n(w.toY, 1) + n(w.level, 1) + n(w.door, 2);
        }
    }
    return out;
}

} // namespace verity::test
