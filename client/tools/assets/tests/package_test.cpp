// verity-assets as the tools package lays it out (the program, startup-assets.json and the drawn faces in fonts/ side
// by side), run on stand-in data for 0.3.29K; and its command line. The packages' own checks are verity-release's
// (tools/release/tests).
#include "Fixtures.h"
#include "Skin.h"
#include "SoundFont.h"

#include "verity/tools/Process.h"

#include <gtest/gtest.h>

namespace fs = std::filesystem;

namespace verity::tools::assets {
namespace {

using test::Dib;
using test::Folder;

// The program run from the package's folder, as an operator runs it (so no repository's client/tools/ is found).
tools::ProcessOutput RunTool(const fs::path& program, const std::vector<std::string>& args)
{
    std::vector<std::string> command = {Shown(program)};
    command.insert(command.end(), args.begin(), args.end());
    tools::RunOptions options;
    options.folder = program.parent_path();
    return tools::CaptureProcess(command, options);
}

// The package: the program with the files the release puts beside it.
fs::path Package(const Folder& root)
{
    const fs::path package = root.path() / "eo-verity-tools";
    fs::create_directories(package / "fonts");
    const fs::path program = package / fs::path(VERITY_ASSETS_PROGRAM).filename();
    fs::copy_file(VERITY_ASSETS_PROGRAM, program);
    fs::copy_file(fs::path(VERITY_SOURCE_DIR) / "client/tools/startup-assets.json", package / "startup-assets.json");
    WriteBytes(package / "fonts" / "Arial-7.eofont", "EOFN arial 7");
    return program;
}

void StandInData(const Folder& root)
{
    for (const char* folder : {"gfx", "sfx", "mfx", "jbox", "data", "pub", "maps", "help", "screen", "config"}) {
        fs::create_directories(root.path() / "data-0.0.28" / folder);
    }
    root.write("data-0.0.28/gfx/gfx002.egf", test::Library(test::BitmapTree({{101, Dib(1, 1, 1)}})));
    root.write("data-0.0.28/mfx/mfx001.mid", "MThd");
    root.write("data-0.0.28/config/setup.ini", "Host=eo.example.org\nPort=443\n");
}

// A music bank the step keeps (no download in a test): a stand-in bank and licence in `out`, with the record of the
// stand-in data's music they would have been cut for.
void KeptBank(const Folder& root, const fs::path& out)
{
    fs::create_directories(out / "verity" / "music");
    WriteBytes(out / "verity/music/GeneralUser-GS.sf2", "bank");
    WriteBytes(out / "verity/music/LICENSE-GeneralUser-GS.txt", "licence");
    BankStep step;
    step.assets = root.path() / "data-0.0.28";
    step.out = out / "verity" / "music";
    RecordBank(step);
}

TEST(ToolsPackageTest, Version0329kRunsFromThePackage)
{
    Folder root;
    const fs::path program = Package(root);
    StandInData(root);
    root.write("data-0.0.28/gfx/gfx001.egf", test::Library(test::BitmapTree({{101, Dib(2, 2, 3)}})));
    const std::string added = Dib(1, 1, 9);
    root.write("Endless03X-K/gfx-update/002-00170.bmp", test::Bmp(added));
    root.write("Endless03X-K/gfx/gfx026.egf", test::Library(test::BitmapTree({{101, Dib(1, 1, 2)}})));
    root.write("Endless03X-K/data/dat013.edf", "captcha");
    root.write("Endless03X-K/Endless.exe", "MZ never run");
    root.write("Endless03X-K/gfx/EgfUpdater.EXE", "MZ never run");
    // The music bank is made once per data set; a current one is kept.
    const fs::path out = root.path() / "assets-0.3.29k";
    KeptBank(root, out);
    const tools::ProcessOutput done =
        RunTool(program, {"--version", "0.3.29k", "--from", Shown(root.path() / "data-0.0.28"), "--update",
                          Shown(root.path() / "Endless03X-K"), "--out", Shown(out)});
    ASSERT_EQ(done.code, 0) << done.output;
    EXPECT_NE(done.output.find("update: 2 files copied, 1 bitmaps written into the libraries"), std::string::npos)
        << done.output;
    EXPECT_NE(done.output.find("fonts: 1 faces copied"), std::string::npos) << done.output;
    EXPECT_TRUE(root.has("assets-0.3.29k/gfx/gfx026.egf"));
    EXPECT_TRUE(root.has("assets-0.3.29k/data/dat013.edf"));
    EXPECT_FALSE(root.has("assets-0.3.29k/Endless.exe"));
    EXPECT_FALSE(root.has("assets-0.3.29k/gfx/EgfUpdater.EXE"));
    const auto bitmaps = test::Bitmaps(root.read("assets-0.3.29k/gfx/gfx002.egf"));
    EXPECT_EQ(bitmaps.at(170), added);
    EXPECT_EQ(bitmaps.at(101), Dib(1, 1, 1));
    EXPECT_EQ(root.read("assets-0.3.29k/verity/fonts/Arial-7.eofont"), "EOFN arial 7");
    EXPECT_TRUE(root.has("assets-0.3.29k/verity/manifest.json"));
    EXPECT_FALSE(root.has("assets-0.3.29k/verity/startup")); // no 0.3.29K start-up list beside the program
    // Synchro, made from the updated libraries (Skin.h)
    EXPECT_NE(done.output.find("themes: Synchro (Original, Modern, Mono), 9 bitmaps drawn"), std::string::npos)
        << done.output;
    EXPECT_EQ(root.read("assets-0.3.29k/gfx/themes/synchro002.egf"),
              SynchroLibrary(root.read("assets-0.3.29k/gfx/gfx002.egf"), 2));
    for (const char* file : {"synchro000.ini", "synchromodern000.ini", "synchromodern002.egf", "synchromono000.ini",
                             "synchromono001.egf"}) {
        EXPECT_TRUE(root.has(std::string("assets-0.3.29k/gfx/themes/") + file)) << file;
    }
}

TEST(ToolsPackageTest, The0028StepWithASiteServer)
{
    Folder root;
    const fs::path program = Package(root);
    StandInData(root);
    const fs::path out = root.path() / "site" / "assets";
    KeptBank(root, out);
    const tools::ProcessOutput done = RunTool(program, {"--from", Shown(root.path() / "data-0.0.28"), "--out",
                                                        Shown(out), "--site-server=play.example.org:8079"});
    ASSERT_EQ(done.code, 0) << done.output;
    EXPECT_EQ(root.read("site/assets/config/setup.ini"), "Host=play.example.org\nPort=8079\n");
    EXPECT_TRUE(root.has("site/assets/verity/startup/menu.pack"));
    EXPECT_NE(done.output.find("\nexit 0"), std::string::npos);
}

TEST(CommandLineTest, UsageErrorsAreExit2AndFailuresExit1)
{
    Folder root;
    const fs::path program = Package(root);
    for (const std::vector<std::string>& wrong :
         std::vector<std::vector<std::string>>{{"--frm", "x"},
                                               {"--version", "0.2"},
                                               {"--server", "127.0.0.1:9000", "--site-server", "a.org:443"},
                                               {"--fonts-only=1"},
                                               {"--out"},
                                               {"stray"}}) {
        EXPECT_EQ(RunTool(program, wrong).code, 2) << wrong.front();
    }
    const tools::ProcessOutput site =
        RunTool(program, {"--site-server", "game2.endless-online.com:8078", "--from", "x"});
    EXPECT_EQ(site.code, 1);
    EXPECT_NE(site.output.find("verity-assets: --site-server: game2.endless-online.com is an official Endless Online "
                               "server; name your own server"),
              std::string::npos)
        << site.output;
    EXPECT_EQ(RunTool(program, {"--version", "0.0.28", "--update", "x", "--from", "y"}).code, 1);
    EXPECT_EQ(RunTool(program, {"--from", Shown(root.path() / "nowhere"), "--out", Shown(root.path() / "o")}).code, 1);
    const tools::ProcessOutput help = RunTool(program, {"--help"});
    EXPECT_EQ(help.code, 0);
    EXPECT_NE(help.output.find("verity-assets " VERITY_VERSION_TEXT), std::string::npos) << help.output;
}

} // namespace
} // namespace verity::tools::assets
