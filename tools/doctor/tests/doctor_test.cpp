// verity-doctor: what it reports and its exit code, on a made-up machine (machine.h: nothing real is probed).
#include "Doctor.h"

#include "machine.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace verity::doctor;
using test::FullMachine;
using test::Key;
using test::kWindows;
using test::Machine;
using Args = std::vector<std::string>;

bool Has(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

TEST(Doctor, EverythingPresentPasses)
{
    const Report r = Diagnose({}, FullMachine());
    EXPECT_EQ(r.code, 0) << r.text;
    EXPECT_TRUE(Has(r.text, "every required tool is present"));
    EXPECT_FALSE(Has(r.text, "MISS"));
}

TEST(Doctor, AMissingToolFailsAndSaysHowToGetIt)
{
    const Report r = Diagnose({}, FullMachine({"ninja"}));
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "MISS Ninja: ninja not on PATH")) << r.text;
    EXPECT_TRUE(Has(r.text, "how: "));
}

TEST(Doctor, AnOldVersionFails)
{
    Machine m = FullMachine();
    m.programs["cmake"] = "cmake version 3.20.1";
    const Report r = Diagnose({}, m);
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "3.20.1"));
    EXPECT_TRUE(Has(r.text, "needs at least 3.28"));
}

TEST(Doctor, TheEmscriptenVersionMustBeExact)
{
    Machine m = FullMachine();
    m.files[Key(test::Joined({"/tools/emsdk", "upstream", "emscripten", "emscripten-version.txt"}))] = "\"7.0.2\"";
    const Report r = Diagnose({"--for", "client-web"}, m);
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "needs 7.0.1"));
}

TEST(Doctor, APartNotChosenDoesNotCount)
{
    Machine m = FullMachine();
    m.environment["VCPKG_ROOT"] = "";
    const Report r = Diagnose({"--for", "e2e"}, m);
    EXPECT_EQ(r.code, 0) << r.text;
    EXPECT_FALSE(Has(r.text, "VCPKG_ROOT"));
}

TEST(Doctor, TheDefaultIsWhatTheSuiteNeeds)
{
    Machine m = FullMachine({"docker"});
    m.environment["VERITY_BROWSER"] = "";
    m.files.erase(Key(test::Joined({m.repoPath, "tests", "e2e", "node_modules", "playwright-core"})));
    Report r = Diagnose({}, m);
    EXPECT_EQ(r.code, 0) << r.text;
    EXPECT_FALSE(Has(r.text, "Chrome or Edge"));
    EXPECT_FALSE(Has(r.text, "tests/e2e packages"));
    r = Diagnose({"--for", "all"}, m);
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "MISS tests/e2e packages"));
}

TEST(Doctor, DockerIsOptional)
{
    const Report r = Diagnose({"--for", "release"}, FullMachine({"docker"}));
    EXPECT_EQ(r.code, 0) << r.text;
    EXPECT_TRUE(Has(r.text, "opt  Docker"));
}

TEST(Doctor, OutsideInputsAreListedAndNeverFailTheRun)
{
    const Report r = Diagnose({"--for", "e2e"}, FullMachine());
    EXPECT_EQ(r.code, 0);
    for (const Input& input : Inputs()) {
        EXPECT_TRUE(Has(r.text, std::string(input.name) + ": not set"));
        EXPECT_TRUE(Has(r.text, input.without));
    }
}

TEST(Doctor, AnInputSetToAMissingFolderIsReported)
{
    Machine m = FullMachine();
    m.environment["VERITY_GAME_DATA"] = "/nowhere";
    const Report r = Diagnose({"--for", "e2e"}, m);
    EXPECT_EQ(r.code, 0);
    EXPECT_TRUE(Has(r.text, "VERITY_GAME_DATA: set but missing: /nowhere"));
}

TEST(Doctor, ItOnlyAsksProgramsForTheirVersion)
{
    const Machine m = FullMachine();
    (void)Diagnose({}, m);
    EXPECT_FALSE(m.ran.empty());
    for (const auto& command : m.ran) {
        EXPECT_EQ(Args(command.begin() + 1, command.end()), Args{"--version"}) << command[0];
    }
}

TEST(Doctor, ALongCheckoutPathFailsTheNativeBuild)
{
    if (!kWindows) {
        GTEST_SKIP() << "the native client builds on Windows only";
    }
    Machine m = FullMachine();
    m.repoPath = "C:/" + std::string(120, 'x');
    Report r = Diagnose({"--for", "client-native"}, m);
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "MISS checkout path length: 123 characters (at most 80)"));
    r = Diagnose({"--for", "client-native"}, FullMachine());
    EXPECT_EQ(r.code, 0) << r.text;
}

TEST(Doctor, TheOneTimeNetworkUseIsSaid)
{
    EXPECT_TRUE(Has(Diagnose({"--for", "e2e"}, FullMachine()).text, "the first build fetches pinned"));
}

TEST(Doctor, VersionsAndTheCommandLine)
{
    EXPECT_EQ(VersionOf("v24.1.0"), (std::vector<int>{24, 1, 0}));
    EXPECT_EQ(VersionOf("cmake version 3.30"), (std::vector<int>{3, 30, 0}));
    EXPECT_EQ(VersionOf("x12y3.4.5.6"), (std::vector<int>{3, 4, 5}));
    EXPECT_EQ(VersionOf("1. 2"), std::nullopt);
    EXPECT_EQ(Diagnose({"--help"}, FullMachine()).text, Usage());
    EXPECT_THROW((void)Diagnose({"--for", "nope"}, FullMachine()), std::invalid_argument);
    EXPECT_THROW((void)Diagnose({"--bogus"}, FullMachine()), std::invalid_argument);
    EXPECT_THROW((void)Diagnose({"--for"}, FullMachine()), std::invalid_argument);
    EXPECT_EQ(Diagnose({"--for=e2e"}, FullMachine()).text.substr(0, 27), "EO Verity doctor, for: e2e\n");
}

} // namespace
