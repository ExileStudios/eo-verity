// verity-worldtool's import rules one at a time: EOSERV's numbers, the drop shares, the JSON and report layout, and
// server.ini as the original reads it. The whole import on the fixture worlds is worldtool_program_tests',
// on the built program.
#include "tools/world/Eoserv.h"
#include "tools/world/EoservSettings.h"
#include "tools/world/Files.h"
#include "tools/world/Report.h"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <limits>
#include <random>
#include <string>

namespace world = verity::tools::world;

TEST(WorldEoservNumbers, TdParseReadsUnitsAsEoservDoes)
{
    EXPECT_DOUBLE_EQ(world::TdParse("1.5"), 1.5);
    EXPECT_DOUBLE_EQ(world::TdParse("2m"), 120.0);
    EXPECT_DOUBLE_EQ(world::TdParse("500ms"), 0.5);
    EXPECT_DOUBLE_EQ(world::TdParse("50%"), 0.5);
    EXPECT_DOUBLE_EQ(world::TdParse("1h30m"), 5400.0);
    EXPECT_DOUBLE_EQ(world::TdParse("3-"), -3.0);   // a "-" anywhere negates the whole
    EXPECT_DOUBLE_EQ(world::TdParse("1x2"), 12.0);  // any other character is skipped
    EXPECT_TRUE(std::signbit(world::TdParse("-"))); // nothing, negated
}

TEST(WorldEoservNumbers, ToIntGoesTowardZeroAndSaturates)
{
    EXPECT_EQ(world::ToInt("2.9"), 2);
    EXPECT_EQ(world::ToInt("-2.9"), -2);
    EXPECT_EQ(world::ToInt(std::string(30, '9')), std::numeric_limits<std::int64_t>::max());
    EXPECT_EQ(world::ToInt("-" + std::string(30, '9')), std::numeric_limits<std::int64_t>::min());
}

TEST(WorldEoservNumbers, ExplodeKeepsEmptyPieces)
{
    EXPECT_EQ(world::Explode(',', ""), (std::vector<std::string>{""}));
    EXPECT_EQ(world::Explode(',', "1,,2,"), (std::vector<std::string>{"1", "", "2", ""}));
}

TEST(WorldDrops, AmountShareLeavesOutTheZeroRoll)
{
    EXPECT_DOUBLE_EQ(world::AmountShare(1, 5), 1.0);
    EXPECT_DOUBLE_EQ(world::AmountShare(0, 0), 0.0);
    EXPECT_DOUBLE_EQ(world::AmountShare(0, 3), 0.75);
}

TEST(WorldDrops, ShareOutGivesTheLargestRemaindersFirst)
{
    EXPECT_EQ(world::ShareOut({32000.4, 31999.6}), (std::vector<std::int64_t>{32000, 32000}));
    // Equal fractions: the first share takes the one left over.
    EXPECT_EQ(world::ShareOut({100.5, 200.5}), (std::vector<std::int64_t>{101, 200}));
}

TEST(WorldDrops, ShareOutTakesTheMinimumOfOneOffTheMostRaised)
{
    // Two tiny shares get 1 each; the sum is then one over 64,000, which comes off the share rounding raised most
    // (the last of equals first), never below 1.
    EXPECT_EQ(world::ShareOut({0.2, 0.2, 63999.6}), (std::vector<std::int64_t>{1, 1, 63998}));
    EXPECT_EQ(world::ShareOut({0.0, 5.0}), (std::vector<std::int64_t>{0, 5}));
    EXPECT_THROW(world::ShareOut({std::nan("")}), std::domain_error);
}

TEST(WorldDrops, ShareOutRoundsTheTotalHalfToEven)
{
    // 2.5 rounds to 2: the floors already give it.
    EXPECT_EQ(world::ShareOut({1.25, 1.25}), (std::vector<std::int64_t>{1, 1}));
    // 3.5 rounds to 4: two more than the floors, one to each.
    EXPECT_EQ(world::ShareOut({1.75, 1.75}), (std::vector<std::int64_t>{2, 2}));
}

TEST(WorldReport, TheReportIsJsonDumpsWithIndentTwoAndUtf8)
{
    world::Report report("verity-worldtool import", "1.3.0", "check");
    report.Add("defaulted", "caf\xc3\xa9", {{"file", "a.ini"}, {"lost", world::TextList({"x"})}});
    report.Count("maps", 2, 1, 1);
    const std::string text =
        verity::tools::WriteJson(report.Envelope(world::Acceptance::Nothing(), 0), world::ReportLayout());
    EXPECT_NE(text.find("\n  \"counts\": {\n    \"maps\": {\n      \"read\": 2,"), std::string::npos);
    EXPECT_NE(text.find("\"detail\": \"caf\xc3\xa9\""), std::string::npos);
    EXPECT_NE(text.find("\"lost\": [\n        \"x\"\n      ],"), std::string::npos);
}

TEST(WorldReport, IssuesKeepTheirFieldsInOrderAndLeaveOutNull)
{
    world::Report report("verity-worldtool import", "1.3.0", "check");
    report.Add("value_clamped", "x", {{"file", "a.ini"}, {"key", world::IssueValue()}, {"field", "f"}, {"value", 300}});
    const verity::tools::JsonValue& issue = report.Issues().at(0);
    std::vector<std::string> names;
    names.reserve(issue.members.size());
    for (const auto& [name, value] : issue.members) {
        names.push_back(name);
    }
    EXPECT_EQ(names, (std::vector<std::string>{"code", "severity", "file", "field", "value", "detail"}));
    EXPECT_EQ(issue.find("severity")->text, "loss");
    EXPECT_EQ(report.ExitCode(world::Acceptance::Nothing()), world::kExitLoss);
    EXPECT_EQ(report.ExitCode(world::Acceptance::Every()), world::kExitOk);
    EXPECT_EQ(report.Result(world::Acceptance::Every()), "accepted");
}

TEST(WorldReport, AnErrorWithSchemaUnknownIsExitFive)
{
    world::Report report("verity-worldtool import", "1.3.0", "import");
    report.Add("source_unreadable", "x");
    EXPECT_EQ(report.ExitCode(world::Acceptance::Every()), world::kExitRuntime);
    report.Add("schema_unknown", "y");
    EXPECT_EQ(report.ExitCode(world::Acceptance::Every()), world::kExitSource);
    const verity::tools::JsonValue envelope = report.Envelope(world::Acceptance::Nothing(), 5);
    std::vector<std::string> names;
    names.reserve(envelope.members.size());
    for (const auto& [name, value] : envelope.members) {
        names.push_back(name);
    }
    EXPECT_EQ(names, (std::vector<std::string>{"tool", "version", "mode", "source", "target", "counts", "quests",
                                               "issues", "summary", "result", "exit_code"}));
}

class WorldServerIni : public testing::Test {
protected:
    void SetUp() override
    {
        std::random_device seed;
        folder_ = std::filesystem::temp_directory_path() / ("worldtool-ini-" + std::to_string(seed()));
        std::filesystem::create_directories(folder_);
    }
    void TearDown() override
    {
        std::error_code ignored;
        std::filesystem::remove_all(folder_, ignored);
    }
    std::filesystem::path folder_;
};

TEST_F(WorldServerIni, TheFirstLineOfAKeyGetsTheValueAndTheRestAreAdded)
{
    const std::filesystem::path ini = folder_ / "server.ini";
    world::WriteBytes(ini, "[Main]\r\nMax Maps = 5\nmaxmaps=6\rport=8078\r\n\x0bkeep\r\n");
    world::WriteServerIni(ini, {{"maxmaps", "278"}, {"maxquests", "250"}});
    EXPECT_EQ(world::ReadBytes(ini),
              "[Main]\r\nmaxmaps=278\r\nmaxmaps=6\r\nport=8078\r\n\x0bkeep\r\nmaxquests=250\r\n");
}

TEST_F(WorldServerIni, AMissingFileGetsTheKeysAlone)
{
    const std::filesystem::path ini = folder_ / "server.ini";
    world::WriteServerIni(ini, {{"maxmaps", "1"}});
    EXPECT_EQ(world::ReadBytes(ini), "maxmaps=1\r\n");
}
