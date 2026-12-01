#include "verity/tools/ReportEnvelope.h"

#include <gtest/gtest.h>

#include <map>
#include <string>

namespace {

using namespace verity::tools;

ReportEnvelope sample()
{
    ReportEnvelope r;
    r.tool = "verity-x import";
    r.version = "1.3.0";
    r.mode = "dry-run";
    return r;
}

TEST(ReportEnvelope, AnEmptyReport)
{
    const ReportEnvelope r = sample();
    EXPECT_EQ(r.json("  \"source\": {},\n"),
              "{\n"
              "  \"tool\": \"verity-x import\",\n"
              "  \"version\": \"1.3.0\",\n"
              "  \"mode\": \"dry-run\",\n"
              "  \"source\": {},\n"
              "  \"issues\": [],\n"
              "  \"summary\": { \"error\": 0, \"loss\": 0, \"warning\": 0, \"info\": 0 },\n"
              "  \"note\": \"\",\n"
              "  \"result\": \"ok\",\n"
              "  \"exit_code\": 0\n"
              "}\n");
}

TEST(ReportEnvelope, IssuesAcceptedAndUncovered)
{
    ReportEnvelope r = sample();
    Issue lost("level_clamped", "characters", "name=a", "level", "250 to 200", {{1, 250}});
    lost.accepted = true;
    lost.acceptedEntry = 0;
    r.add(lost);
    Issue world("value_clamped", "", "MaxShopBuy", "", "clamped");
    world.file = "shops.ini";
    r.add(world);
    r.uncovered = {world};
    r.acceptedBy = "accept.json";
    r.note = "n";
    r.exitCode = kExitLoss;
    EXPECT_EQ(r.json(""),
              "{\n"
              "  \"tool\": \"verity-x import\",\n"
              "  \"version\": \"1.3.0\",\n"
              "  \"mode\": \"dry-run\",\n"
              "  \"issues\": [\n"
              "    { \"code\": \"level_clamped\", \"severity\": \"loss\", \"table\": \"characters\", \"key\": "
              "\"name=a\", \"field\": \"level\", \"detail\": \"250 to 200\", \"lost\": [[1, 250]], \"accepted\": true, "
              "\"accepted_entry\": 0 },\n"
              "    { \"code\": \"value_clamped\", \"severity\": \"loss\", \"file\": \"shops.ini\", \"table\": \"\", "
              "\"key\": \"MaxShopBuy\", \"field\": \"\", \"detail\": \"clamped\", \"lost\": [] }\n"
              "  ],\n"
              "  \"summary\": { \"error\": 0, \"loss\": 2, \"warning\": 0, \"info\": 0 },\n"
              "  \"accepted_by\": \"accept.json\",\n"
              "  \"uncovered\": [\n"
              "    { \"code\": \"value_clamped\", \"file\": \"shops.ini\", \"table\": \"\", \"key\": \"MaxShopBuy\", "
              "\"field\": \"\" }\n"
              "  ],\n"
              "  \"note\": \"n\",\n"
              "  \"result\": \"loss\",\n"
              "  \"exit_code\": 3\n"
              "}\n");
}

TEST(ReportEnvelope, TheResultFollowsTheExitCode)
{
    ReportEnvelope r = sample();
    EXPECT_EQ(r.result(), "ok");
    r.add({"text_truncated", "accounts", "name=a", "realname", "cut"});
    EXPECT_EQ(r.result(), "accepted");
    r.exitCode = kExitTargetNotReady;
    EXPECT_EQ(r.result(), "not-ready");
    r.exitCode = kExitSourceUnknown;
    EXPECT_EQ(r.result(), "unknown-source");
    r.exitCode = kExitUsage;
    EXPECT_EQ(r.result(), "usage");
    r.exitCode = kExitResume;
    EXPECT_EQ(r.result(), "resume");
    r.exitCode = kExitRuntime;
    EXPECT_EQ(r.result(), "failed");
    r.add({"schema_unknown", "", "", "", "?"});
    EXPECT_EQ(r.result(), "error");
}

TEST(ReportEnvelope, CountsOneLinePerTable)
{
    EXPECT_EQ(CountsJson({}), "  \"counts\": {},\n");
    std::map<std::string, Count> counts;
    counts["guilds"] = {2, 1, 1};
    counts["accounts"] = {3, 3, 0};
    EXPECT_EQ(CountsJson(counts), "  \"counts\": {\n"
                                  "    \"accounts\": { \"read\": 3, \"written\": 3, \"skipped\": 0 },\n"
                                  "    \"guilds\": { \"read\": 2, \"written\": 1, \"skipped\": 1 }\n"
                                  "  },\n");
}

} // namespace
