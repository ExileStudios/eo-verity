// In the game, in the in-process world: A-ARENAS, the arenas of pub/dta001.eaf. Without the file the original's
// built-in arenas; with a file holding exactly the built-in set, the same arenas, the same countdown draws and the same
// rounds; a file's spawn_time, active and min_players; and each file the server refuses, naming the record.
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Map.h"
#include "Mapcontrol.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Players.h"

#include "arenas/ArenaFile.h"
#include "arenas/built_in_arenas.h"

#include <compat/BorlandRandom.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace verity::test {
namespace {

constexpr int kWarpTypeLocal = 1; // Packets.cpp WarpType_Local: a warp on the same map

// The built-in arenas' maps, big enough for their tiles, and map 1 where new characters start.
WorldData ArenaMaps()
{
    WorldData data;
    data.maps[46] = MapSpec{30, 50};
    data.maps[137] = MapSpec{20, 15};
    data.maps[138] = MapSpec{20, 15};
    data.maps[183] = MapSpec{35, 45};
    data.maps[184] = MapSpec{35, 45};
    return data;
}

World::Options WithFile(const arenas::ArenaFile& file)
{
    World::Options o;
    o.data = ArenaMaps();
    const std::string bytes = arenas::Encode(file);
    o.prepareFolder = [bytes](const std::filesystem::path& root) {
        std::ofstream out(root / "pub" / "dta001.eaf", std::ios::binary);
        out << bytes;
    };
    return o;
}

MapItem& MapOf(World& world, int id)
{
    return world.gui().map_control->maps[static_cast<std::size_t>(id - 1)];
}

// Every map's arena fields but the countdown, as text: what AddArenaSpawn and SetArenaBlock made. A map that is no
// arena has no block: MapItem leaves arena_block as the memory had it, and only an arena's is read (Tick).
std::string ArenaState(World& world)
{
    std::ostringstream out;
    for (const MapItem& map : world.gui().map_control->maps) {
        out << map.map_id << ':' << map.arena_enabled;
        if (map.arena_enabled) {
            out << ',' << map.arena_block;
        }
        for (const MapWarp& w : map.arena_spawn_list) {
            out << " (" << w.from_x << ',' << w.from_y << ")->" << w.dest_map << "(" << w.to_x << ',' << w.to_y << ")/"
                << w.level;
        }
        out << '\n';
    }
    return out.str();
}

// The values of the last `draws` random(60) calls on this thread, oldest first, from the RNG's state now: the _lrand
// step (s = s x M + 1 mod 2^64, BorlandRandom.cpp) is undone with M's inverse, and each draw is its state's high half's
// low 31 bits, mod 60.
std::vector<int> LastDraws(int draws, int range)
{
    constexpr std::uint64_t kMultiplier = (std::uint64_t{0x15AU} << 32U) | 0x4E35U;
    std::uint64_t inverse = kMultiplier; // Newton's iteration: each step doubles the correct low bits
    for (int i = 0; i < 6; ++i) {
        inverse *= 2U - kMultiplier * inverse;
    }
    const compat::borland::RandomState& now = compat::borland::ThreadState();
    std::uint64_t s = (std::uint64_t{now.hi()} << 32U) | now.lo();
    std::vector<int> values;
    for (int i = 0; i < draws; ++i) {
        values.push_back(static_cast<int>((s >> 32U) & 0x7FFFFFFFU) % range);
        s = (s - 1U) * inverse;
    }
    std::reverse(values.begin(), values.end());
    return values;
}

// The countdowns right after the start-up are the original's draws: one random(60) per spawn, in the built-in order,
// the last of each arena's spawns kept (AddArenaSpawn draws again for each), and no draw after them.
void ExpectTheBuiltInDraws(World& world)
{
    const std::vector<int> draws = LastDraws(22, 60);
    const std::map<int, int> lastSpawn{{46, 7}, {137, 9}, {138, 11}, {183, 16}, {184, 21}};
    for (const auto& [map, at] : lastSpawn) {
        EXPECT_EQ(MapOf(world, map).arena_ticks, draws[static_cast<std::size_t>(at)]) << "map " << map;
    }
}

// The arena maps' countdowns set alike in two worlds (each start-up draws them from its own clock's seed,
// Connection_Ping's randomize() in the Packets constructor), so that their rounds can be compared: first 1 each, so no
// round comes while the fighters join (each join's packets are read without accepting a warp), then staggered.
void PinCountdowns(World& world, bool joined)
{
    const std::map<int, int> joining{{46, 1}, {137, 1}, {138, 1}, {183, 1}, {184, 1}};
    const std::map<int, int> staggered{{46, 55}, {137, 50}, {138, 0}, {183, 45}, {184, 59}};
    for (const auto& [map, ticks] : joined ? staggered : joining) {
        MapOf(world, map).arena_ticks = ticks;
    }
}

struct Fighter {
    InGame p;
    std::string label;
};

// A client's warp request on its own map (an arena's launch) accepted as the client accepts it: WARP ACCEPT with the
// map and the session (Packets.cpp OP_MAP AC_CONFIRM).
void AcceptLocalWarp(Client& c, const Packet& p)
{
    if (p.family == OP_MAP && p.action == AC_REQUEST && p.data.size() >= 5 &&
        eo::DecodeNumber(p.data.substr(0, 1)) == kWarpTypeLocal) {
        c.send(OP_MAP, AC_CONFIRM, p.data.substr(1, 2) + p.data.substr(3, 2));
    }
}

// What a round shows, second by second: each arena map's countdown, each fighter's map, tile and arena flags, and every
// packet each fighter got. The ping (SECURITY SET: its values come from randomize(), the wall clock) is left out, and
// a warp request's session (drawn after it) is masked.
std::vector<std::string> Rounds(World& world, std::vector<Fighter>& fighters, int seconds)
{
    std::vector<std::string> trace;
    for (int second = 0; second < seconds; ++second) {
        world.tick(kTicksPerSecond);
        std::ostringstream line;
        line << "t" << second;
        for (const int map : {46, 137, 138, 183, 184}) {
            line << " m" << map << '=' << MapOf(world, map).arena_ticks;
        }
        for (Fighter& f : fighters) {
            Client& c = *f.p.client;
            while (auto p = c.next(0)) {
                if (p->family == OP_SECURITY) {
                    continue;
                }
                AcceptLocalWarp(c, *p);
                std::string data = p->data;
                if (p->family == OP_MAP && p->action == AC_REQUEST && data.size() >= 5) {
                    data.replace(3, 2, "ss");
                }
                line << " | " << f.label << " got " << p->family << '/' << p->action << ' ' << eo::Hex(data);
            }
        }
        for (Fighter& f : fighters) {
            Player* player = world.gui().players->GetById(f.p.client->playerId);
            if (player == nullptr) {
                line << " | " << f.label << " gone";
                continue;
            }
            line << " | " << f.label << '@' << player->map_id << '(' << player->x << ',' << player->y << ")"
                 << (player->in_arena ? " in" : "") << (player->arena_entering ? " entering" : "");
        }
        trace.push_back(line.str());
    }
    return trace;
}

std::vector<Fighter> JoinFighters(World& world)
{
    std::vector<Fighter> fighters;
    const auto at = [](int map, int x, int y) {
        return std::map<std::string, std::string>{
            {"nav_map", std::to_string(map)}, {"nav_x", std::to_string(x)}, {"nav_y", std::to_string(y)}};
    };
    // three on the big arena's spawn tiles (its block is 4: never held), both rooms' spawns of map 137 (its block is
    // 2: held once both are in), one on a small arena; the labels are letters, as a name must be (IsAlphabeticText)
    for (const auto& [label, columns] :
         std::vector<std::pair<std::string, std::map<std::string, std::string>>>{{"aa", at(46, 11, 44)},
                                                                                 {"ab", at(46, 13, 44)},
                                                                                 {"ac", at(46, 15, 44)},
                                                                                 {"ra", at(137, 17, 9)},
                                                                                 {"rb", at(137, 17, 11)},
                                                                                 {"sa", at(183, 18, 39)}}) {
        fighters.push_back(Fighter{Join(world, label, columns), label});
    }
    return fighters;
}

struct ArenaRun {
    std::string state;
    std::vector<std::string> rounds;
};

ArenaRun RunArenas(const World::Options& options)
{
    World world(options);
    ArenaRun run;
    run.state = ArenaState(world);
    ExpectTheBuiltInDraws(world);
    PinCountdowns(world, false);
    std::vector<Fighter> fighters = JoinFighters(world);
    EXPECT_LT(MapOf(world, 46).arena_ticks, 60) << "the fighters joined within a minute: no round yet";
    PinCountdowns(world, true);
    run.rounds = Rounds(world, fighters, 250);
    return run;
}

TEST(WorldArenas, WithoutAFileTheBuiltInArenasAreAddedAsTheOriginalAddsThem)
{
    World::Options o;
    o.data = ArenaMaps();
    World world(o);
    EXPECT_EQ(arenas::Describe(), "built in (no pub/dta001.eaf)");
    EXPECT_EQ(arenas::Refusal(), "");
    EXPECT_TRUE(MapOf(world, 46).arena_enabled);
    EXPECT_EQ(MapOf(world, 46).arena_block, 4);
    EXPECT_EQ(MapOf(world, 46).arena_spawn_list.size(), 8U);
    EXPECT_EQ(MapOf(world, 137).arena_block, 2);
    EXPECT_EQ(MapOf(world, 184).arena_spawn_list.size(), 5U);
    EXPECT_FALSE(MapOf(world, 1).arena_enabled);
    for (const int map : {46, 137, 138, 183, 184}) {
        EXPECT_EQ(arenas::RoundSeconds(map), 60);
    }
    ExpectTheBuiltInDraws(world);
}

// The key test: a file holding exactly the built-in arenas is the original, round for round.
TEST(WorldArenas, AFileOfTheBuiltInSetBehavesAsNoFileRoundForRound)
{
    World::Options none;
    none.data = ArenaMaps();
    const ArenaRun original = RunArenas(none);
    EXPECT_EQ(arenas::Describe(), "built in (no pub/dta001.eaf)");
    const ArenaRun file = RunArenas(WithFile(BuiltInArenas()));
    EXPECT_EQ(arenas::Describe(), "5 from pub/dta001.eaf (5 active)");

    EXPECT_EQ(file.state, original.state);
    ASSERT_EQ(file.rounds.size(), original.rounds.size());
    for (std::size_t i = 0; i < original.rounds.size(); ++i) {
        ASSERT_EQ(file.rounds[i], original.rounds[i]) << "second " << i;
    }
    // and the run did hold rounds: each fighter warped in, map 137's room held with both in it and told "N"
    const auto seen = [&original](const std::string& text) {
        return std::any_of(original.rounds.begin(), original.rounds.end(),
                           [&text](const std::string& line) { return line.find(text) != std::string::npos; });
    };
    const std::string arena = std::to_string(OP_ARENA) + "/";
    EXPECT_TRUE(seen("aa got " + arena + std::to_string(AC_DO))) << "the big arena's launch";
    EXPECT_TRUE(seen("ra got " + arena + std::to_string(AC_DROP) + " 4e")) << "the held room's \"N\"";
    EXPECT_TRUE(seen("ac@46(12,10) in"));
    EXPECT_TRUE(seen("rb@137(6,10) in"));
    EXPECT_TRUE(seen("sa@183(16,12) in"));
}

// (d): spawn_time S puts a round every S seconds in place of 60, and the held notice every 2 S in place of 120.
TEST(WorldArenas, SpawnTimeIsTheSecondsBetweenRounds)
{
    arenas::ArenaFile file;
    file.arenas.push_back(arenas::Arena{137, 1, 5, 2, {{17, 9, 14, 10}, {17, 11, 6, 10}}});
    World world(WithFile(file));
    EXPECT_EQ(arenas::RoundSeconds(137), 5);
    EXPECT_EQ(arenas::RoundSeconds(46), 60);
    EXPECT_FALSE(MapOf(world, 46).arena_enabled) << "the file's arenas replace the built-in set";
    EXPECT_LT(MapOf(world, 137).arena_ticks, 5) << "the first countdown is random(5)";
    // paused while the two join (a join reads its packets without accepting a warp), then on again
    MapOf(world, 137).arena_enabled = false;
    std::vector<Fighter> fighters;
    for (const auto& [label, y] : std::vector<std::pair<std::string, int>>{{"ta", 9}, {"tb", 11}}) {
        fighters.push_back(
            Fighter{Join(world, label, {{"nav_map", "137"}, {"nav_x", "17"}, {"nav_y", std::to_string(y)}}), label});
    }
    MapOf(world, 137).arena_enabled = true;
    const std::vector<std::string> rounds = Rounds(world, fighters, 60);
    EXPECT_LT(MapOf(world, 137).arena_ticks, 10) << "the countdown wraps at 2 x 5";
    std::vector<int> notices;
    const std::string held = "ta got " + std::to_string(OP_ARENA) + "/" + std::to_string(AC_DROP);
    for (std::size_t s = 0; s < rounds.size(); ++s) {
        if (rounds[s].find(held) != std::string::npos) {
            notices.push_back(static_cast<int>(s));
        }
    }
    ASSERT_GE(notices.size(), 4U) << "both in the room: every second round is held with \"N\"";
    for (std::size_t i = 1; i < notices.size(); ++i) {
        EXPECT_EQ(notices[i] - notices[i - 1], 10);
    }
}

// (e) and min_players: an arena that is off adds nothing; min_players is the block SetArenaBlock sets.
TEST(WorldArenas, AnArenaThatIsOffIsNotAddedAndMinPlayersIsTheBlock)
{
    arenas::ArenaFile file = BuiltInArenas();
    file.arenas[0].active = 0;
    file.arenas[3].minPlayers = 7;
    World world(WithFile(file));
    EXPECT_EQ(arenas::Describe(), "5 from pub/dta001.eaf (4 active)");
    EXPECT_FALSE(MapOf(world, 46).arena_enabled);
    EXPECT_TRUE(MapOf(world, 46).arena_spawn_list.empty());
    EXPECT_TRUE(MapOf(world, 183).arena_enabled);
    EXPECT_EQ(MapOf(world, 183).arena_block, 7);
    EXPECT_EQ(MapOf(world, 184).arena_block, 4);
}

// A file the server refuses: the start-up ends, naming the file and the record, and no arena is added.
std::string Refused(const arenas::ArenaFile& file, const std::string& raw = {})
{
    World::Options o = WithFile(file);
    if (!raw.empty()) {
        o.prepareFolder = [raw](const std::filesystem::path& root) {
            std::ofstream out(root / "pub" / "dta001.eaf", std::ios::binary);
            out << raw;
        };
    }
    o.startupMayStop = true;
    World world(o);
    EXPECT_TRUE(Application->Terminated);
    EXPECT_FALSE(MapOf(world, 46).arena_enabled);
    EXPECT_FALSE(MapOf(world, 137).arena_enabled);
    return arenas::Refusal();
}

TEST(WorldArenas, AMalformedFileIsRefused)
{
    EXPECT_EQ(Refused({}, "EIF" + arenas::Encode(BuiltInArenas()).substr(3)),
              "pub/dta001.eaf: the file does not start with \"EAF\"");
    const std::string data = arenas::Encode(BuiltInArenas());
    EXPECT_EQ(Refused({}, data.substr(0, data.size() - 2)),
              "pub/dta001.eaf: arena 5 (map 184): spawn 5 of 5 runs past the end of the file");
}

TEST(WorldArenas, AMapTheServerHasNotLoadedIsRefused)
{
    arenas::ArenaFile file = BuiltInArenas();
    file.arenas[2].map = 2; // within maxmaps, but no maps/00002.emf
    EXPECT_EQ(Refused(file), "pub/dta001.eaf: arena 3: map 2 is not one of the server's maps (no maps/00002.emf "
                             "loaded, up to server.ini's maxmaps)");
    file.arenas[2].map = 251; // past maxmaps (250)
    EXPECT_EQ(Refused(file), "pub/dta001.eaf: arena 3: map 251 is not one of the server's maps (no maps/00251.emf "
                             "loaded, up to server.ini's maxmaps)");
}

TEST(WorldArenas, ATileOutsideItsMapIsRefused)
{
    arenas::ArenaFile file = BuiltInArenas();
    file.arenas[1].spawns[1].originX = 20; // map 137 is 20 wide: x 0 to 19
    EXPECT_EQ(Refused(file), "pub/dta001.eaf: arena 2 (map 137), spawn 2: the origin (20, 11) is outside the map, "
                             "whose tiles are (0, 0) to (19, 14)");
    file = BuiltInArenas();
    file.arenas[4].spawns[0].destinationY = 45;
    EXPECT_EQ(Refused(file), "pub/dta001.eaf: arena 5 (map 184), spawn 1: the destination (16, 45) is outside the "
                             "map, whose tiles are (0, 0) to (34, 44)");
}

TEST(WorldArenas, AMapTwiceIsRefused)
{
    arenas::ArenaFile file = BuiltInArenas();
    file.arenas[4].map = 183;
    EXPECT_EQ(Refused(file), "pub/dta001.eaf: arena 5: map 183 is already arena 4");
}

// spawn_time 0 is 60: a file that leaves it unset is the original's set too.
TEST(WorldArenas, SpawnTimeZeroIsTheOriginalsSixty)
{
    World::Options none;
    none.data = ArenaMaps();
    std::string original;
    {
        World world(none);
        original = ArenaState(world);
    }
    arenas::ArenaFile file = BuiltInArenas();
    for (arenas::Arena& arena : file.arenas) {
        arena.spawnTime = 0;
    }
    World world(WithFile(file));
    EXPECT_EQ(ArenaState(world), original);
    for (const int map : {46, 137, 138, 183, 184}) {
        EXPECT_EQ(arenas::RoundSeconds(map), 60);
    }
    ExpectTheBuiltInDraws(world);
}

std::string FixtureBytes(const char* name)
{
    std::ifstream in(std::filesystem::path(VERITY_ARENA_FIXTURES) / name, std::ios::binary);
    EXPECT_TRUE(in.good()) << name;
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

World::Options WithBytes(const std::string& bytes)
{
    World::Options o;
    o.data = ArenaMaps();
    o.prepareFolder = [bytes](const std::filesystem::path& root) {
        std::ofstream out(root / "pub" / "dta001.eaf", std::ios::binary);
        out << bytes;
    };
    return o;
}

// Data Studio's export (EAF-tagged): its six arenas load on a world that has their maps, map 317 among them.
TEST(WorldArenas, DataStudiosExportLoadsOnAWorldWithItsMaps)
{
    World::Options o = WithBytes(FixtureBytes("data_studio_eaf.eaf"));
    o.data.maps[317] = MapSpec{40, 25};
    const auto writeArenaFile = o.prepareFolder;
    o.prepareFolder = [writeArenaFile](const std::filesystem::path& root) {
        writeArenaFile(root);
        std::ofstream ini(root / "config" / "server.ini", std::ios::binary);
        ini << "maxmaps=320\r\n"; // the default 250 stops short of map 317
    };
    World world(o);
    EXPECT_EQ(arenas::Refusal(), "");
    EXPECT_EQ(arenas::Describe(), "6 from pub/dta001.eaf (6 active)");
    EXPECT_EQ(arenas::RoundSeconds(46), 90);
    EXPECT_EQ(arenas::RoundSeconds(137), 30);
    EXPECT_EQ(arenas::RoundSeconds(317), 120);
    EXPECT_EQ(MapOf(world, 46).arena_block, 3);
    EXPECT_EQ(MapOf(world, 138).arena_block, 2);
    EXPECT_TRUE(MapOf(world, 317).arena_enabled);
    EXPECT_EQ(MapOf(world, 317).arena_spawn_list.size(), 9U);
    EXPECT_LT(MapOf(world, 317).arena_ticks, 120) << "the first countdown is random(120)";
}

// The same export on the 0.0.28 world, which has no map 317: refused, naming arena 6 and the map.
TEST(WorldArenas, DataStudiosExportIsRefusedOnAWorldWithoutMap317)
{
    World::Options o = WithBytes(FixtureBytes("data_studio_eaf.eaf"));
    o.startupMayStop = true;
    World world(o);
    EXPECT_TRUE(Application->Terminated);
    EXPECT_EQ(arenas::Refusal(), "pub/dta001.eaf: arena 6: map 317 is not one of the server's maps (no "
                                 "maps/00317.emf loaded, up to server.ini's maxmaps)");
}

// Data Studio's first export, tagged "ADF": the start-up refuses it for its tag.
TEST(WorldArenas, DataStudiosAdfExportIsRefusedForItsTag)
{
    World::Options o = WithBytes(FixtureBytes("data_studio_adf.epf"));
    o.startupMayStop = true;
    World world(o);
    EXPECT_TRUE(Application->Terminated);
    EXPECT_EQ(arenas::Refusal(), "pub/dta001.eaf: the file does not start with \"EAF\"");
    EXPECT_FALSE(MapOf(world, 46).arena_enabled);
}

} // namespace
} // namespace verity::test
