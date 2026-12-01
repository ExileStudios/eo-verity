// ChildProcess against child_echo (a line in, a line out on each stream): lines with deadlines, the exit code, the
// rest of a stream, and a child that has to be killed.
#include "verity/tools/Child.h"

#include <gtest/gtest.h>

#include <chrono>
#include <string>

namespace {

using verity::tools::ChildOptions;
using verity::tools::ChildPriority;
using verity::tools::ChildProcess;
using Status = ChildProcess::Read::Status;
using Stream = ChildProcess::Stream;
using Seconds = std::chrono::duration<double>;

constexpr const char* kEcho = VERITY_CHILD_ECHO;

TEST(Child, EachStreamIsReadLineByLine)
{
    ChildProcess child({kEcho}, ChildOptions{{}, nullptr, ChildPriority::BelowNormal});
    EXPECT_GT(child.pid(), 0);
    ASSERT_TRUE(child.Write("one\ntwo\n"));
    const auto first = child.ReadLine(Stream::Out, Seconds(10));
    EXPECT_EQ(first.status, Status::Line);
    EXPECT_EQ(first.line, "out: one");
    EXPECT_EQ(child.ReadLine(Stream::Err, Seconds(10)).line, "err: one"); // CRLF on Windows: a line end too
    EXPECT_EQ(child.ReadLine(Stream::Out, Seconds(10)).line, "out: two");
    EXPECT_EQ(child.ReadLine(Stream::Out, Seconds(0.2)).status, Status::Timeout);
    ASSERT_TRUE(child.Write("exit 3\n"));
    EXPECT_EQ(child.Wait(Seconds(10)), 3);
    EXPECT_EQ(child.ReadLine(Stream::Out, Seconds(10)).status, Status::Ended);
    EXPECT_EQ(child.Rest(Stream::Err), "err: two\n");
}

TEST(Child, TheEndOfItsInputEndsItAndALastLineWithNoEndIsKept)
{
    ChildProcess child({kEcho}, ChildOptions{});
    child.CloseInput();
    EXPECT_EQ(child.Wait(Seconds(10)), 7);
    const auto last = child.ReadLine(Stream::Err, Seconds(10));
    EXPECT_EQ(last.status, Status::Line);
    EXPECT_EQ(last.line, "bye");
    EXPECT_EQ(child.ReadLine(Stream::Err, Seconds(10)).status, Status::Ended);
    EXPECT_FALSE(child.Write("late\n"));
}

TEST(Child, AChildThatDoesNotEndIsKilled)
{
    ChildProcess child({kEcho}, ChildOptions{});
    ASSERT_TRUE(child.Write("hang\n"));
    EXPECT_EQ(child.Wait(Seconds(0.3)), std::nullopt);
    child.Kill();
    EXPECT_TRUE(child.Wait(Seconds(10)).has_value());
}

TEST(Child, ADestroyedChildIsEnded)
{
    long long pid = 0;
    {
        ChildProcess child({kEcho}, ChildOptions{});
        pid = child.pid();
        ASSERT_TRUE(child.Write("hang\n"));
    }
    EXPECT_GT(pid, 0); // the destructor killed and waited for it: the test would hang otherwise
}

TEST(Child, AProgramThatIsNotThereIsAnError)
{
    EXPECT_THROW(ChildProcess({"verity-no-such-program-here"}, ChildOptions{}), std::runtime_error);
}

// The systems whose child CPU time ChildProcess::CpuTime reads.
#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
constexpr bool kGivesCpuTime = true;
#else
constexpr bool kGivesCpuTime = false;
#endif

TEST(Child, ItsCpuTimeGrowsWhileItWorksAndNotWhileItWaits)
{
    ChildProcess child({kEcho}, ChildOptions{{}, nullptr, ChildPriority::BelowNormal});
    ASSERT_TRUE(child.Write("sleep 300\n"));
    ASSERT_EQ(child.ReadLine(Stream::Out, Seconds(30)).line, "out: sleep 300");
    const auto rested = child.CpuTime();
    if (!kGivesCpuTime) {
        ASSERT_TRUE(child.Write("exit 0\n"));
        EXPECT_EQ(child.Wait(Seconds(10)), 0);
        GTEST_SKIP() << "this system gives no child's CPU time (Windows, Linux and macOS do)";
    }
    if (!rested.has_value()) {
        FAIL() << "no CPU time while it rests";
    }
    ASSERT_TRUE(child.Write("spin 600\n"));
    ASSERT_EQ(child.ReadLine(Stream::Out, Seconds(30)).line, "out: spin 600");
    const auto worked = child.CpuTime();
    if (!worked.has_value()) {
        FAIL() << "no CPU time after it worked";
    }
    EXPECT_GE((*worked - *rested).count(), 0.3);
    ASSERT_TRUE(child.Write("sleep 600\n"));
    ASSERT_EQ(child.ReadLine(Stream::Out, Seconds(30)).line, "out: sleep 600");
    const auto waited = child.CpuTime();
    if (!waited.has_value()) {
        FAIL() << "no CPU time after it waited";
    }
    EXPECT_LT((*waited - *worked).count(), 0.1);
    ASSERT_TRUE(child.Write("exit 0\n"));
    EXPECT_EQ(child.Wait(Seconds(10)), 0);
}

} // namespace
