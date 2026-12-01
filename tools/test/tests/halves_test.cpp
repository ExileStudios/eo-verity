// verity-test's halves: the server's skip lines and exclusions, the client's skip lines and its temporary folder,
// and both halves' options. Nothing is built or run.
#include "ClientHalf.h"
#include "ServerHalf.h"

#include "test_folder.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <regex>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace verity::suite;
using Lines = std::vector<std::string>;

// Two tests interleaved as ctest -V -j prints them: 3 skips with a reason, 7 passes.
constexpr const char* kCtest = "3: [ RUN      ] FaultTranslator.Translates\n"
                               "7: [ RUN      ] Database.Opens/mysql\n"
                               "3: C:\\src\\seh_test.cpp(45): Skipped\n"
                               "7: C:\\src\\database_test.cpp(90): Skipped\r\n"
                               "3: ASan owns hardware faults in this build\n"
                               "7: VERITY_TEST_MYSQL=host:port is not set\n"
                               "7:\n"
                               "3: [  SKIPPED ] FaultTranslator.Translates (0 ms)\n"
                               "7: [  SKIPPED ] Database.Opens/mysql (0 ms)\n"
                               "5: [ RUN      ] Settings.Loads\n"
                               "5: [       OK ] Settings.Loads (1 ms)\n";

TEST(ServerHalf, EachSkipNamesWhatItNeeds)
{
    EXPECT_EQ(
        server::SkippedLines(kCtest),
        (Lines{"SKIPPED: FaultTranslator.Translates: needs another build (ASan owns hardware faults in this build)",
               "SKIPPED: Database.Opens/mysql: needs VERITY_TEST_MYSQL=host:port"}));
}

TEST(ServerHalf, APassIsNotASkip)
{
    EXPECT_EQ(server::SkippedLines("5: [ RUN      ] A.B\n5: [       OK ] A.B (1 ms)\n"), Lines{});
}

TEST(ServerHalf, ASkipWithoutAReasonSaysSo)
{
    EXPECT_EQ(server::SkippedLines("1: [ RUN      ] A.B\r1: x.cpp(3): Skipped  \r1: [  SKIPPED ] A.B (0 ms)\r"),
              (Lines{"SKIPPED: A.B: needs another build (no reason given)"}));
}

TEST(ServerHalf, SkipsThatNeedTheSameInputAreOneLine)
{
    EXPECT_EQ(server::Grouped({"SKIPPED: A.x/mysql: needs VERITY_TEST_MYSQL=host:port",
                               "SKIPPED: A.y/mysql: needs VERITY_TEST_MYSQL=host:port",
                               "SKIPPED: B.z: needs another build (MSVC only)"}),
              (Lines{"SKIPPED: 2 tests (first: A.x/mysql): needs VERITY_TEST_MYSQL=host:port",
                     "SKIPPED: B.z: needs another build (MSVC only)"}));
}

TEST(ServerHalf, AReasonThatSaysNeedsIsKept)
{
    EXPECT_EQ(server::Needs("needs the oracle captures"), "needs the oracle captures");
    EXPECT_EQ(server::Needs("  VERITY_ASSETS is not set "), "needs VERITY_ASSETS");
    EXPECT_EQ(server::Needs(" "), "needs another build (no reason given)");
}

TEST(ServerHalf, TheSocketAndProcessSuitesAreLeftOut)
{
    EXPECT_EQ(server::ExcludedRegex(), "^(Listeners|Proxies|SocketFixture|ConsoleDeathTest)\\.");
    const std::regex regex(server::ExcludedRegex());
    for (const char* suite : {"Listeners", "Proxies", "SocketFixture", "ConsoleDeathTest"}) {
        EXPECT_TRUE(std::regex_search(std::string(suite) + ".Something", regex)) << suite;
    }
    EXPECT_FALSE(std::regex_search("ProxyProtocol.Parses", regex));
    EXPECT_FALSE(std::regex_search("WorldInit.Works", regex));
}

TEST(ServerHalf, TheOptions)
{
    const server::ServerOptions defaults = server::ParseServerOptions({});
    EXPECT_FALSE(defaults.preset.empty());
    EXPECT_EQ(defaults.jobs, 4);
    EXPECT_FALSE(defaults.list);
    const server::ServerOptions o = server::ParseServerOptions({"--preset", "linux-gcc", "--jobs=8", "--list"});
    EXPECT_EQ(o.preset, "linux-gcc");
    EXPECT_EQ(o.jobs, 8);
    EXPECT_TRUE(o.list);
    EXPECT_THROW((void)server::ParseServerOptions({"--jobs", "x"}), std::invalid_argument);
    EXPECT_THROW((void)server::ParseServerOptions({"--jobs", "0"}), std::invalid_argument);
    EXPECT_THROW((void)server::ParseServerOptions({"--preset"}), std::invalid_argument);
    EXPECT_THROW((void)server::ParseServerOptions({"--web"}), std::invalid_argument);
}

TEST(ServerHalf, ListPrintsWhatWouldRun)
{
    verity::tools::test::Folder folder;
    std::string out;
    const HalfRun run{{"--list", "--preset", "p"}, folder.path(), [&](std::string_view text) { out.append(text); }};
    EXPECT_EQ(server::RunServerHalf(run), 0);
    EXPECT_EQ(out, "build: cmake --preset p; cmake --build --preset p\n"
                   "ctest --preset p -E '^(Listeners|Proxies|SocketFixture|ConsoleDeathTest)\\.'\n");
}

TEST(ClientHalf, VerboseAndDoctestSkipsReachTheSummary)
{
    const Lines found = client::SkipsIn(
        {"+ C:/b/tests/release_tests.exe -v", "test_a (test_release.T.test_a) ... ok",
         "test_b (test_release.T.test_b) ... skipped 'no packages in out/release'", "test_c (test_release.T.test_c)",
         "The description ... skipped 'needs Docker'", "+ C:/b/tests/client_tests.exe",
         "[doctest] test cases:   71 |   71 passed | 0 failed | 1 skipped", "+ C:/b/tests/client_game_tests.exe",
         "[doctest] test cases:   29 |   29 passed | 0 failed | 0 skipped"});
    ASSERT_EQ(found.size(), 3U);
    EXPECT_EQ(found[0], "SKIPPED: test_release.T.test_b: no packages in out/release");
    EXPECT_EQ(found[1], "SKIPPED: test_release.T.test_c: needs Docker");
    EXPECT_EQ(found[2], "SKIPPED: 1 case(s) in client_tests: each needs an input from outside the repository, such as "
                        "VERITY_ASSETS (a folder with your own 0.0.28 data)");
}

TEST(ClientHalf, ASkipWithNoNameIsAnUnnamedTest)
{
    EXPECT_EQ(client::SkipsIn({"", "plain ... skipped 'why (it is) so'"}),
              (Lines{"SKIPPED: an unnamed test: why (it is) so"}));
}

TEST(ClientHalf, ThePrivateFolderIsRemovedAndItsLeftoversNamed)
{
    verity::tools::test::Folder repo;
    const fs::path folder = client::PrivateTemp(repo.path());
    EXPECT_EQ(folder.parent_path(), repo.path() / "out");
    EXPECT_EQ(folder.filename().string().rfind("verity-test-quick-", 0), 0U);
    repo.write("out/" + folder.filename().string() + "/leaked.txt", "x");
    fs::create_directory(folder / "leaked-dir");
    std::string out;
    const Lines left = client::RemoveTemp(folder, [&](std::string_view text) { out.append(text); });
    EXPECT_EQ(left, (Lines{"leaked-dir", "leaked.txt"}));
    EXPECT_EQ(out, "client: the tests left 2 entries in their temporary folder (removed): leaked-dir, leaked.txt\n");
    EXPECT_FALSE(fs::exists(folder));
}

TEST(ClientHalf, ManyLeftoversAreCut)
{
    verity::tools::test::Folder repo;
    const fs::path folder = client::PrivateTemp(repo.path());
    for (char c = 'a'; c <= 'l'; ++c) {
        repo.write("out/" + folder.filename().string() + "/" + c, "");
    }
    std::string out;
    EXPECT_EQ(client::RemoveTemp(folder, [&](std::string_view text) { out.append(text); }).size(), 12U);
    EXPECT_EQ(out, "client: the tests left 12 entries in their temporary folder (removed): a, b, c, d, e, f, g, h, i, "
                   "j ...\n");
}

TEST(ClientHalf, ACleanRunSaysNothing)
{
    verity::tools::test::Folder repo;
    const fs::path folder = client::PrivateTemp(repo.path());
    std::string out;
    EXPECT_EQ(client::RemoveTemp(folder, [&](std::string_view text) { out.append(text); }), Lines{});
    EXPECT_EQ(out, "");
    EXPECT_FALSE(fs::exists(folder));
}

TEST(ClientHalf, TheOptions)
{
    const client::ClientOptions o = client::ParseClientOptions({"--web", "--no-native"});
    EXPECT_TRUE(o.web);
    EXPECT_TRUE(o.noNative);
    EXPECT_FALSE(client::ParseClientOptions({}).web);
    EXPECT_THROW((void)client::ParseClientOptions({"--list"}), std::invalid_argument);
}

} // namespace
