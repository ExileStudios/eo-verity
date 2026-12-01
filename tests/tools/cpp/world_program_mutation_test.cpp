// Seeded corruption of the source (EOSERV_IMPORT.md 10.4): whatever the corruption, a clean exit code and a report,
// never a crash or a partial write, and a world verify finds nothing wrong with when the import succeeds. EOSERV's
// pubs, INI files, news and quests (seed 1300), REOSERV's Config.toml, server pubs, news, maps and quests (seed
// 1302), and REOSERV's JSON pubs (seed 1303).
#include "world_program.h"

#include <gtest/gtest.h>

#include <set>

namespace {

using namespace verity::worldprogram;

// The exit codes a corrupted source may give: a crash is any other.
const std::set<int>& cleanExits()
{
    static const std::set<int> codes = {0, 1, 3, 5};
    return codes;
}

class MutationTest : public ProgramTest {
protected:
    // `runs` imports of `pristine`'s copy at src, each with one of `targets` corrupted by `corrupt`.
    template <typename CorruptOne>
    void Corrupted(std::uint32_t seed, int runs, const std::vector<std::string>& targets, const std::string& kind,
                   bool checkLastLine, CorruptOne corrupt)
    {
        Seeded rng(seed);
        const fs::path pristine = tmp / "pristine";
        CopyTree(src, pristine);
        for (int run = 0; run < runs; ++run) {
            fs::remove_all(src);
            CopyTree(pristine, src);
            const std::string& rel = rng.Choice(targets);
            const std::string how = corrupt(rng, src / rel);
            fs::remove_all(to);
            const ImportRun result = RunImport({"--accept-loss"}, kind);
            std::string label = "run ";
            label.append(std::to_string(run)).append(" (").append(how).append(" ").append(rel).append(")");
            ASSERT_TRUE(cleanExits().contains(result.code)) << label << ": exit " << result.code << ": " << result.err;
            if (checkLastLine) {
                EXPECT_EQ(LastLine(result.err), "exit " + std::to_string(result.code)) << label;
            }
            if (result.code != 0) {
                if (checkLastLine) {
                    EXPECT_FALSE(fs::exists(to)) << label << ": exit " << result.code << ", then " << result.err;
                }
            } else {
                EXPECT_EQ(VerifyProblems(to), std::vector<std::string>{}) << label;
            }
        }
    }
};

TEST_F(MutationTest, CorruptedSources)
{
    Source();
    Corrupted(1300, 80,
              {"data/pub/dat001.eif", "data/pub/dtn001.enf", "data/pub/dsl001.esf", "data/pub/dat001.ecf",
               "data/shops.ini", "data/skills.ini", "data/drops.ini", "data/home.ini", "data/news.txt", "config.ini",
               "data/quests/00001.eqf", "data/quests/00002.eqf", "data/quests/00007.eqf"},
              "eoserv", true, Corrupt);
}

// The seeded corruption run over REOSERV's files: Config.toml, the server pubs, the news, the maps.
TEST_F(MutationTest, CorruptedReoservSources)
{
    src = tmp / "reoserv";
    fx::MakeReoserv(src);
    Corrupted(1302, 40,
              {"config/Config.toml", "data/pub/dts001.esf", "data/pub/dsm001.emf", "data/pub/din001.eid",
               "data/pub/dtd001.edf", "data/pub/ttd001.etf", "data/pub/dtn001.enf", "data/news.txt", "data/maps/5.emf",
               "data/quests/7.eqf"},
              "reoserv", true, Corrupt);
}

// REOSERV's JSON pubs, each corruption a few bytes changed to JSON's own characters.
TEST_F(MutationTest, CorruptedJson)
{
    src = tmp / "reoserv";
    fx::MakeReoserv(src, true);
    Corrupted(1303, 30,
              {"data/pub/items/00001.json", "data/pub/npcs/00001.json", "data/pub/npcs/00008.json",
               "data/pub/spells/00002.json", "data/pub/classes/00001.json", "data/pub/shops/00002.json",
               "data/pub/skill_masters/00001.json", "data/pub/inns/00001.json"},
              "reoserv", false, [](Seeded& rng, const fs::path& path) {
                  std::string data = ReadBytes(path);
                  static const std::string kJsonBytes = "0123456789-.,\"{}[]: ";
                  for (int i = rng.Between(1, 4); i > 0; --i) {
                      const char byte = kJsonBytes[rng.Below(kJsonBytes.size())]; // the byte, then its place
                      data[rng.Below(data.size())] = byte;
                  }
                  fx::WriteBytes(path, data);
                  return std::string("json");
              });
}

} // namespace
