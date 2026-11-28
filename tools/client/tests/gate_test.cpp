// verity-clientdev check: the names --only and --skip take.
#include "Arguments.h"
#include "ClientGate.h"

#include "test_folder.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using verity::clientdev::UsageError;
using namespace verity::clientdev::gate;

// The message of the usage error `args` give, run in an empty folder (so a stage that did run would fail, not pass);
// empty when there is none.
std::string UsageErrorOf(const std::vector<std::string>& args, const fs::path& repo)
{
    try {
        Command(args, repo);
    } catch (const UsageError& error) {
        return error.what();
    }
    return "";
}

TEST(ClientDevGate, AnUnknownStageIsAUsageErrorBeforeAnyStageRuns)
{
    const verity::tools::test::Folder folder;
    // "format,nope": format would run first, in a folder with no sources; the typo stops the run before it starts.
    EXPECT_EQ(UsageErrorOf({"--only", "format,nope"}, folder.path()),
              "--only: no stage nope (the stages: format, inventory, ledger, native, sanitize, web, web_sanitize, "
              "probe, present, compat)");
    EXPECT_EQ(UsageErrorOf({"--only=tidy"}, folder.path()).rfind("--only: no stage tidy (the stages: format,", 0), 0u);
    EXPECT_EQ(UsageErrorOf({"--skip", "native,sanitise"}, folder.path()).rfind("--skip: no stage sanitise (", 0), 0u);
    // a stage name is whole and exact
    EXPECT_FALSE(UsageErrorOf({"--only", "Web"}, folder.path()).empty());
    EXPECT_FALSE(UsageErrorOf({"--only", "web "}, folder.path()).empty());
    EXPECT_TRUE(fs::is_empty(folder.path()));
}

TEST(ClientDevGate, EveryStageNameIsAccepted)
{
    const verity::tools::test::Folder folder;
    // Skipping every stage runs none: each name is known, so the run passes with nothing to do.
    std::string all;
    for (const std::string& stage : Stages()) {
        all += (all.empty() ? "" : ",") + stage;
    }
    EXPECT_EQ(Command({"--skip", all}, folder.path()), 0);
    EXPECT_EQ(Command({"--only", "compat", "--skip", "compat"}, folder.path()), 0);
}

} // namespace
