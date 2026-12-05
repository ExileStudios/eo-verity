// ADAPTATIONS.md A-NUL, a missing pub file: the loaders do `h = FileOpen(path); size = FileSeek(h, 0, 2);
// X = new char[size + 1]; FileRead(h, X, size);` with no check of h, so a missing file gives size -1 and a zero-length
// block. The port's added terminator must then stay inside the block (it wrote X[-1], one byte before the heap
// block: the debug CRT reports the corruption, AddressSanitizer stops on it). BCB5 wrote nothing there: the string
// read the block's leftover byte and SetLength(-1) emptied it, so the loader saw an empty file, raised ERangeError on
// `data[1]` and its catch closed the handle. A size of -1 is now taken as 0 (a block of one byte, its NUL): the string
// read past a zero-length block, which the zeroed heap's block hid and valgrind (whose operator new replaces it)
// shows. The tests run in a server folder of their own; the classes, items, spells and npcs are not among them: a
// missing one is read again and again, as in the original, and its loader never returns.
#include <gtest/gtest.h>

#include "Innvalues.h"
#include "Learnvalues.h"
#include "Npcvalues.h"
#include "Shopvalues.h"

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

namespace {

namespace fs = std::filesystem;

// A server folder with an empty pub/ folder, or only the files a test writes.
class MissingPubFile : public ::testing::Test {
protected:
    void SetUp() override
    {
        std::random_device random;
        dir_ = fs::temp_directory_path() / ("verity-missing-pub-test-" + std::to_string(random()));
        fs::create_directories(dir_ / "pub");
        previous_ = fs::current_path();
        fs::current_path(dir_);
    }
    void TearDown() override
    {
        fs::current_path(previous_);
        std::error_code ignored;
        fs::remove_all(dir_, ignored);
    }
    void write(const std::string& name, const std::string& bytes) const
    {
        std::ofstream(dir_ / "pub" / name, std::ios::binary) << bytes;
    }

    fs::path dir_;
    fs::path previous_;
};

TEST_F(MissingPubFile, AnInnFileThatIsMissingLoadsNoInnsAndCorruptsNothing)
{
    InnValues inns;
    EXPECT_EQ(inns.record_list.size(), 0u);
}

TEST_F(MissingPubFile, ASkillMasterFileThatIsMissingLoadsNoMastersAndCorruptsNothing)
{
    LearnValues masters;
    EXPECT_EQ(masters.record_list.size(), 0u);
}

TEST_F(MissingPubFile, AShopFileThatIsMissingLoadsNoShopsAndCorruptsNothing)
{
    ShopValues shops;
    EXPECT_EQ(shops.record_list.size(), 0u);
}

// An npc file of no npcs ("ENF", two ids, a count of 0 and a version, each digit 1 for 0), then the drops
// (pub/dtd001.edf) and the talk (pub/ttd001.etf), both missing.
TEST_F(MissingPubFile, DropAndTalkFilesThatAreMissingLoadNothing)
{
    write("dtn001.enf", std::string("ENF") + std::string(7, '\x01'));
    NpcValues npcs;
    EXPECT_EQ(npcs.record_list.size(), 0u);
}

} // namespace
