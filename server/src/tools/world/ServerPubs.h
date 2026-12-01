// The server pubs as the original's loaders read them (EOSERV_IMPORT.md section 5):
//
//   pub/dts001.esf  shops          Shopvalues.cpp LoadShops
//   pub/dsm001.emf  skill masters  Learnvalues.cpp LoadSkillMasters
//   pub/din001.eid  inns           Innvalues.cpp LoadInns
//   pub/dtd001.edf  drops          Npcvalues.cpp LoadDrops
//   pub/ttd001.etf  npc talk       Npcvalues.cpp LoadTalk
//
// Each file is three magic letters and the records, no count. The original finds a shop, a skill master and an inn by
// its record's position, the NPC's vendor (behaviour) id - 1 (Shopvalues.cpp GetBuyPrice, Learnvalues.cpp GetSkill,
// Packets.cpp's inn handler), so the writer is given the records in index order. The readers here follow the loaders
// step for step, their loop conditions included, so `verify` sees what the original would load. With `eolib` they
// read as eo-protocol's server pub structs do (REOSERV's own files: the same byte layout): records while any bytes
// are left, none from an empty body.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace verity::tools::world {

inline constexpr const char* kShopsFile = "dts001.esf";
inline constexpr const char* kMastersFile = "dsm001.emf";
inline constexpr const char* kInnsFile = "din001.eid";
inline constexpr const char* kDropsFile = "dtd001.edf";
inline constexpr const char* kTalkFile = "ttd001.etf";

struct Trade {
    std::int64_t item = 0;
    std::int64_t buy = 0;
    std::int64_t sell = 0;
    std::int64_t maxAmount = 0;
    bool operator==(const Trade&) const = default;
};

struct Craft {
    std::int64_t item = 0;
    std::array<std::pair<std::int64_t, std::int64_t>, 4> ingredients{}; // (item, amount)
    bool operator==(const Craft&) const = default;
};

struct Shop {
    std::int64_t vendor = 0;
    std::string name;
    std::int64_t minLevel = 0;
    std::int64_t maxLevel = 0;
    std::int64_t classReq = 0;
    std::vector<Trade> trades;
    std::vector<Craft> crafts;
    bool operator==(const Shop&) const = default;
};

struct Skill {
    std::int64_t spell = 0;
    std::int64_t levelReq = 0;
    std::int64_t classReq = 0;
    std::int64_t price = 0;
    std::array<std::int64_t, 4> spellReqs{};
    std::array<std::int64_t, 6> statReqs{}; // str, int, wis, agi, con, cha
    bool operator==(const Skill&) const = default;
};

struct Master {
    std::int64_t vendor = 0;
    std::string name;
    std::int64_t minLevel = 0;
    std::int64_t maxLevel = 0;
    std::int64_t classReq = 0;
    std::vector<Skill> skills;
    bool operator==(const Master&) const = default;
};

struct Place {
    std::int64_t map = 0;
    std::int64_t x = 0;
    std::int64_t y = 0;
    bool operator==(const Place&) const = default;
};

struct Inn {
    std::int64_t vendor = 0;
    std::string name;
    Place spawn;
    Place sleep;
    std::int64_t alternateLevel = 0; // 0: no alternate spawn
    Place alternate;
    std::array<std::string, 3> questions;
    std::array<std::string, 3> answers;
    bool operator==(const Inn&) const = default;
};

struct Drop {
    std::int64_t item = 0;
    std::int64_t minAmount = 0;
    std::int64_t maxAmount = 0;
    std::int64_t rate = 0; // in 64,000
    bool operator==(const Drop&) const = default;
};

// One NPC's drops. A drop table keeps its NPCs in the order first read; WriteDrops writes them by NPC id.
struct NpcDrops {
    std::int64_t npc = 0;
    std::vector<Drop> drops;
    bool operator==(const NpcDrops&) const = default;
};
using DropTable = std::vector<NpcDrops>;

// The drops of `npc` in `table`, added at the end when it has none yet.
std::vector<Drop>& DropsOf(DropTable& table, std::int64_t npc);

struct Talk {
    std::int64_t npc = 0;
    std::int64_t rate = 0;
    std::vector<std::string> messages;
    bool operator==(const Talk&) const = default;
};

// The writers throw std::out_of_range for a value that does not fit its field.
std::string WriteShops(const std::vector<Shop>& shops);
std::string WriteMasters(const std::vector<Master>& masters);
std::string WriteInns(const std::vector<Inn>& inns);
std::string WriteDrops(const DropTable& drops); // NPCs in id order; each NPC once
std::string WriteTalk(const std::vector<Talk>& talk);

// A number as eolib reads it (REOSERV's own files): each of the first four bytes a digit, 0 and 254 both 0, the
// bytes it lacks 0, in i32 (eolib-rs data/mod.rs decode_number). The original's DecodeNumber (DecodeField) ends the
// number at the first 254 or 0 instead.
std::int64_t DecodeEolibNumber(std::string_view bytes);

// The loaders; nothing when the file does not start with its magic letters (the original loads none). With `eolib`
// a number is read as DecodeEolibNumber reads it.
std::optional<std::vector<Shop>> ReadShops(std::string_view data, bool eolib = false);
std::optional<std::vector<Master>> ReadMasters(std::string_view data, bool eolib = false);
std::optional<std::vector<Inn>> ReadInns(std::string_view data, bool eolib = false);
std::optional<DropTable> ReadDrops(std::string_view data, bool eolib = false); // an NPC's later records add to it
std::optional<std::vector<Talk>> ReadTalk(std::string_view data, bool eolib = false);

} // namespace verity::tools::world
