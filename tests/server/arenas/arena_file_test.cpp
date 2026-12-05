// A-ARENAS: the arena file's layout (src/arenas/ArenaFile.h): the bytes of a known file, the round trip of the
// built-in set, and each malformed file's refusal, naming the record.
#include "arenas/ArenaFile.h"
#include "built_in_arenas.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace verity::arenas {
namespace {

// Raw bytes, written as the EO digits they are (a value v is the digit v + 1; 254 an unused digit).
std::string bytes(std::initializer_list<int> values)
{
    std::string out;
    for (const int v : values) {
        out += static_cast<char>(v);
    }
    return out;
}

std::string hex(const std::string& data)
{
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    for (const char c : data) {
        const auto b = static_cast<unsigned char>(c);
        out += kDigits[b >> 4U];
        out += kDigits[b & 15U];
        out += ' ';
    }
    return out;
}

// What Parse refuses `data` with ("" when it does not).
std::string refusal(const std::string& data)
{
    try {
        Parse(data);
    } catch (const ArenaFileError& e) {
        return e.what();
    }
    return {};
}

TEST(ArenaFile, TheLayoutIsTheHeaderThenEachArenaThenItsSpawnsInEoNumbers)
{
    ArenaFile file;
    file.rid1 = 300; // 300 = 1 x 253 + 47: digits 48, 2
    file.rid2 = 7;
    file.version = 1;
    file.arenas.push_back(Arena{137, 1, 30, 2, {ArenaSpawn{17, 9, 14, 10}}});
    const std::string expected = std::string("EAF") + bytes({48, 2}) + bytes({8, 254}) + bytes({2, 254}) +
                                 bytes({2}) +                               // header: rid1, rid2, count, version
                                 bytes({138, 254}) + bytes({2, 31, 3, 2}) + // map, active, spawn_time, min, spawns
                                 bytes({18, 10, 15, 11});                   // origin, destination
    EXPECT_EQ(hex(Encode(file)), hex(expected));
    EXPECT_EQ(Parse(expected), file);
}

TEST(ArenaFile, TheBuiltInSetRoundTripsIn128Bytes)
{
    const ArenaFile builtIn = test::BuiltInArenas();
    const std::string data = Encode(builtIn);
    // the header, 5 arenas of 6 bytes, 22 spawns of 4
    EXPECT_EQ(data.size(), kHeaderSize + 5 * kArenaSize + 22 * kSpawnSize);
    EXPECT_EQ(Parse(data), builtIn);
}

TEST(ArenaFile, SpawnTimeIsSecondsAndZeroIsTheOriginalsSixty)
{
    EXPECT_EQ(Seconds(0), 60);
    EXPECT_EQ(Seconds(1), 1);
    EXPECT_EQ(Seconds(60), 60);
    EXPECT_EQ(Seconds(252), 252);
}

std::string Fixture(const char* name)
{
    std::ifstream in(std::filesystem::path(VERITY_ARENA_FIXTURES) / name, std::ios::binary);
    EXPECT_TRUE(in.good()) << name;
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// tests/fixtures/arenas/original_arenas.eaf: the original's five arenas as a file (also the eshost test's), byte for
// byte what Encode writes for them.
TEST(ArenaFile, TheOriginalSetsFileIsTheBuiltInArenas)
{
    const std::string data = Fixture("original_arenas.eaf");
    EXPECT_EQ(hex(data), hex(Encode(test::BuiltInArenas())));
    EXPECT_EQ(Parse(data), test::BuiltInArenas());
}

// Data Studio's first export (Apollo, Dec 2 2026), tagged "ADF": refused as any other wrong tag.
TEST(ArenaFile, DataStudiosFirstExportIsRefusedForItsAdfTag)
{
    const std::string data = Fixture("data_studio_adf.epf");
    ASSERT_EQ(data.size(), 170U);
    EXPECT_EQ(data.substr(0, 3), "ADF");
    EXPECT_EQ(refusal(data), "the file does not start with \"EAF\"");
}

// The same export with the "EAF" tag: Data Studio's own values, decoded field for field.
TEST(ArenaFile, DataStudiosExportDecodes)
{
    const std::string data = Fixture("data_studio_eaf.eaf");
    EXPECT_EQ(data.substr(3), Fixture("data_studio_adf.epf").substr(3)) << "only the tag differs";
    const ArenaFile file = Parse(data);
    EXPECT_EQ(file.rid1, 37620);
    EXPECT_EQ(file.rid2, 12945);
    EXPECT_EQ(file.version, 1);
    ASSERT_EQ(file.arenas.size(), 6U);
    const ArenaFile builtIn = test::BuiltInArenas();
    // map, active, spawn_time, min_players, and the spawns: the first five the original's tiles
    const int expected[6][5] = {{46, 1, 90, 3, 8},  {137, 1, 30, 2, 2}, {138, 1, 30, 2, 2},
                                {183, 1, 90, 3, 5}, {184, 1, 90, 3, 5}, {317, 1, 120, 3, 9}};
    for (std::size_t i = 0; i < 6; ++i) {
        const Arena& a = file.arenas[i];
        EXPECT_EQ(a.map, expected[i][0]) << i;
        EXPECT_EQ(a.active, expected[i][1]) << i;
        EXPECT_EQ(a.spawnTime, expected[i][2]) << i;
        EXPECT_EQ(a.minPlayers, expected[i][3]) << i;
        EXPECT_EQ(a.spawns.size(), static_cast<std::size_t>(expected[i][4])) << i;
        if (i < 5) {
            EXPECT_EQ(a.spawns, builtIn.arenas[i].spawns) << "map " << a.map;
        }
    }
    const std::vector<ArenaSpawn> map317{{36, 2, 4, 5},   {36, 4, 3, 11},  {36, 6, 8, 14},
                                         {36, 8, 10, 8},  {36, 10, 14, 5}, {36, 12, 19, 4},
                                         {36, 14, 19, 9}, {36, 16, 15, 2}, {36, 18, 21, 3}};
    EXPECT_EQ(file.arenas[5].spawns, map317);
    EXPECT_EQ(Encode(file), data) << "the writer gives the export's bytes back";
}

TEST(ArenaFile, ABadTagIsRefused)
{
    std::string data = Encode(test::BuiltInArenas());
    data[2] = 'X';
    EXPECT_EQ(refusal(data), "the file does not start with \"EAF\"");
    EXPECT_EQ(refusal("EIF" + data.substr(3)), "the file does not start with \"EAF\"");
}

TEST(ArenaFile, AFileShorterThanItsHeaderIsRefused)
{
    EXPECT_EQ(refusal(""), "the file has 0 bytes, shorter than the 10-byte header");
    EXPECT_EQ(refusal("EAF\x01\x01"), "the file has 5 bytes, shorter than the 10-byte header");
}

TEST(ArenaFile, ACountAboveTheRecordsIsRefusedAtTheFirstMissingArena)
{
    ArenaFile file = test::BuiltInArenas();
    std::string data = Encode(file);
    data.replace(7, 2, bytes({7, 254})); // 6 arenas, 5 written
    EXPECT_EQ(refusal(data), "arena 6 of 6 runs past the end of the file");
}

TEST(ArenaFile, ACountBelowTheRecordsIsRefusedByTheBytesLeft)
{
    std::string data = Encode(test::BuiltInArenas());
    data.replace(7, 2, bytes({5, 254})); // 4 arenas, 5 written: map 184's 6 + 20 bytes are left
    EXPECT_EQ(refusal(data), "the header counts 4 arenas, and 26 bytes follow the last of them");
    EXPECT_EQ(refusal(Encode(test::BuiltInArenas()) + "x"),
              "the header counts 5 arenas, and 1 bytes follow the last of them");
}

TEST(ArenaFile, ATruncatedFileIsRefusedNamingTheArenaAndTheSpawn)
{
    const std::string data = Encode(test::BuiltInArenas());
    // the last spawn of the last arena (map 184) cut by one byte
    EXPECT_EQ(refusal(data.substr(0, data.size() - 1)),
              "arena 5 (map 184): spawn 5 of 5 runs past the end of the file");
    // cut inside the second arena's own 6 bytes: after the header, arena 1 is 6 + 32 bytes
    EXPECT_EQ(refusal(data.substr(0, kHeaderSize + 6 + 32 + 3)), "arena 2 of 5 runs past the end of the file");
}

TEST(ArenaFile, TheWriterRefusesAValueItsFieldCannotHold)
{
    ArenaFile file;
    file.arenas.push_back(Arena{1, 1, 253, 4, {}});
    EXPECT_THROW(Encode(file), std::out_of_range);
    file.arenas[0] = Arena{64009, 1, 0, 4, {}};
    EXPECT_THROW(Encode(file), std::out_of_range);
    file.arenas[0] = Arena{64008, 1, 252, 252, {}};
    EXPECT_EQ(Parse(Encode(file)), file);
}

TEST(ArenaFile, LoadGivesNothingWithoutTheFileAndNamesTheFileInARefusal)
{
    const std::filesystem::path folder = std::filesystem::current_path() / "verity_arena_file_test";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    EXPECT_FALSE(Load(folder).has_value());
    {
        std::ofstream out(folder / "dta001.eaf", std::ios::binary);
        out << Encode(test::BuiltInArenas());
    }
    ASSERT_TRUE(Load(folder).has_value());
    EXPECT_EQ(*Load(folder), test::BuiltInArenas());
    {
        std::ofstream out(folder / "dta001.eaf", std::ios::binary | std::ios::trunc);
        out << "EIF";
    }
    try {
        Load(folder);
        ADD_FAILURE() << "a 3-byte file was taken";
    } catch (const ArenaFileError& e) {
        EXPECT_EQ(std::string(e.what()),
                  (folder / "dta001.eaf").generic_string() + ": the file has 3 bytes, shorter than the 10-byte header");
    }
    std::filesystem::remove_all(folder);
}

} // namespace
} // namespace verity::arenas
