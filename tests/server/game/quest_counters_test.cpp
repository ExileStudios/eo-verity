// ADAPTATIONS.md A-DIRCLOSE: QuestCounters reads the cache folder (its constructor's Load, and Clear, which maxkills
// runs each night) with opendir and never closed it: each read kept a directory stream, its descriptor and its
// 32 KB buffer, for the life of the process (valgrind: definitely lost, from Load). The test counts the process's
// open descriptors (Linux's /proc/self/fd), which an unclosed stream keeps one of.
#include <gtest/gtest.h>

#include "Questcounters.h"

#include <filesystem>
#include <memory>
#include <random>
#include <string>

namespace {

namespace fs = std::filesystem;

#ifdef __linux__
int OpenDescriptors()
{
    int count = 0;
    for ([[maybe_unused]] const fs::directory_entry& entry : fs::directory_iterator("/proc/self/fd")) {
        ++count;
    }
    return count;
}
#endif

// A server folder with an empty cache/ folder.
class QuestCounterFolder : public ::testing::Test {
protected:
    void SetUp() override
    {
        std::random_device random;
        dir_ = fs::temp_directory_path() / ("verity-quest-counters-test-" + std::to_string(random()));
        fs::create_directories(dir_ / "cache");
        previous_ = fs::current_path();
        fs::current_path(dir_);
    }
    void TearDown() override
    {
        fs::current_path(previous_);
        std::error_code ignored;
        fs::remove_all(dir_, ignored);
    }

    fs::path dir_;
    fs::path previous_;
};

TEST_F(QuestCounterFolder, ReadingAndClearingTheCacheFolderLeavesNoDirectoryOpen)
{
#ifdef __linux__
    const int before = OpenDescriptors();
    auto counters = std::make_unique<QuestCounters>();
    EXPECT_EQ(OpenDescriptors(), before) << "the load's";
    counters->Clear();
    EXPECT_EQ(OpenDescriptors(), before) << "the clear's";
#else
    GTEST_SKIP() << "counts the descriptors in /proc/self/fd";
#endif
}

} // namespace
