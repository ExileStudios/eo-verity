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

TEST(Doctor, APathWithoutClangClSaysTheLlvmVersionAndThePathLine)
{
    if (!kWindows) {
        GTEST_SKIP() << "the server presets use clang-cl on Windows";
    }
    const Report r = Diagnose({"--for", "server"}, FullMachine({"clang-cl"}));
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(Has(r.text, "MISS clang-cl (server presets): clang-cl not on PATH"));
    EXPECT_TRUE(Has(r.text, "LLVM 23.1.5 (VERITY_LLVM, default C:/Tools/llvm-23.1.5)"));
    EXPECT_TRUE(Has(r.text, "PowerShell: $env:PATH = \"/tools/llvm/bin;$env:PATH\""));
    EXPECT_TRUE(Has(r.text, "Git Bash: export PATH=\"/tools/llvm/bin:$PATH\""));
    EXPECT_TRUE(Has(r.text, "CMakePresets.json"));
    const std::vector<Result> missing = MissingFor(FullMachine({"clang-cl"}), {"server"});
    ASSERT_EQ(missing.size(), 1U);
    EXPECT_EQ(missing[0].name, "clang-cl (server presets)");
    EXPECT_TRUE(MissingFor(FullMachine({"clang-cl"}), {"client-web"}).empty());
}

TEST(Doctor, TheBashLineTurnsADrivePathIntoGitBashs)
{
    EXPECT_TRUE(Has(ClangClHint("C:/Tools/llvm-23.1.5"), "export PATH=\"/c/Tools/llvm-23.1.5/bin:$PATH\""));
}

TEST(Doctor, ACacheNamesACompilerThatResolvesOrNot)
{
    Machine m = FullMachine();
    m.files[Key(test::Joined({"/b/ok", "CMakeCache.txt"}))] = "CMAKE_C_COMPILER:FILEPATH=/tools/chrome\n";
    m.files[Key(test::Joined({"/b/bare", "CMakeCache.txt"}))] = "CMAKE_CXX_COMPILER:STRING=clang-cl\n";
    m.files[Key(test::Joined({"/b/gone", "CMakeCache.txt"}))] =
        "CMAKE_C_COMPILER:FILEPATH=/gone/cc\r\nCMAKE_C_FLAGS:STRING=\nCMAKE_CXX_COMPILER:FILEPATH=\n";
    // a bare name beside the configure's compiler record: what `cmake --preset` leaves in a configured folder
    m.files[Key(test::Joined({"/b/preset", "CMakeCache.txt"}))] =
        "CMAKE_CACHE_MAJOR_VERSION:INTERNAL=3\nCMAKE_CACHE_MINOR_VERSION:INTERNAL=30\n"
        "CMAKE_CACHE_PATCH_VERSION:INTERNAL=0\nCMAKE_CXX_COMPILER:UNINITIALIZED=clang-cl\n";
    m.files[Key(test::Joined({"/b/preset", "CMakeFiles", "3.30.0", "CMakeCXXCompiler.cmake"}))] = "";
    const std::vector<StaleCache> found = StaleCaches(m, {"/b/ok", "/b/bare", "/b/gone", "/b/none", "/b/preset"});
    ASSERT_EQ(found.size(), 2U);
    EXPECT_EQ(found[0].folder, "/b/bare");
    EXPECT_EQ(found[0].entry, "CMAKE_CXX_COMPILER = clang-cl");
    EXPECT_EQ(found[0].why.substr(0, found[0].why.find(':')), "a bare name");
    EXPECT_EQ(found[1].folder, "/b/gone");
    EXPECT_EQ(found[1].why, "that file is gone");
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
