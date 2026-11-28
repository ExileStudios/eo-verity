// verity-test: the summary and the exit code. The halves run CMake's command mode (cat, echo) on files in a scratch
// folder: nothing real is configured or built.
#include "Suite.h"

#include "test_folder.h"
#include "verity/tools/Process.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace verity::suite;
using verity::tools::test::Folder;

const std::string kCmake = VERITY_CMAKE_COMMAND;

class Suite : public ::testing::Test {
protected:
    Folder folder;

    std::string Text(const fs::path& p) const
    {
        const std::u8string u = p.u8string();
        return std::string(u.begin(), u.end());
    }
    // A half that runs `command` (and the half's options) in the repository, its output passed through.
    static Half Command(const std::string& name, std::vector<std::string> command)
    {
        return {name, [command](const HalfRun& run) {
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
    std::pair<int, std::string> Run(const std::vector<Half>& halves, const std::vector<std::string>& args = {}) const
    {
        std::string out;
        const int code = RunSuite(ParseOptions(args, halves), halves, folder.path(),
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
    EXPECT_THROW((void)ParseOptions({"--fresh"}, halves), std::invalid_argument);
    const Options o = ParseOptions({"--only=server", "--", "-x", "y"}, halves);
    EXPECT_EQ(o.only, "server");
    EXPECT_EQ(o.extra, (std::vector<std::string>{"-x", "y"}));
    EXPECT_TRUE(ParseOptions({"-h"}, halves).help);
    const std::vector<Half> real = Halves();
    ASSERT_EQ(real.size(), 2U);
    EXPECT_EQ(real[0].name, "server");
    EXPECT_EQ(real[1].name, "client");
}

} // namespace
