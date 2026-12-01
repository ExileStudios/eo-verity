#include "verity/tools/ToolMain.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <stdexcept>
#include <string>

namespace {

using verity::tools::ExitError;
using verity::tools::ExitLine;
using verity::tools::ToolMain;

// What a stream the test opened holds.
std::string contents(std::FILE* f)
{
    std::fflush(f);
    if (std::fseek(f, 0, SEEK_SET) != 0) {
        ADD_FAILURE() << "the stream does not seek";
        return {};
    }
    std::string out;
    for (int c = std::fgetc(f); c != EOF; c = std::fgetc(f)) {
        out += static_cast<char>(c);
    }
    return out;
}

struct Streams {
    Streams() : out(std::tmpfile()), err(std::tmpfile()) {}
    ~Streams()
    {
        std::fclose(out);
        std::fclose(err);
    }
    Streams(const Streams&) = delete;
    Streams& operator=(const Streams&) = delete;
    Streams(Streams&&) = delete;
    Streams& operator=(Streams&&) = delete;
    std::FILE* out;
    std::FILE* err;
};

TEST(ToolMain, TheCodeAndItsExitLine)
{
    Streams s;
    ASSERT_NE(s.out, nullptr);
    const int code = ToolMain(
        "verity-x",
        [&s] {
            std::fputs("done\n", s.out);
            return 0;
        },
        ExitLine::Stdout, s.out, s.err);
    EXPECT_EQ(code, 0);
    EXPECT_EQ(contents(s.out), "done\nexit 0\n");
    EXPECT_EQ(contents(s.err), "");
}

TEST(ToolMain, AnExitErrorGivesItsCodeAndAnyOtherFailureOne)
{
    Streams a;
    EXPECT_EQ(ToolMain(
                  "verity-x", []() -> int { throw ExitError("the dump d.sql does not exist", 5); }, ExitLine::Stderr,
                  a.out, a.err),
              5);
    EXPECT_EQ(contents(a.out), "");
    EXPECT_EQ(contents(a.err), "verity-x: the dump d.sql does not exist\nexit 5\n");
    Streams b;
    EXPECT_EQ(
        ToolMain("verity-x", []() -> int { throw std::runtime_error("broken"); }, ExitLine::Stdout, b.out, b.err), 1);
    EXPECT_EQ(contents(b.out), "exit 1\n");
    EXPECT_EQ(contents(b.err), "verity-x: broken\n");
}

TEST(ToolMain, NoExitLineForVersion)
{
    Streams s;
    EXPECT_EQ(ToolMain("verity-x", [] { return 2; }, ExitLine::None, s.out, s.err), 2);
    EXPECT_EQ(contents(s.out), "");
    EXPECT_EQ(contents(s.err), "");
}

} // namespace
