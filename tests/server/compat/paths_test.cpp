#include <compat/Paths.h>
#include <compat/SysUtils.h>

#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#if !defined(_WIN32)
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

class PathsTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        // One folder per test: ctest runs the tests of this suite in parallel processes.
        root_ = std::filesystem::temp_directory_path() /
                (std::string("verity_paths_") + ::testing::UnitTest::GetInstance()->current_test_info()->name());
        std::filesystem::remove_all(root_);
        std::filesystem::create_directories(root_ / "Pub");
        std::ofstream(root_ / "Pub" / "DAT001.eif", std::ios::binary) << "EIFdata";
        old_ = std::filesystem::current_path();
        std::filesystem::current_path(root_);
    }
    void TearDown() override
    {
        std::filesystem::current_path(old_);
        std::filesystem::remove_all(root_);
    }

private:
    std::filesystem::path root_;
    std::filesystem::path old_;
};

} // namespace

TEST_F(PathsTest, WindowsSpellingFindsTheFile)
{
    // Backslashes and a different case, as the original writes its paths.
    std::FILE* f = compat::PathFopen(".\\pub\\dat001.EIF", "rb");
    ASSERT_NE(f, nullptr);
    std::fclose(f);
    EXPECT_EQ(compat::PathAccess("./pub/dat001.eif", 0), 0);
    EXPECT_TRUE(Sysutils::FileExists("pub/DAT001.EIF"));
}

TEST_F(PathsTest, FileHandleFunctionsReadLikeTheVcl)
{
    const int h = Sysutils::FileOpen("./pub/dat001.eif", Sysutils::fmOpenRead);
    ASSERT_GE(h, 0);
    EXPECT_EQ(Sysutils::FileSeek(h, 0, 2), 7);
    EXPECT_EQ(Sysutils::FileSeek(h, 0, 0), 0);
    char buf[8] = {};
    EXPECT_EQ(Sysutils::FileRead(h, buf, 3), 3);
    EXPECT_EQ(std::string(buf), "EIF");
    Sysutils::FileClose(h);
    EXPECT_EQ(Sysutils::FileOpen("./pub/missing.eif", Sysutils::fmOpenRead), -1);
    EXPECT_EQ(Sysutils::FileSeek(-1, 0, 2), -1);
    EXPECT_EQ(Sysutils::FileRead(-1, buf, 1), -1);
}

TEST_F(PathsTest, NewFileKeepsItsSpellingInAnExistingFolder)
{
    std::FILE* f = compat::PathFopen(".\\PUB\\new.txt", "wb");
    ASSERT_NE(f, nullptr);
    std::fclose(f);
    EXPECT_TRUE(std::filesystem::exists("Pub/new.txt"));
    EXPECT_EQ(compat::PathRemove("pub\\NEW.TXT"), 0);
}

#if !defined(_WIN32)
TEST_F(PathsTest, AFolderThatCannotBeListedKeepsThePartAsWritten)
{
    // A part that is not there is looked for without case in its folder; a folder that cannot be listed ends the
    // search, and the part is kept as written instead of the walk throwing.
    if (::geteuid() == 0)
        GTEST_SKIP() << "root lists every folder";
    std::filesystem::create_directories("Locked");
    ASSERT_EQ(::chmod("Locked", 0), 0);
    std::string resolved;
    EXPECT_NO_THROW(resolved = compat::ResolvePath("Locked/Missing/file.txt"));
    EXPECT_EQ(resolved, "Locked/Missing/file.txt");
    EXPECT_NO_THROW(resolved = compat::ResolvePath("./no-such-folder/Missing/file.txt"));
    EXPECT_EQ(resolved, "./no-such-folder/Missing/file.txt");
    ::chmod("Locked", 0700);
}
#endif
