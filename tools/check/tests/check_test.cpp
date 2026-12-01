#include "Check.h"

#include "test_folder.h"

#include <gtest/gtest.h>

#include "verity/tools/Json.h"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace verity::check;
using verity::tools::Environment;
using verity::tools::test::Folder;
using Args = std::vector<std::string>;

// The ledger step without the archive: skipped by name when none is named, a stop when one is named but missing.
TEST(CheckLedger, NoneNamedSkips)
{
    EXPECT_EQ(LedgerArchive(""), std::nullopt);
}

TEST(CheckLedger, ANamedFolderWithoutSrcStops)
{
    const Folder empty;
    try {
        (void)LedgerArchive(empty.path().string());
        FAIL() << "no stop";
    } catch (const std::runtime_error& e) {
        EXPECT_NE(std::string(e.what()).find("archive GameServer folder not found"), std::string::npos);
    }
}

TEST(CheckLedger, AFolderWithSrcIsUsed)
{
    const Folder f;
    f.write("src/Packets.cpp", "");
    EXPECT_EQ(LedgerArchive(f.path().string()), f.path());
}

TEST(CheckLedger, TheSkipLineNamesWhatItNeeds)
{
    EXPECT_STREQ(kLedgerNeeds, "needs the 0.0.28 GameServer source (--archive, VERITY_ARCHIVE or VERITY_GAME_DATA)");
}

TEST(CheckOptions, TheArchiveComesFromTheEnvironmentUnlessNamed)
{
    const std::filesystem::path repo = "/r/repo";
    Environment env;
    EXPECT_EQ(ParseOptions({}, env, repo).archive, "");
    env["VERITY_GAME_DATA"] = "/data";
    EXPECT_EQ(std::filesystem::path(ParseOptions({}, env, repo).archive),
              std::filesystem::path("/data") / "GameServer");
    env["VERITY_ARCHIVE"] = "/archive";
    EXPECT_EQ(ParseOptions({}, env, repo).archive, "/archive");
    EXPECT_EQ(ParseOptions({"--archive", "/x"}, env, repo).archive, "/x");
    EXPECT_EQ(ParseOptions({"--archive=/y"}, env, repo).archive, "/y");
    EXPECT_EQ(ParseOptions({}, env, repo).oracle, std::filesystem::path("/r/oracle-out"));
}

TEST(CheckOptions, FlagsListsAndWhatDoesNotGoTogether)
{
    const Options o = ParseOptions({"--quick", "--tidy", "--no-fuzz", "--presets", "a,b", "--root", "srv", "--replays",
                                    "r1,r2", "--archive", "/a"},
                                   {}, "/repo");
    EXPECT_TRUE(o.quick && o.tidy && !o.fuzz && !o.sanitizers);
    EXPECT_EQ(o.presets, (Args{"a", "b"}));
    EXPECT_EQ(o.replays, (Args{"r1", "r2"}));
    EXPECT_EQ(o.root, std::filesystem::path("srv"));
    EXPECT_THROW((void)ParseOptions({"--bogus"}, {}, "/repo"), std::invalid_argument);
    EXPECT_THROW((void)ParseOptions({"--archive"}, {}, "/repo"), std::invalid_argument);
    EXPECT_THROW((void)ParseOptions({"--quick=yes"}, {}, "/repo"), std::invalid_argument);
    EXPECT_THROW((void)ParseOptions({"--replays", "r"}, {}, "/repo"), std::runtime_error);
    EXPECT_THROW((void)ParseOptions({"--replays", "r", "--root", "s"}, {}, "/repo"), std::runtime_error);
    EXPECT_TRUE(ParseOptions({"--help"}, {}, "/repo").help);
}

TEST(CheckOptions, ThePresetsOfEachChoice)
{
    Options o;
#ifdef _WIN32
    EXPECT_EQ(PresetsOf(o), (Args{"windows-clang", "windows-clang-release", "windows-msvc", "windows-msvc-release",
                                  "windows-mingw-gcc", "windows-mingw-gcc-release"}));
    o.quick = true;
    o.sanitizers = true;
    EXPECT_EQ(PresetsOf(o),
              (Args{"windows-clang", "windows-clang-release", "windows-clang-asan", "windows-clang-ubsan"}));
#elif defined(__APPLE__)
    EXPECT_EQ(PresetsOf(o), (Args{"macos-clang", "macos-clang-release"}));
#else
    EXPECT_EQ(PresetsOf(o), (Args{"linux-clang", "linux-clang-release", "linux-gcc", "linux-gcc-release"}));
#endif
    o.presets = {"only"};
    o.sanitizers = false;
    EXPECT_EQ(PresetsOf(o), (Args{"only"}));
}

TEST(CheckFormat, NewCodeIsEverythingButTheOriginalsAndTheGoldenFiles)
{
    const Folder f;
    for (const char* name : {"compat/a.cpp", "server/src/game/Packets.cpp", "server/src/net/b.h", "server/c.txt",
                             "tests/server/golden/g.cpp", "tests/server/d.cc", "tools/lib/e.hpp",
                             "server/src/third_party/t.c", "client/x.cpp", "client/tools/fontgen/y.cpp",
                             "client/tools/assets/Assets.cpp", "client/tools/assets/tests/assets_test.cpp"}) {
        f.write(name, "");
    }
    std::vector<std::string> found;
    for (const auto& p : NewCodeFiles(f.path())) {
        found.push_back(p.lexically_relative(f.path()).generic_string());
    }
    // the asset tools are new code the server presets build (the root CMakeLists.txt); the rest of client/ is the
    // client's own tree, checked by verity-clientdev
    EXPECT_EQ(found, (Args{"client/tools/assets/Assets.cpp", "client/tools/assets/tests/assets_test.cpp",
                           "compat/a.cpp", "server/src/net/b.h", "tests/server/d.cc", "tools/lib/e.hpp"}));
}

// --tidy takes the sources the compile database compiles (by absolute path, or relative to its directory) and names
// the others; headers are never given to clang-tidy.
TEST(CheckTidy, OnlyTheCompiledSourcesAreTidiedAndTheOthersAreNamed)
{
    const Folder f;
    const std::filesystem::path& root = f.path();
    const auto json = [](const std::filesystem::path& p) {
        const std::u8string text = p.generic_u8string();
        return verity::tools::JsonString(std::string(text.begin(), text.end()));
    };
    const std::string database =
        "[{\"directory\": " + json(root / "build") + ", \"file\": " + json(root / "compat" / "a.cpp") +
        ", \"command\": \"cc\"}, {\"directory\": " + json(root) + ", \"file\": \"tools/b.cc\", \"command\": \"cc\"}]";
    const std::vector<std::filesystem::path> files = {root / "compat" / "a.cpp", root / "compat" / "a.h",
                                                      root / "tests" / "client" / "c.cpp", root / "tools" / "b.cc"};
    const TidySources sources = SplitTidySources(files, database);
    EXPECT_EQ(sources.tidied, (std::vector<std::filesystem::path>{root / "compat" / "a.cpp", root / "tools" / "b.cc"}));
    EXPECT_EQ(sources.skipped, (std::vector<std::filesystem::path>{root / "tests" / "client" / "c.cpp"}));
    EXPECT_THROW((void)SplitTidySources(files, "{}"), std::runtime_error);
}

} // namespace
