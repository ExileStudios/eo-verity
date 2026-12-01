#include "verity/tools/Issues.h"

#include <gtest/gtest.h>

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using verity::tools::AcceptedLoss;
using verity::tools::AcceptLosses;
using verity::tools::CountOf;
using verity::tools::Issue;
using verity::tools::ReadAcceptedLosses;
using verity::tools::Severity;
using verity::tools::SeverityName;
using verity::tools::SeverityOf;

const char* const kTool = "verity-dbtool import-eoserv";

TEST(Issues, EveryCodeHasItsSeverity)
{
    EXPECT_EQ(SeverityOf("schema_unknown"), Severity::Error);
    EXPECT_EQ(SeverityOf("board_post_dropped"), Severity::Loss);
    EXPECT_EQ(SeverityOf("quest_not_carried"), Severity::Loss);
    EXPECT_EQ(SeverityOf("password_reset_required"), Severity::Warning);
    EXPECT_EQ(SeverityOf("drop_odds_kept"), Severity::Info);
    EXPECT_THROW(SeverityOf("not_a_code"), std::logic_error);
    EXPECT_STREQ(SeverityName(Severity::Loss), "loss");
}

TEST(Issues, CountOfCountsBySeverity)
{
    const std::vector<Issue> issues = {{"text_truncated", "accounts", "name=a", "realname", "cut"},
                                       {"defaulted", "", "", "", "d"},
                                       {"text_truncated", "accounts", "name=b", "realname", "cut"}};
    EXPECT_EQ(CountOf(issues, Severity::Loss), 2U);
    EXPECT_EQ(CountOf(issues, Severity::Info), 1U);
    EXPECT_EQ(CountOf(issues, Severity::Error), 0U);
}

TEST(Issues, AnAcceptLossFileIsReadAndChecked)
{
    const auto list = ReadAcceptedLosses(
        R"({"format": 1, "tool": "verity-dbtool import-eoserv", "accept": [{"code": "text_truncated", "key": 7}]})",
        kTool);
    ASSERT_EQ(list.size(), 1U);
    EXPECT_EQ(list[0].code, "text_truncated");
    EXPECT_EQ(list[0].key, std::optional<std::string>("7"));
    EXPECT_FALSE(list[0].table.has_value());
    for (const char* bad :
         {"[]", "{\"format\": 2, \"accept\": []}", "{\"format\": 1}", "{\"format\": 1, \"accept\": [], \"extra\": 1}",
          "{\"format\": 1, \"tool\": \"verity-worldtool import\", \"accept\": []}",
          "{\"format\": 1, \"accept\": [{\"code\": \"defaulted\"}]}",
          "{\"format\": 1, \"accept\": [{\"code\": \"nope\"}]}",
          "{\"format\": 1, \"accept\": [{\"code\": \"text_truncated\", \"x\": 1}]}",
          "{\"format\": 1, \"accept\": [{\"code\": \"text_truncated\", \"key\": true}]}",
          "{\"format\": 1, \"accept\": [{\"table\": \"accounts\"}]}", "not json"}) {
        EXPECT_THROW(ReadAcceptedLosses(bad, kTool), std::invalid_argument) << bad;
    }
}

TEST(Issues, AnEntryCoversTheIssuesWhoseFieldsItNames)
{
    Issue world("value_clamped", "", "MaxShopBuy", "", "clamped");
    world.file = "config/server.ini";
    const Issue db("value_clamped", "characters", "name=a", "level", "clamped");
    AcceptedLoss byFile;
    byFile.code = "value_clamped";
    byFile.file = "config/server.ini";
    EXPECT_TRUE(byFile.covers(world));
    EXPECT_FALSE(byFile.covers(db));
    AcceptedLoss emptyFile;
    emptyFile.code = "value_clamped";
    emptyFile.file = "";
    EXPECT_TRUE(emptyFile.covers(db));
    AcceptedLoss byCode;
    byCode.code = "value_clamped";
    EXPECT_TRUE(byCode.covers(world));
    EXPECT_TRUE(byCode.covers(db));
}

TEST(Issues, AcceptLossesMarksEachLossWithItsFirstEntry)
{
    std::vector<Issue> issues = {{"text_truncated", "accounts", "name=a", "realname", "cut"},
                                 {"defaulted", "", "", "", "d"},
                                 {"level_clamped", "characters", "name=b", "level", "clamped"}};
    const auto list = ReadAcceptedLosses(R"({"format": 1, "accept": [{"code": "level_clamped"},
        {"code": "text_truncated", "key": "name=a"}, {"code": "text_truncated"}]})",
                                         kTool);
    const auto uncovered = AcceptLosses(issues, &list);
    EXPECT_TRUE(uncovered.empty());
    EXPECT_TRUE(issues[0].accepted);
    EXPECT_EQ(issues[0].acceptedEntry, 1U);
    EXPECT_FALSE(issues[1].accepted);
    EXPECT_EQ(issues[2].acceptedEntry, 0U);

    std::vector<Issue> again = {{"text_truncated", "accounts", "name=c", "realname", "cut"}};
    const auto narrow =
        ReadAcceptedLosses(R"({"format": 1, "accept": [{"code": "text_truncated", "key": "x"}]})", kTool);
    const auto left = AcceptLosses(again, &narrow);
    ASSERT_EQ(left.size(), 1U);
    EXPECT_EQ(left[0].key, "name=c");
    EXPECT_FALSE(again[0].accepted);

    std::vector<Issue> all = issues;
    for (Issue& i : all) {
        i.accepted = false;
        i.acceptedEntry.reset();
    }
    EXPECT_TRUE(AcceptLosses(all, nullptr).empty());
    EXPECT_TRUE(all[0].accepted);
    EXPECT_FALSE(all[1].accepted);
    EXPECT_FALSE(all[0].acceptedEntry.has_value());
}

} // namespace
