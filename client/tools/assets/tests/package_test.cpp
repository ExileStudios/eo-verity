// verity-assets as the tools package lays it out (the program, startup-assets.json and the drawn faces in fonts/ side
// by side), run on stand-in data; and its command line. The packages' own checks are verity-release's
// (tools/release/tests).
#include "Fixtures.h"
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
}

TEST(CommandLineTest, UsageErrorsAreExit2AndFailuresExit1)
{
    Folder root;
    const fs::path program = Package(root);
    for (const std::vector<std::string>& wrong :
         std::vector<std::vector<std::string>>{{"--frm", "x"},
                                               {"--server", "127.0.0.1:9000", "--site-server", "a.org:443"},
                                               {"--fonts-only=1"},
                                               {"--out"},
                                               {"stray"}}) {
        EXPECT_EQ(RunTool(program, wrong).code, 2) << wrong.front();
    }
    const tools::ProcessOutput site = RunTool(program, {"--site-server", "eo.example.org:8078", "--from", "x"});
    EXPECT_EQ(site.code, 1);
    EXPECT_NE(site.output.find("verity-assets: --site-server: the port must be 1-65535 and not 8078"),
              std::string::npos)
        << site.output;
    EXPECT_EQ(RunTool(program, {"--from", Shown(root.path() / "nowhere"), "--out", Shown(root.path() / "o")}).code, 1);
    const tools::ProcessOutput help = RunTool(program, {"--help"});
    EXPECT_EQ(help.code, 0);
    EXPECT_NE(help.output.find("verity-assets " VERITY_VERSION_TEXT), std::string::npos) << help.output;
}

} // namespace
} // namespace verity::tools::assets
