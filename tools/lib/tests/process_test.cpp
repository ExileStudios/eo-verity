#include "verity/tools/Process.h"

#include "test_folder.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

namespace {

using namespace verity::tools;

// The child the tests run: CMake's command mode, the same program on every system the build runs on.
constexpr const char* kCmake = VERITY_CMAKE_COMMAND;

TEST(Process, ArgumentsReachTheChildAsGiven)
{
    const ProcessOutput r = CaptureProcess({kCmake, "-E", "echo", "a b", "c\"d", "e\\", "f\\\"g", ""});
    EXPECT_EQ(r.code, 0);
    // echo joins its arguments with spaces; the empty one adds its separator
    std::string out = r.output;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) {
        out.pop_back();
    }
    EXPECT_EQ(out, "a b c\"d e\\ f\\\"g ");
}

TEST(Process, TheExitCodeAndTheFolderAreTheChilds)
{
    EXPECT_EQ(CaptureProcess({kCmake, "-E", "false"}).code, 1);
    const test::Folder f;
    f.write("here.txt", "in the folder\n");
    RunOptions options;
    options.folder = f.path();
    const ProcessOutput r = CaptureProcess({kCmake, "-E", "cat", "here.txt"}, options);
    EXPECT_EQ(r.code, 0);
    EXPECT_EQ(r.output.substr(0, 13), "in the folder");
}

TEST(Process, TheEnvironmentIsTheOneGiven)
{
    Environment env = CurrentEnvironment();
    env["VERITY_PROCESS_TEST"] = "given";
    RunOptions options;
    options.environment = &env;
    const ProcessOutput r = CaptureProcess({kCmake, "-E", "environment"}, options);
    EXPECT_NE(r.output.find("VERITY_PROCESS_TEST=given"), std::string::npos);
    env.erase("PATH");
    EXPECT_THROW(CaptureProcess({"cmake", "-E", "true"}, options), std::runtime_error); // no PATH: not found
}

TEST(Process, NamesAndCommandsAsTheSystemHasThem)
{
#ifdef _WIN32
    EXPECT_FALSE(EnvironmentNameLess{}("Path", "PATH"));
    EXPECT_FALSE(EnvironmentNameLess{}("PATH", "Path"));
#else
    EXPECT_TRUE(EnvironmentNameLess{}("PATH", "Path"));
#endif
    EXPECT_EQ(ShownCommand({"a", "b c"}), "a b c");
    const std::vector<std::string> many(100, "0123456789");
    EXPECT_EQ(ShownCommand(many), ShownCommand(many).substr(0, 300) + " ... (100 arguments)");
    EXPECT_EQ(FindProgram("", CurrentEnvironment()), std::nullopt);
}

} // namespace
