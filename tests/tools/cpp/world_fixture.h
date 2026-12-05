// The world fixtures for the world import (docs/server/EOSERV_IMPORT.md 10.1): a stand-in 0.0.28 GameServer folder and
// an EOSERV (or etheos) or REOSERV server's world, which the program tests (world_program_*_test.cpp) run
// verity-worldtool on, and which verity-worldfixture writes for the migration sandbox. Nothing here comes from the
// licensed game data: every record is made up, laid out as the original's loaders and EOSERV's eodata.cpp read it, like
// the server tests' authored world (tests/server/world/WorldData.h). The original's number encoding and the server
// pubs' layout are written here on their own (as verity-worldtool's ServerPubs.cpp lays them out), so nothing here
// comes from the tool.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace verity::worldfixture {

// EO_EncodeNumber(value, width): base 253, each digit + 1, the unused digits 254. Throws std::out_of_range for a value
// below 0 or past 253^width - 1.
std::string Encode(std::int64_t value, int width);

// A client pub's kind: "eif", "enf", "esf" or "ecf".
// The number of fixed bytes after a record's name (and an ESF record's shout).
std::size_t FixedBytes(std::string_view kind);

// Offset -> (value, width), 0-based in a record's fixed bytes.
using Fields = std::map<std::size_t, std::pair<std::int64_t, int>>;

// One record: its name (and shout), then the fixed bytes, every field 0 except `fields`.
std::string Record(std::string_view kind, std::string_view name, const Fields& fields = {},
                   std::string_view shout = {});

// A client pub's 10-byte header: the kind in capitals, the rid (7, 9), the count and the version.
std::string Header(std::string_view kind, std::int64_t count, std::int64_t version = 1);

// A pub as EOSERV keeps it: one file, or (perFile) parts of that many records, each with the same header. The parts
// after the first are named by replacing the name's "001" with the part's number.
void WritePub(const std::filesystem::path& folder, const std::string& fileName, std::string_view kind,
              const std::vector<std::string>& records, std::size_t perFile = 0, std::int64_t version = 1);

// The NPC fields the fixture world sets (0-based in the ENF record's fixed bytes: offset, width), as Npcvalues.cpp and
// EOSERV's eodata.cpp read them, and the NPC types it uses.
constexpr std::pair<std::size_t, int> kEnfType{7, 2};
constexpr std::pair<std::size_t, int> kEnfVendor{9, 2};
constexpr int kNpcShop = 6;
constexpr int kNpcInn = 7;
constexpr int kNpcSkills = 14;
constexpr int kNpcQuest = 15;

std::string Npc(std::string_view name, int type = 0, int vendor = 0);

struct Spawn {
    int x;
    int y;
    int npc;
};

// A map as Mapcontrol.cpp LoadMap reads it (WorldData.cpp EncodeMap): the 46-byte header, the npc spawns, no keys,
// chests, special tiles or warps.
std::string Emf(int width = 10, int height = 10, const std::vector<Spawn>& npcs = {});

// `bytes` as the file at `path`, its folders made first.
void WriteBytes(const std::filesystem::path& path, std::string_view bytes);

// The original's pub/dbb001.ebf when no board holds a post (Msgboardcontrol.cpp, BuildBoardData): eight lengths of
// 3 in EncodeNumber's four bytes, then eight boards of no post (a count of 0, then the break byte).
std::string EmptyBoards();

// The EOSERV world: 1,000 items (two parts of 900 and 100 in the original's layout), npcs of every kind the import
// reads, spells, classes, maps 1 and 2 (3 is missing), and an INI file of each kind with the line forms EOSERV reads.
constexpr int kItems = 1000;

struct NpcSpec {
    std::string_view name;
    int type;
    int vendor; // a quest NPC's: the quest talking to it starts
};
const std::vector<NpcSpec>& Npcs();

// The server pubs (pub/dts001.esf and the rest) as the original's loaders read them and verity-worldtool writes them
// (server/src/tools/world/ServerPubs.cpp): three magic letters, then the records, no count. REOSERV's own files have
// the same byte layout.
constexpr std::string_view kShopsFile = "dts001.esf";
constexpr std::string_view kMastersFile = "dsm001.emf";
constexpr std::string_view kInnsFile = "din001.eid";
constexpr std::string_view kDropsFile = "dtd001.edf";
constexpr std::string_view kTalkFile = "ttd001.etf";

struct Trade {
    std::int64_t item;
    std::int64_t buy;
    std::int64_t sell;
    std::int64_t maxAmount;
    bool operator==(const Trade&) const = default;
};

struct Craft {
    std::int64_t item;
    std::array<std::pair<std::int64_t, std::int64_t>, 4> ingredients; // (item, amount)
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
    std::int64_t spell;
    std::int64_t levelReq;
    std::int64_t classReq;
    std::int64_t price;
    std::array<std::int64_t, 4> spellReqs;
    std::array<std::int64_t, 6> statReqs; // str, int, wis, agi, con, cha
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
    std::int64_t item;
    std::int64_t minAmount;
    std::int64_t maxAmount;
    std::int64_t rate; // in 64,000
    bool operator==(const Drop&) const = default;
};

struct Talk {
    std::int64_t npc;
    std::int64_t rate;
    std::vector<std::string> messages;
    bool operator==(const Talk&) const = default;
};

// A text as the server pubs hold it: its length in one byte, then the text.
std::string TextField(std::string_view value);

std::string WriteShops(const std::vector<Shop>& shops);
std::string WriteMasters(const std::vector<Master>& masters);
std::string WriteInns(const std::vector<Inn>& inns);
// `drops`: npc id -> its drops, written in npc id order.
std::string WriteDrops(const std::map<std::int64_t, std::vector<Drop>>& drops);
std::string WriteTalk(const std::vector<Talk>& talk);

// The five server pubs of the REOSERV world, in REOSERV's order (shops and inns not by vendor id, the default inn with
// id 0): file name -> bytes.
std::vector<std::pair<std::string, std::string>> ReoservServerPubs();

// The stand-in 0.0.28 GameServer folder: config/server.ini and news.ini, its own pubs and server pubs, three maps, a
// quest and the files the import never writes (pub/dbb001.ebf, config/serial.ini), and the empty cache/ folder the
// original's holds (the server writes its kill and player caches there).
void MakeBase(const std::filesystem::path& folder);

// The fixture quests in this checkout (tests/fixtures/import/quests): source/, made up for the tests in EOSERV's .eqf
// language (one per class the import gives), which MakeEoserv and MakeReoserv copy, and what verity-worldtool makes
// of them (translated/, expected.json), the golden translations the database import's quest test loads
// (EOSERV_IMPORT.md 14.3, W3 and D3).
std::filesystem::path QuestFixtures();

// The worlds' arenas. EOSERV's arenas.ini, as EOSERV's LoadArena reads it for maps 1 to Maps (3): map 2 on, a round
// every 30 seconds, block 2, two spawns; map 1 off, with a time past one byte; map 3, whose map file the world lacks;
// and a key EOSERV never reads.
inline constexpr std::string_view kEoservArenas = "# arenas\n"
                                                  "2.enabled = yes\n2.time = 30s\n2.block = 2\n"
                                                  "2.spawns = 1,1, 3,3, 2,1, 4,4\n"
                                                  "1.enabled = no\n1.time = 5m\n1.block = 3\n1.spawns = 1,2, 6,6\n"
                                                  "3.enabled = yes\n3.time = 60\n3.block = 4\n3.spawns = 1,1, 2,2\n"
                                                  "arena1.map = 2\n";
// REOSERV's Arenas.ron, in its own file's form (REOSERV's config/Arenas.ron): map 2, a round every 90 seconds, block 4,
// a second spawn whose destination is off the 8 x 8 map; map 5, every 30 seconds, block 2.
inline constexpr std::string_view kReoservArenas =
    "(\n"
    "  arenas: [\n"
    "    (\n"
    "      map: 2,\n"
    "      rate: 90,\n"
    "      block: 4,\n"
    "      spawns: [\n"
    "        ( from: ( x: 1, y: 1 ), to: ( x: 3, y: 3 ) ), \n"
    "        ( from: ( x: 2, y: 1 ), to: ( x: 9, y: 4 ) ), // off the map\n"
    "      ]\n"
    "    ),\n"
    "    /* a room */ ( map: 5, rate: 30, block: 2, spawns: [ ( from: ( x: 1, y: 2 ), to: ( x: 4, y: 4 ) ) ] )\n"
    "  ]\n"
    ")\n";

// An EOSERV (`kind` "eoserv") or etheos ("etheos") server folder with the EOSERV world; its quests are `quests`'s
// source/.
void MakeEoserv(const std::filesystem::path& folder, std::string_view kind = "eoserv",
                const std::filesystem::path& quests = QuestFixtures());

// A REOSERV server folder: the same client pubs as single files, the server pubs in the original's byte layout with
// their records in REOSERV's order (it finds them by behaviour id), maps named as REOSERV loads them, UTF-8 text, and
// its Config.toml and RON files. With `jsonPubs`, its pubs as JSON instead (generate_pub = true): a file a record,
// under data/pub/<kind>/, with the drops and npc talk in the npcs' files.
void MakeReoserv(const std::filesystem::path& folder, bool jsonPubs = false,
                 const std::filesystem::path& quests = QuestFixtures());

} // namespace verity::worldfixture
