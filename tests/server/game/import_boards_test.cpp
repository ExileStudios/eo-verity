// docs/server/EOSERV_IMPORT.md 1.7 (D4): the pub/dbb001.ebf the import writes for REOSERV's boards loads in the
// original's MsgBoardController as the posts it was made from, and the original saves it back byte for byte. The
// controller is the original's and is not changed for the import.
#include <gtest/gtest.h>

#include "Msgboardcontrol.h"
#include "tools/import/Boards.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>

namespace {

namespace fs = std::filesystem;
namespace imp = verity::import;

std::string bytesOf(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string text(const String& s)
{
    return s.Length() == 0 ? std::string() : std::string(s.c_str(), static_cast<std::size_t>(s.Length()));
}

// A server folder of its own: the controller reads and writes ./pub/dbb001.ebf.
class BoardsFolder : public ::testing::Test {
protected:
    void SetUp() override
    {
        std::random_device random;
        dir_ = fs::temp_directory_path() / ("verity-boards-test-" + std::to_string(random()));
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
    fs::path file() const { return dir_ / "pub" / "dbb001.ebf"; }
    void write(const std::string& bytes) const { std::ofstream(file(), std::ios::binary) << bytes; }

    fs::path dir_;
    fs::path previous_;
};

TEST_F(BoardsFolder, TheOriginalLoadsTheImportedBoardsAndSavesThemBackTheSame)
{
    imp::Boards boards;
    boards[0] = {{"alice", "Hello", "A first post"}, {"bob", "Selling", "5 gold,\r\neach"}};
    for (int i = 0; i < 28; ++i) {
        boards[2].push_back({"carol", "Post " + std::to_string(i), std::string(1200, static_cast<char>('a' + i % 26))});
    }
    const std::string bytes = imp::BoardsFileBytes(boards);
    write(bytes);
    {
        MsgBoardController control; // loads it
        ASSERT_EQ(control.boards[0].size(), 2U);
        EXPECT_EQ(text(control.boards[0][0].poster), "alice"); // newest first, as written
        EXPECT_EQ(text(control.boards[0][1].subject), "Selling");
        EXPECT_EQ(text(control.boards[0][1].message), "5 gold,\r\neach");
        EXPECT_EQ(control.boards[1].size(), 0U);
        ASSERT_EQ(control.boards[2].size(), 28U);
        EXPECT_EQ(text(control.boards[2][27].subject), "Post 27");
        EXPECT_EQ(text(control.boards[2][27].message).size(), 1200U);
        // what a player is sent: the list (at most 24) and a post
        const std::string list = text(control.GetBoard(1));
        EXPECT_NE(list.find("alice\xFFHello\xFF"), std::string::npos);
        const int id = control.boards[0][1].id;
        EXPECT_EQ(text(control.GetPost(1, id)).substr(2), "5 gold,\r\neach");
    } // and saves it as it stops
    EXPECT_EQ(bytesOf(file()), bytes);
}

TEST_F(BoardsFolder, NoPostsIsTheFileTheOriginalWritesWithEmptyBoards)
{
    {
        MsgBoardController control; // no file: no posts, and the empty boards are saved
    }
    const std::string saved = bytesOf(file());
    EXPECT_EQ(saved, imp::BoardsFileBytes(imp::Boards{}));
    EXPECT_TRUE(imp::IsEmptyBoardsFile(saved));
    imp::Boards one;
    one[4] = {{"dave", "s", "m"}};
    EXPECT_FALSE(imp::IsEmptyBoardsFile(imp::BoardsFileBytes(one)));
}

} // namespace
