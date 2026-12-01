// verity-worldtool's command line (Cli.h) and the losses an --accept-loss-file accepts (Report.h's Acceptance).
#include "tools/world/Cli.h"
#include "tools/world/Report.h"

#include "verity/tools/Issues.h"
#include "verity/tools/Json.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace world = verity::tools::world;

namespace {

struct Outcome {
    int code;
    std::string out;
    std::string err;
};

Outcome runTool(const std::vector<std::string>& args)
{
    std::ostringstream out;
    std::ostringstream err;
    const int code = world::WorldTool(args, "1.3.0", out, err);
    return {code, out.str(), err.str()};
}

bool endsWith(const std::string& text, const std::string& end)
{
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

std::vector<std::string> importArgs(std::vector<std::string> more)
{
    std::vector<std::string> args = {"import", "--source",  "eoserv", "--from",   "nowhere-a",
                                     "--base", "nowhere-b", "--to",   "nowhere-c"};
    args.insert(args.end(), more.begin(), more.end());
    return args;
}

world::Report lossReport()
{
    world::Report report("verity-worldtool import", "1.3.0", "import");
    report.Add("value_clamped", "too many", {{"file", "data/shops.ini"}, {"key", "MaxShopBuy"}});
    report.Add("quest_not_carried", "not translated", {{"file", "data/quests/00001.eqf"}});
    report.Add("arenas_not_carried", "no arenas");
    report.Add("defaulted", "an info");
    return report;
}

world::Acceptance listed(const std::string& accept)
{
    const std::string text = R"({"format": 1, "accept": )" + accept + "}";
    return world::Acceptance::Listed("accept.json", verity::tools::ReadAcceptedLosses(text, "verity-worldtool import"));
}

} // namespace

TEST(WorldCli, AUsageErrorIsExitTwoWithItsLine)
{
    for (const std::vector<std::string>& args : std::vector<std::vector<std::string>>{
             {},
             {"convert"},
             {"import"},
             importArgs({"--bogus"}),
             importArgs({"--source", "mangos"}),
             importArgs({"--quests", "all"}),
             importArgs({"--report", "xml"}),
             importArgs({"--check", "--dry-run"}),
             importArgs({"--check=yes"}),
             importArgs({"--report-file"}),
             importArgs({"--report-file", "--check"}),
             importArgs({"extra"}),
             importArgs({"--sour", "eoserv"}), // an option is named in full
             importArgs({"--", "--check"}),
             {"verify"},
             {"verify", "--server", "x", "--to", "y"},
         }) {
        const Outcome r = runTool(args);
        EXPECT_EQ(r.code, 2) << args.size();
        EXPECT_TRUE(endsWith(r.err, "\nexit 2\n")) << r.err;
        EXPECT_EQ(r.err.rfind("verity-worldtool: ", 0), 0u) << r.err;
    }
}

TEST(WorldCli, OptionsTakeTheirValueEitherWayAndTheLastWins)
{
    // Each gets as far as --from, which is not a folder: the options themselves were taken.
    for (const std::vector<std::string>& args : std::vector<std::vector<std::string>>{
             importArgs({"--source=reoserv"}),
             importArgs({"--work-dir", "-5"}),
             importArgs({"--work-dir", "-"}),
             importArgs({"--work-dir", "-a folder"}),
             importArgs({"--work-dir=--odd"}),
             importArgs({"--work-dir", "", "--accept-loss-file", "", "--report-file", ""}), // empty: not given
             importArgs({"--"}),
             importArgs({"--check", "--check", "--quests", "translate", "--quests", "skip"}),
         }) {
        const Outcome r = runTool(args);
        EXPECT_EQ(r.code, 2);
        EXPECT_NE(r.err.find("--from nowhere-a is not a folder"), std::string::npos) << r.err;
    }
}

TEST(WorldCli, HelpAndVersionPrintAndExitZero)
{
    Outcome r = runTool({"--version"});
    EXPECT_EQ(r.code, 0);
    EXPECT_EQ(r.out, "verity-worldtool 1.3.0\n");
    for (const std::vector<std::string>& args :
         std::vector<std::vector<std::string>>{{"--help"}, {"-h"}, {"import", "--help"}, {"verify", "-h"}}) {
        r = runTool(args);
        EXPECT_EQ(r.code, 0);
        EXPECT_EQ(r.out, world::WorldToolUsage());
        EXPECT_EQ(r.err, "");
    }
}

TEST(WorldCli, VerifyEndsItsOutputWithTheExitLine)
{
    Outcome r = runTool({"verify", "--server", "nowhere-at-all"});
    EXPECT_EQ(r.code, 2);
    EXPECT_EQ(r.out, "exit 2\n");
    EXPECT_NE(r.err.find("--server nowhere-at-all is not a folder"), std::string::npos);

    std::random_device seed;
    const std::filesystem::path empty =
        std::filesystem::temp_directory_path() / ("worldtool-cli-" + std::to_string(seed()));
    std::filesystem::create_directories(empty);
    r = runTool({"verify", "--server", empty.string()});
    std::filesystem::remove_all(empty);
    EXPECT_EQ(r.code, 1); // no server pubs: each is missing
    EXPECT_NE(r.out.find(": missing\n"), std::string::npos) << r.out;
    EXPECT_TRUE(endsWith(r.out, "problem(s) in " + empty.string() + "\nexit 1\n")) << r.out;
}

TEST(WorldCli, AnUnreadableAcceptanceFileIsAUsageError)
{
    std::random_device seed;
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / ("worldtool-accept-" + std::to_string(seed()));
    std::filesystem::create_directories(folder / "from");
    std::filesystem::create_directories(folder / "base" / "config");
    std::filesystem::create_directories(folder / "base" / "pub");
    {
        std::ofstream(folder / "base" / "config" / "server.ini") << "x\n";
    }
    const auto args = [&](const std::string& file) {
        return std::vector<std::string>{"import",
                                        "--source",
                                        "eoserv",
                                        "--from",
                                        (folder / "from").string(),
                                        "--base",
                                        (folder / "base").string(),
                                        "--to",
                                        (folder / "to").string(),
                                        "--accept-loss-file",
                                        file};
    };
    for (const std::string& text : {std::string("{\"format\": 2, \"accept\": []}"),
                                    std::string("{\"format\": 1, \"accept\": [{\"code\": \"defaulted\"}]}"),
                                    std::string("{\"format\": 1, \"tool\": \"verity-dbtool import-eoserv\", "
                                                "\"accept\": []}"),
                                    std::string("{\"format\": 1, \"accept\": [], \"x\": 1}"),
                                    std::string("{\"format\": 1, \"accept\": [{\"code\": \"caf\xe9\"}]}")}) {
        {
            std::ofstream(folder / "accept.json", std::ios::binary) << text;
        }
        const Outcome r = runTool(args((folder / "accept.json").string()));
        EXPECT_EQ(r.code, 2) << text;
        EXPECT_NE(r.err.find("--accept-loss-file "), std::string::npos) << r.err;
    }
    Outcome r = runTool(args((folder / "missing.json").string()));
    EXPECT_EQ(r.code, 2);
    std::vector<std::string> both = args((folder / "accept.json").string());
    both.push_back("--accept-loss");
    r = runTool(both);
    EXPECT_EQ(r.code, 2);
    std::filesystem::remove_all(folder);
}

TEST(WorldAcceptance, AFileAcceptsWhatItListsAndNamesTheRest)
{
    const world::Report report = lossReport();
    const world::Acceptance accept = listed(R"([{"code": "quest_not_carried"}, {"code": "value_clamped",
                                                 "key": "MaxShopBuy"}, {"code": "value_clamped"}])");
    EXPECT_EQ(report.ExitCode(accept), world::kExitLoss);
    EXPECT_EQ(report.Result(accept), "loss");
    const verity::tools::JsonValue envelope = report.Envelope(accept, world::kExitLoss);
    const verity::tools::JsonValue& issues = *envelope.find("issues");
    EXPECT_EQ(issues.items[0].find("accepted_entry")->number, 1); // the first entry that covers it
    EXPECT_EQ(issues.items[1].find("accepted_entry")->number, 0);
    EXPECT_EQ(issues.items[2].find("accepted"), nullptr);
    EXPECT_EQ(issues.items[3].find("accepted"), nullptr); // not a loss
    EXPECT_EQ(envelope.find("accepted_by")->text, "accept.json");
    const verity::tools::JsonValue& uncovered = *envelope.find("uncovered");
    ASSERT_EQ(uncovered.items.size(), 1u);
    EXPECT_EQ(verity::tools::WriteJson(uncovered.items[0], verity::tools::JsonWriting{}),
              R"({"code": "arenas_not_carried"})");
    const std::string human = report.Human(accept, world::kExitLoss);
    EXPECT_NE(human.find("\nnot accepted: 1 loss(es) accept.json does not list:\n  arenas_not_carried: no arenas\n"
                         "exit 3"),
              std::string::npos)
        << human;
}

TEST(WorldAcceptance, EveryLossListedIsAccepted)
{
    const world::Report report = lossReport();
    const world::Acceptance accept = listed(R"([{"code": "quest_not_carried", "file": "data/quests/00001.eqf"},
                                                {"code": "value_clamped", "file": "data/shops.ini"},
                                                {"code": "arenas_not_carried", "file": ""}])");
    EXPECT_EQ(report.ExitCode(accept), world::kExitOk);
    EXPECT_EQ(report.Result(accept), "accepted");
    const verity::tools::JsonValue envelope = report.Envelope(accept, world::kExitOk);
    EXPECT_EQ(envelope.find("uncovered"), nullptr);
    EXPECT_EQ(envelope.members.back().first, "accepted_by");
    // An issue's field it does not name is "" (as verity-dbtool takes it): "file": "" covers arenas_not_carried.
    EXPECT_EQ(envelope.find("issues")->items[2].find("accepted_entry")->number, 2);
    // A field the issue has with another value does not cover it.
    EXPECT_EQ(report.ExitCode(listed(R"([{"code": "arenas_not_carried"}, {"code": "quest_not_carried"},
                                         {"code": "value_clamped", "key": "MaxShopbuy"}])")),
              world::kExitLoss);
}
