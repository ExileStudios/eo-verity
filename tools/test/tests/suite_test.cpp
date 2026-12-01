// verity-test: the summary, the exit code, the preflight and --fresh. The halves run CMake's command mode (cat, echo,
// touch) on files in a scratch folder, on a made-up machine with every tool (machine.h) and a scratch build folder:
// nothing real is configured or built.
#include "Suite.h"

#include "../../doctor/tests/machine.h"
#include "test_folder.h"
#include "verity/tools/Process.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace verity::suite;
using verity::doctor::test::FullMachine;
using verity::doctor::test::Machine;
using verity::tools::test::Folder;

constexpr const char* kCmake = VERITY_CMAKE_COMMAND;

class Suite : public ::testing::Test {
protected:
    Folder folder;
    Machine machine = FullMachine();

    fs::path BuildRoot() const { return folder.path() / "build"; }
    std::string Text(const fs::path& p) const
    {
        const std::u8string u = p.u8string();
        return std::string(u.begin(), u.end());
    }
    // A half that runs `command` (and the half's options) in the repository, its output passed through.
    static Half Command(const std::string& name, std::vector<std::string> command)
    {
        return {name, [command = std::move(command)](const HalfRun& run) {
                    std::vector<std::string> arguments = command;
                    arguments.insert(arguments.end(), run.args.begin(), run.args.end());
                    verity::tools::RunOptions options;
                    options.folder = run.repo;
                    options.out = run.print;
                    return verity::tools::RunProcess(arguments, options);
                }};
    }
    // A half whose output is `printed` (cmake -E cat of a file holding it).
    Half Prints(const std::string& name, const std::string& printed) const
    {
        return Command(name, {kCmake, "-E", "cat", Text(folder.write(name + ".txt", printed))});
    }
    // A half that fails: cat of a file that is not there.
    Half Fails(const std::string& name) const
    {
        return Command(name, {kCmake, "-E", "cat", Text(folder.path() / "absent")});
    }
    // A half that leaves `marker` behind when it runs.
    Half Marks(const std::string& name, const fs::path& marker) const
    {
        return Command(name, {kCmake, "-E", "touch", Text(marker)});
    }
    // The machine sees the scratch build folder as it is on disk.
    void RealBuildFolder() { machine.realFolder = Text(BuildRoot()); }
    fs::path StaleServerCache(const std::string& compilerLine) const
    {
        const fs::path build = BuildRoot() / BuildsOf("server")[0];
        fs::create_directories(build / "CMakeFiles");
        folder.write(fs::relative(build / "CMakeCache.txt", folder.path()).generic_string(),
                     "CMAKE_BUILD_TYPE:STRING=Debug\n" + compilerLine + "\n");
        return build;
    }
    std::pair<int, std::string> Run(const std::vector<Half>& halves, const std::vector<std::string>& args = {}) const
    {
        std::string out;
        const int code = RunSuite(ParseOptions(args, halves), halves, machine, folder.path(), BuildRoot(),
                                  [&](std::string_view text) { out.append(text); });
        return {code, out};
    }
};

bool Has(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

bool EndsWith(const std::string& text, const std::string& tail)
{
    return text.size() >= tail.size() && text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
}

TEST_F(Suite, AMissingCompilerStopsTheRunBeforeAnyHalfConfigures)
{
    const fs::path marker = folder.path() / "ran";
    const std::vector<Half> halves{Marks("server", marker), Marks("client", marker)};
    machine = FullMachine({verity::doctor::test::ServerCompiler()});
    auto [code, text] = Run(halves);
    EXPECT_EQ(code, 1) << text;
    EXPECT_FALSE(fs::exists(marker)) << "a half ran";
    EXPECT_TRUE(Has(text, "test: MISS "));
    EXPECT_TRUE(Has(text, std::string(verity::doctor::test::ServerCompiler()) + " not on PATH"));
    EXPECT_TRUE(Has(text, "how: "));
    EXPECT_TRUE(Has(text, "stopped before configuring anything"));
    EXPECT_TRUE(Has(text, "=== test: FAILED (nothing was run)"));
    if (verity::doctor::test::kWindows) {
        EXPECT_TRUE(Has(text, "LLVM 23.1.5"));
        EXPECT_TRUE(Has(text, "PowerShell: $env:PATH = \"/tools/llvm/bin;$env:PATH\""));
    }
    // The client half alone does not need the server's compiler.
    std::tie(code, text) = Run(halves, {"--only", "client"});
    EXPECT_EQ(code, 0) << text;
}

TEST_F(Suite, ACacheWhoseCompilerDoesNotResolveStopsTheRunUntilFresh)
{
    const fs::path marker = folder.path() / "ran";
    const std::vector<Half> halves{Marks("server", marker), Prints("client", "client ran\n")};
    RealBuildFolder();
    const fs::path build = StaleServerCache("CMAKE_C_COMPILER:STRING=clang-cl");
    auto [code, text] = Run(halves);
    EXPECT_EQ(code, 1) << text;
    EXPECT_FALSE(fs::exists(marker)) << "the server half ran on the broken cache";
    EXPECT_TRUE(Has(text, "names CMAKE_C_COMPILER = clang-cl: a bare name"));
    EXPECT_TRUE(Has(text, "--fresh"));
    EXPECT_TRUE(fs::exists(build / "CMakeCache.txt")) << "the cache was touched without --fresh";
    std::tie(code, text) = Run(halves, {"--fresh"});
    EXPECT_EQ(code, 0) << text;
    EXPECT_TRUE(Has(text, "--fresh: removing"));
    EXPECT_FALSE(fs::exists(build / "CMakeCache.txt"));
    EXPECT_FALSE(fs::exists(build / "CMakeFiles"));
    EXPECT_TRUE(fs::exists(marker));
}

TEST_F(Suite, ACacheWhoseCompilerFileIsGoneIsStaleAndAPresentOneIsNot)
{
    const std::vector<Half> halves{Prints("server", "server ran\n")};
    RealBuildFolder();
    StaleServerCache("CMAKE_CXX_COMPILER:FILEPATH=/gone/llvm/bin/clang-cl.exe");
    auto [code, text] = Run(halves, {"--only", "server"});
    EXPECT_EQ(code, 1) << text;
    EXPECT_TRUE(Has(text, "names CMAKE_CXX_COMPILER = /gone/llvm/bin/clang-cl.exe: that file is gone"));
    const fs::path present = folder.write("clang-cl.exe", "");
    fs::remove_all(BuildRoot());
    StaleServerCache("CMAKE_CXX_COMPILER:FILEPATH=" + Text(present));
    machine.files[verity::doctor::test::Key(Text(present))] = "";
    std::tie(code, text) = Run(halves, {"--only", "server"});
    EXPECT_EQ(code, 0) << text;
    EXPECT_TRUE(Has(text, "server ran"));
}

TEST_F(Suite, SkipsAndTimesAreSummedUp)
{
    auto [code, text] =
        Run({Prints("server", "SKIPPED: ledger: needs the archive\r\nmore\n"), Prints("client", "fine\n")});
    EXPECT_EQ(code, 0) << text;
    EXPECT_TRUE(Has(text, "=== test: server\n"));
    EXPECT_TRUE(Has(text, "  server: ok in "));
    EXPECT_TRUE(Has(text, "\n    SKIPPED: ledger: needs the archive\n"));
    EXPECT_TRUE(Has(text, "  client: ok in "));
    EXPECT_TRUE(EndsWith(text, "=== test: passed\n")) << text;
}

TEST_F(Suite, AFailingHalfFailsTheRunAndTheOtherStillRuns)
{
    auto [code, text] = Run({Fails("server"), Prints("client", "client ran\n")});
    EXPECT_EQ(code, 1);
    EXPECT_TRUE(Has(text, "  server: FAILED"));
    EXPECT_TRUE(Has(text, "client ran"));
    EXPECT_TRUE(EndsWith(text, "=== test: FAILED\n")) << text;
}

TEST_F(Suite, AHalfThatThrowsFails)
{
    const Half throws{"server", [](const HalfRun&) -> int { throw std::runtime_error("node not found on PATH"); }};
    auto [code, text] = Run({throws, Prints("client", "client ran\n")});
    EXPECT_EQ(code, 1);
    EXPECT_TRUE(Has(text, "test: server: node not found on PATH\n")) << text;
    EXPECT_TRUE(Has(text, "  server: FAILED"));
    EXPECT_TRUE(Has(text, "client ran"));
}

TEST_F(Suite, OnlyAndItsOptions)
{
    const Half client = Command("client", {kCmake, "-E", "echo", "args"});
    auto [code, text] = Run({Fails("server"), client}, {"--only", "client", "--", "--web"});
    EXPECT_EQ(code, 0) << text;
    EXPECT_TRUE(Has(text, " --web"));
    EXPECT_FALSE(Has(text, "server:"));
}

TEST_F(Suite, TheCommandLine)
{
    const std::vector<Half> halves{Prints("server", ""), Prints("client", "")};
    EXPECT_THROW((void)ParseOptions({"--web"}, halves), std::invalid_argument); // options for a half need --only
    EXPECT_THROW((void)ParseOptions({"--only", "both"}, halves), std::invalid_argument);
    EXPECT_THROW((void)ParseOptions({"--only"}, halves), std::invalid_argument);
    EXPECT_THROW((void)ParseOptions({"--bogus"}, halves), std::invalid_argument);
    const Options o = ParseOptions({"--fresh", "--only=server", "--", "-x", "y"}, halves);
    EXPECT_TRUE(o.fresh);
    EXPECT_EQ(o.only, "server");
    EXPECT_EQ(o.extra, (std::vector<std::string>{"-x", "y"}));
    EXPECT_TRUE(ParseOptions({"-h"}, halves).help);
    const std::vector<Half> real = Halves();
    ASSERT_EQ(real.size(), 2U);
    EXPECT_EQ(real[0].name, "server");
    EXPECT_EQ(real[1].name, "client");
}

} // namespace
