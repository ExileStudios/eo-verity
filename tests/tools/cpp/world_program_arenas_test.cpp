// verity-worldtool's arenas (EOSERV_IMPORT.md 5 and 13; A-ARENAS): EOSERV's and etheos's arenas.ini and REOSERV's
// Arenas.ron (or a Data Studio arena file) as the server's pub/dta001.eaf, read back by the server's own reader
// (server/src/arenas/ArenaFile.cpp Load, which the server's start-up runs), with each loss code.
#include "world_program.h"

#include "arenas/ArenaFile.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace verity::worldprogram;
namespace eaf = verity::arenas;

const std::string kEaf = "pub/" + std::string(eaf::kFileName);

// A file of tests/fixtures/arenas, the arena files the server's own tests read (Data Studio's exports).
std::string Fixture(const std::string& name)
{
    return ReadBytes(fs::path(VERITY_SOURCE_DIR) / "tests" / "fixtures" / "arenas" / name);
}

bool AnyDetail(const std::vector<Json>& issues, std::string_view part)
{
    return std::any_of(issues.begin(), issues.end(),
                       [part](const Json& issue) { return issue["detail"].Str().find(part) != std::string::npos; });
}

std::vector<std::string> Keys(const std::vector<Json>& issues)
{
    std::vector<std::string> keys;
    for (const Json& issue : issues) {
        keys.push_back(issue["key"].Str());
    }
    return keys;
}

class ArenaTest : public ProgramTest {
protected:
    // The new world's arenas as the server loads them: nothing when it has no arena file.
    std::optional<eaf::ArenaFile> Arenas() const { return eaf::Load(to / "pub"); }

    // The source's Maps (config/files.ini, which config.ini includes) set to `maps`.
    void SetMaps(int maps)
    {
        std::string config = ReadBytes(src / "config" / "files.ini");
        const std::string from = "Maps = 3";
        config.replace(config.find(from), from.size(), "Maps = " + std::to_string(maps));
        Write("config/files.ini", config);
    }
};

// The fixture's arenas.ini (world_fixture.h kEoservArenas), field for field: map 1 off (its time 5m, 300 real s, is
// 192 of the original's seconds), map 2 on with block 2 (30 s is 19); map 3 has no map file; arena1.map is no key
// EOSERV reads.
TEST_F(ArenaTest, EoservArenasIniIsTheArenaFile)
{
    Source();
    const ImportRun refused = RunImport();
    EXPECT_EQ(refused.code, 3); // losses, none accepted
    fs::remove_all(to);
    const ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    const std::optional<eaf::ArenaFile> file = Arenas();
    ASSERT_TRUE(file);
    EXPECT_EQ(file->arenas,
              (std::vector<eaf::Arena>{{1, 0, 192, 3, {{1, 2, 6, 6}}}, {2, 1, 19, 2, {{1, 1, 3, 3}, {2, 1, 4, 4}}}}));
    const Json report = run.Report();
    const std::vector<Json> clamped = Issues(report, "value_clamped");
    EXPECT_TRUE(std::none_of(clamped.begin(), clamped.end(),
                             [](const Json& issue) { return issue["file"].Str() == "data/arenas.ini"; }));
    EXPECT_EQ(Keys(Issues(report, "arenas_not_carried")), std::vector<std::string>{"3"});
    EXPECT_EQ(Keys(Issues(report, "arena_timing_changed")), std::vector<std::string>{"2"}); // map 1 is off
    EXPECT_EQ(Keys(Issues(report, "arena_entry_changed")), std::vector<std::string>{"2"});  // block 2
    EXPECT_TRUE(AnyDetail(Issues(report, "arena_entry_changed"), "block-2"));
    const std::vector<Json> dropped = Issues(report, "field_dropped");
    EXPECT_TRUE(std::any_of(dropped.begin(), dropped.end(), [](const Json& issue) {
        return issue["file"].Str() == "data/arenas.ini" &&
               issue["lost"].Strings() == std::vector<std::string>{"arena1.map"};
    }));
    EXPECT_EQ(Counts(report, "arenas"), (std::array<std::int64_t, 3>{3, 2, 1}));
    EXPECT_EQ(RunTool({"verify", "--server", Text(to)}).code, 0);
}

TEST_F(ArenaTest, EtheosReadsTheSameKeys)
{
    Source("etheos");
    const ImportRun run = RunImport({"--accept-loss"}, "etheos");
    ASSERT_EQ(run.code, 0) << run.err;
    const std::optional<eaf::ArenaFile> file = Arenas();
    ASSERT_TRUE(file);
    EXPECT_EQ(file->arenas,
              (std::vector<eaf::Arena>{{1, 0, 192, 3, {{1, 2, 6, 6}}}, {2, 1, 19, 2, {{1, 1, 3, 3}, {2, 1, 4, 4}}}}));
}

// EOSERV's time is real seconds ([E] src/timer.cpp); spawn_time counts the original's, 100 firings of the game timer
// each (1.5625 real s at the default tick_ms 15.625): 60 s is 38 of them, 59.38 s, and the report says so. The new
// world's tick_ms is the one in the base's config/verity.ini.
TEST_F(ArenaTest, EoservTimeIsRealSeconds)
{
    Source();
    Write("data/arenas.ini", "2.enabled = yes\n2.time = 60\n2.block = 4\n2.spawns = 1,1, 3,3\n");
    ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Arenas()->arenas, (std::vector<eaf::Arena>{{2, 1, 38, 4, {{1, 1, 3, 3}}}}));
    const std::vector<Json> timing = Issues(run.Report(), "arena_timing_changed");
    EXPECT_EQ(Keys(timing), std::vector<std::string>{"2"});
    EXPECT_TRUE(AnyDetail(timing, "the time between rounds, 60 s -> 59.38 s: spawn_time 38, the original's seconds, "
                                  "1.5625 real s each at tick_ms 15.625"));
    const std::vector<Json> clamped = Issues(run.Report(), "value_clamped");
    EXPECT_TRUE(std::none_of(clamped.begin(), clamped.end(),
                             [](const Json& issue) { return issue["file"].Str() == "data/arenas.ini"; }));

    // a faster game timer: at 10 ms the original's second is 1.00001 real s, so 60 s is 60 of them
    fs::remove_all(to);
    fx::WriteBytes(base / "config" / "verity.ini", "# the server's settings\n[ Server ]\n  TICK_MS = 10  \n");
    run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Arenas()->arenas.at(0).spawnTime, 60);
    EXPECT_TRUE(AnyDetail(Issues(run.Report(), "arena_timing_changed"),
                          "60 s -> 60 s: spawn_time 60, the original's seconds, 1 real s each at tick_ms 10 "
                          "(config/verity.ini:3)"));

    // a tick_ms the server refuses: the default, and the report says so
    fs::remove_all(to);
    fx::WriteBytes(base / "config" / "verity.ini", "[server]\ntick_ms = 0\n");
    run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Arenas()->arenas.at(0).spawnTime, 38);
    EXPECT_TRUE(AnyDetail(Issues(run.Report(), "defaulted"),
                          "config/verity.ini:2: tick_ms '0' is not a number from 1 to 1000"));
}

// The original's own arenas, the same in arenas.ini (its 60 seconds between rounds are about 94 real s): no file is
// written, and the base's own arena file is not kept, so the server adds its built-in arenas.
TEST_F(ArenaTest, TheBuiltInSetWritesNoFile)
{
    Source();
    SetMaps(184);
    for (const int id : {46, 137, 138, 183, 184}) {
        char name[16];
        std::snprintf(name, sizeof name, "%05d.emf", id);
        Write("data/maps/" + std::string(name), fx::Emf(40, 50));
    }
    Write("data/arenas.ini", "46.enabled = yes\n46.time = 1m34s\n46.block = 4\n"
                             "46.spawns = 11,44,12,24, 13,44,12,17, 15,44,12,10, 17,44,18,24, 19,44,18,10, "
                             "21,44,24,24, 23,44,24,17, 25,44,24,10\n"
                             "137.enabled = yes\n137.time = 94\n137.block = 2\n137.spawns = 17,9,14,10, 17,11,6,10\n"
                             "138.enabled = yes\n138.time = 94\n138.block = 2\n138.spawns = 17,9,14,10, 17,11,6,10\n"
                             "183.enabled = 1\n183.time = 93\n183.block = 4\n"
                             "183.spawns = 18,39,16,12, 20,39,16,28, 22,39,22,20, 24,39,28,28, 26,39,28,12\n"
                             "184.enabled = TRUE\n184.time = 94\n184.block = 4\n"
                             "184.spawns = 18,39,16,12, 20,39,16,28, 22,39,22,20, 24,39,28,28, 26,39,28,12\n");
    fx::WriteBytes(base / "pub" / std::string(eaf::kFileName), eaf::Encode(eaf::ArenaFile{}));
    const ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_FALSE(Exists(kEaf));
    EXPECT_FALSE(Arenas());
    EXPECT_TRUE(AnyDetail(Issues(run.Report(), "defaulted"), "built-in set"));
    EXPECT_EQ(Counts(run.Report(), "arenas"), (std::array<std::int64_t, 3>{5, 0, 0}));
}

// EOSERV runs no arena without its file (Config::Read warns): the new world has none either.
TEST_F(ArenaTest, NoArenasFileIsNoArenas)
{
    Source();
    fs::remove(src / "data" / "arenas.ini");
    const ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    const std::optional<eaf::ArenaFile> file = Arenas();
    ASSERT_TRUE(file);
    EXPECT_TRUE(file->arenas.empty());
    EXPECT_TRUE(AnyDetail(Issues(run.Report(), "defaulted"), "no arenas file"));
}

TEST_F(ArenaTest, WhatTheFileOrTheMapsCannotHold)
{
    Source();
    std::string spawns = "2.spawns = 258,1, 2,2"; // 258 is 2 in EOSERV's unsigned char
    for (int i = 0; i < 252; ++i) {
        spawns += ", 1,1, 2,2";
    }
    Write("data/arenas.ini", "1.enabled = yes\n1.time = 0\n1.block = 300\n1.spawns = 1,1, 8,1, 7,7, 7,7\n" + spawns +
                                 "\n2.enabled = yes\n2.time = 1000\n2.block = -5\n");
    const ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    const std::optional<eaf::ArenaFile> file = Arenas();
    ASSERT_TRUE(file);
    ASSERT_EQ(file->arenas.size(), 2u);
    // map 1: a round every tick in EOSERV is every original second here; a block past one byte; its first spawn's
    // destination (8, 1) is off the 8 x 8 map
    EXPECT_EQ(file->arenas[0], (eaf::Arena{1, 1, 1, 252, {{7, 7, 7, 7}}}));
    // map 2: 1000 real s is 640 of the original's seconds, past one byte; block -5 holds every round, as 0 does; 253
    // spawns, the last past what the file holds
    EXPECT_EQ(file->arenas[1].spawnTime, 252);
    EXPECT_EQ(file->arenas[1].minPlayers, 0);
    ASSERT_EQ(file->arenas[1].spawns.size(), 252u);
    EXPECT_EQ(file->arenas[1].spawns[0], (eaf::ArenaSpawn{2, 1, 2, 2}));
    const Json report = run.Report();
    std::vector<std::string> clamped;
    for (const Json& issue : Issues(report, "value_clamped")) {
        if (issue["file"].Str() == "data/arenas.ini") {
            clamped.push_back(issue["key"].Str() + " " + issue["field"].Str() + " " +
                              std::to_string(issue["value"].Int()) + " " + std::to_string(issue["used"].Int()));
        }
    }
    EXPECT_EQ(clamped, (std::vector<std::string>{"1 time 0 1", "1 block 300 252", "2 time 1000 252"}));
    EXPECT_TRUE(AnyDetail(Issues(report, "value_clamped"), "time: 1000 s is 640 of the original's seconds"));
    EXPECT_TRUE(AnyDetail(Issues(report, "arena_timing_changed"), "1000 s -> 393.75 s: spawn_time 252"));
    const std::vector<Json> spawnLosses = Issues(report, "arena_spawn_not_carried");
    EXPECT_EQ(Keys(spawnLosses), (std::vector<std::string>{"1", "2"}));
    EXPECT_TRUE(AnyDetail(spawnLosses, "(8, 1) is outside map 1"));
    EXPECT_TRUE(AnyDetail(spawnLosses, "spawn 253: past the 252 spawns"));
}

TEST_F(ArenaTest, ASpawnListNotInFours)
{
    Source();
    Write("data/arenas.ini", "2.enabled = yes\n2.time = 30\n2.block = 2\n2.spawns = 1,1, 3\n");
    const ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    ASSERT_TRUE(Arenas());
    EXPECT_TRUE(Arenas()->arenas.empty());
    EXPECT_TRUE(AnyDetail(Issues(run.Report(), "field_dropped"), "not whole groups of four"));
}

// -- REOSERV ------------------------------------------------------------------------------------------------------

class ReoservArenaTest : public ArenaTest {
protected:
    void SetUp() override
    {
        ArenaTest::SetUp();
        src = tmp / "reoserv";
        fx::MakeReoserv(src);
    }
    ImportRun Reo(const std::vector<std::string>& extra = {"--accept-loss"}) { return RunImport(extra, "reoserv"); }
};

// The fixture's Arenas.ron (world_fixture.h kReoservArenas): rate is the real seconds between rounds at REOSERV's
// default tick (8 ticks of 125 ms), as the original's seconds (1.5625 real s each at the default tick_ms): 90 s is 58
// of them, 30 s 19. block is REOSERV's `arena_players.len() >= block`, the original's arena_block.
TEST_F(ReoservArenaTest, ArenasRonIsTheArenaFile)
{
    const ImportRun run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    const std::optional<eaf::ArenaFile> file = Arenas();
    ASSERT_TRUE(file);
    EXPECT_EQ(file->arenas, (std::vector<eaf::Arena>{{2, 1, 58, 4, {{1, 1, 3, 3}}}, {5, 1, 19, 2, {{1, 2, 4, 4}}}}));
    const Json report = run.Report();
    EXPECT_EQ(Keys(Issues(report, "arena_spawn_not_carried")), std::vector<std::string>{"2"});
    EXPECT_TRUE(AnyDetail(Issues(report, "arena_spawn_not_carried"), "(9, 4) is outside map 2"));
    EXPECT_EQ(Keys(Issues(report, "arena_timing_changed")), (std::vector<std::string>{"2", "5"}));
    EXPECT_TRUE(AnyDetail(Issues(report, "arena_timing_changed"),
                          "the time between rounds, 90 s (rate 90 x 8 ticks of world.tick_rate 125 ms) -> 90.63 s: "
                          "spawn_time 58, the original's seconds, 1.5625 real s each at tick_ms 15.625"));
    const std::vector<Json> entry = Issues(report, "arena_entry_changed");
    EXPECT_EQ(Keys(entry), (std::vector<std::string>{"2", "5"}));
    EXPECT_FALSE(AnyDetail({entry.at(0)}, "block-2")); // block 4
    EXPECT_TRUE(AnyDetail({entry.at(1)}, "block-2"));  // block 2
    EXPECT_TRUE(Issues(report, "arenas_not_carried").empty());
    EXPECT_EQ(Counts(report, "arenas"), (std::array<std::int64_t, 3>{2, 2, 0}));
}

// config-rs reads Arenas.local.ron over Arenas.ron: a list is replaced whole. Its numbers as config-rs gives an i32:
// a float rounded (59.6 is 60 s, 38 of the original's seconds), a text parsed. A field serde does not know is
// ignored, and named.
TEST_F(ReoservArenaTest, TheLocalFileAndConfigRsNumbers)
{
    Write("config/Arenas.local.ron",
          "Arenas(arenas: [(map: 1, rate: 59.6, block: \"3\", reward: 5, spawns: [(from: (x: 0, y: 0), "
          "to: (x: 7, y: 7, z: 1))])], extra: true)");
    const ImportRun run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    const std::optional<eaf::ArenaFile> file = Arenas();
    ASSERT_TRUE(file);
    EXPECT_EQ(file->arenas, (std::vector<eaf::Arena>{{1, 1, 38, 3, {{0, 0, 7, 7}}}}));
    const std::vector<Json> dropped = Issues(run.Report(), "field_dropped");
    EXPECT_TRUE(std::any_of(dropped.begin(), dropped.end(), [](const Json& issue) {
        return issue["file"].Str() == "config/Arenas.local.ron" &&
               issue["lost"].Strings() ==
                   std::vector<std::string>{"arenas[0].reward", "arenas[0].spawns[0].to.z", "extra"};
    }));
}

// A "second" is 8 ticks of world.tick_rate ms ([R] src/world/world/tick.rs).
TEST_F(ReoservArenaTest, TheTickRateScalesTheRate)
{
    Write("config/Config.local.toml", "[world]\ntick_rate = 130\n");
    const ImportRun run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    const std::optional<eaf::ArenaFile> file = Arenas();
    ASSERT_TRUE(file);
    ASSERT_EQ(file->arenas.size(), 2u);
    EXPECT_EQ(file->arenas[0].spawnTime, 60); // 90 x 8 x 130 ms = 93.6 s, 59.9 of the original's seconds
    EXPECT_EQ(file->arenas[1].spawnTime, 20); // 30 x 8 x 130 ms = 31.2 s, 19.97
    EXPECT_TRUE(AnyDetail(Issues(run.Report(), "arena_timing_changed"),
                          "93.6 s (rate 90 x 8 ticks of world.tick_rate 130 ms) -> 93.75 s: spawn_time 60"));
}

TEST_F(ReoservArenaTest, ArenasReoservDoesNotRun)
{
    Write("config/Arenas.ron", "(arenas: [(map: 2, rate: 10, block: 1, spawns: []), (map: 2, rate: 20, block: 1, "
                               "spawns: []), (map: 9, rate: 5, block: 1, spawns: []), (map: 1, rate: 0, block: 1, "
                               "spawns: [])])");
    const ImportRun run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    const std::optional<eaf::ArenaFile> file = Arenas();
    ASSERT_TRUE(file);
    // map 2 the first (10 s, 6 of the original's seconds); map 1's rate 0 holds a round every second, as 1 does: 1 s,
    // at least the original's 1
    EXPECT_EQ(file->arenas, (std::vector<eaf::Arena>{{2, 1, 6, 1, {}}, {1, 1, 1, 1, {}}}));
    const std::vector<Json> dropped = Issues(run.Report(), "field_dropped");
    EXPECT_TRUE(AnyDetail(dropped, "a second arena on map 2"));
    EXPECT_TRUE(AnyDetail(dropped, "REOSERV has no map 9"));
}

// A file REOSERV cannot load ("Failed to load arenas") stops the import (exit 1), as an unreadable pub does.
TEST_F(ReoservArenaTest, AnArenasRonItCannotReadIsUnreadable)
{
    for (const std::string& text : {
             std::string("(arenas: [(map: 2, rate: 90, block: 4, spawns: [])]"), // not closed
             std::string("(arenas: [(map: 2, block: 4, spawns: [])])"),          // no rate
             std::string("(arenas: [(map: \"two\", rate: 9, block: 4, spawns: [])])"),
             std::string("(arenas: [(map: 3000000000, rate: 9, block: 4, spawns: [])])"),
             std::string("(arenas: [(2, 9, 4, [])])"), // a tuple
             std::string("(arenas: [(map: Some(2), rate: 9, block: 4, spawns: [])])"),
             std::string("(arenas: (map: 2))"),
             std::string("(arenas: [], arenas: [])"),
             std::string("(arenas: []) trailing"),
         }) {
        fs::remove_all(to);
        Write("config/Arenas.ron", text);
        const ImportRun run = Reo();
        EXPECT_EQ(run.code, 1) << text;
        const std::vector<Json> unreadable = Issues(run.Report(), "source_unreadable");
        ASSERT_EQ(unreadable.size(), 1u) << text;
        EXPECT_EQ(unreadable[0]["file"].Str(), "config/Arenas.ron") << text;
        EXPECT_FALSE(Exists(kEaf)) << text;
    }
}

TEST_F(ReoservArenaTest, NoArenasRon)
{
    fs::remove(src / "config" / "Arenas.ron");
    const ImportRun run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_FALSE(Exists(kEaf));
    EXPECT_TRUE(AnyDetail(Issues(run.Report(), "source_missing"), "config/Arenas.ron"));
}

// Data Studio saves the same bytes as data/pub/serv_arenas.epf or data/pub/dta001.eaf: without an Arenas.ron, the file
// is carried as it is; REOSERV itself runs Arenas.ron when it has one.
TEST_F(ReoservArenaTest, DataStudiosArenaFile)
{
    // Data Studio's export (tests/fixtures/arenas): the original's five arenas and map 317's, with the maps they name
    const std::string studio = Fixture("data_studio_eaf.eaf");
    const eaf::ArenaFile parsed = eaf::Parse(studio);
    for (const eaf::Arena& arena : parsed.arenas) {
        fx::WriteBytes(src / "data" / "maps" / (std::to_string(arena.map) + ".emf"), fx::Emf(60, 60));
    }
    fs::remove(src / "config" / "Arenas.ron");
    fx::WriteBytes(src / "data" / "pub" / "serv_arenas.epf", studio);
    ImportRun run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Read(kEaf), studio); // as it is
    EXPECT_EQ(*Arenas(), parsed);
    const auto count = static_cast<std::int64_t>(parsed.arenas.size());
    EXPECT_EQ(Counts(run.Report(), "arenas"), (std::array<std::int64_t, 3>{count, count, 0}));
    EXPECT_TRUE(Issues(run.Report(), "arena_timing_changed").empty()); // already the server's terms

    // its first exports' tag, "ADF": the same records, written with the server's tag
    fs::remove_all(to);
    const std::string adf = Fixture("data_studio_adf.epf");
    ASSERT_EQ(adf.substr(0, 3), "ADF");
    fx::WriteBytes(src / "data" / "pub" / "serv_arenas.epf", adf);
    run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Read(kEaf), std::string(eaf::kTag) + adf.substr(3));
    EXPECT_TRUE(AnyDetail(Issues(run.Report(), "defaulted"), "tagged \"ADF\""));

    // both names: serv_arenas.epf, as REOSERV's epf files come first; the other is named
    fs::remove_all(to);
    fx::WriteBytes(src / "data" / "pub" / "serv_arenas.epf", studio);
    fx::WriteBytes(src / "data" / "pub" / std::string(eaf::kFileName), Fixture("original_arenas.eaf"));
    run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Read(kEaf), studio);
    EXPECT_EQ(Issues(run.Report(), "arenas_not_carried").at(0)["file"].Str(), "data/pub/dta001.eaf");

    // the original's set alone, as dta001.eaf: carried as it is (the server runs it as its built-in set)
    fs::remove_all(to);
    fs::remove(src / "data" / "pub" / "serv_arenas.epf");
    run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Read(kEaf), Fixture("original_arenas.eaf"));

    // with an Arenas.ron, REOSERV's own: the arena pubs are left out
    fs::remove_all(to);
    fx::WriteBytes(src / "data" / "pub" / "serv_arenas.epf", studio);
    fx::WriteBytes(src / "config" / "Arenas.ron", fx::kReoservArenas);
    run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Arenas()->arenas.size(), 2u);
    EXPECT_EQ(Arenas()->arenas[0].map, 2);
    EXPECT_EQ(Issues(run.Report(), "arenas_not_carried").size(), 2u);
}

TEST_F(ReoservArenaTest, ADataStudioFileTheWorldCannotHold)
{
    fs::remove(src / "config" / "Arenas.ron");
    eaf::ArenaFile studio;
    studio.arenas.push_back(eaf::Arena{5, 1, 0, 3, {{1, 1, 2, 2}, {1, 1, 20, 2}}}); // (20, 2) is off the map
    studio.arenas.push_back(eaf::Arena{7, 1, 30, 2, {}});                           // no map 7
    fx::WriteBytes(src / "data" / "pub" / "serv_arenas.epf", eaf::Encode(studio));
    ImportRun run = Reo();
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Arenas()->arenas, (std::vector<eaf::Arena>{{5, 1, 60, 3, {{1, 1, 2, 2}}}}));
    EXPECT_EQ(Keys(Issues(run.Report(), "arena_spawn_not_carried")), std::vector<std::string>{"5"});
    EXPECT_EQ(Keys(Issues(run.Report(), "arenas_not_carried")), std::vector<std::string>{"7"});
    EXPECT_TRUE(Issues(run.Report(), "arena_timing_changed").empty()); // the file is already the server's terms

    // a file the server's reader refuses
    fs::remove_all(to);
    fx::WriteBytes(src / "data" / "pub" / "serv_arenas.epf", eaf::Encode(studio) + "x");
    run = Reo();
    EXPECT_EQ(run.code, 1);
    EXPECT_EQ(Issues(run.Report(), "source_unreadable").at(0)["file"].Str(), "data/pub/serv_arenas.epf");
}

} // namespace
