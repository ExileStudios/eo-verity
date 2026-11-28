// The console (ADAPTATIONS.md A-CONSOLE): a normal build answers no test.* command (the lockstep replay hooks,
// app/TestHooks.h, exist only with -DVERITY_TEST_HOOKS=ON).
#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>

#include <boost/asio/io_context.hpp>

#include "app/Console.h"

#if !defined(_WIN32)
#include <unistd.h>
#endif

namespace {

TEST(Console, ANormalBuildHasNoTestCommands)
{
#if defined(VERITY_TEST_HOOKS)
    GTEST_SKIP() << "a -DVERITY_TEST_HOOKS=ON build";
#else
    for (const char* line : {"test.tick 1", "test.seed 1", "test.state", "test.db_release", "test.id 1188"}) {
        const std::string reply = verity::app::Console::Run(line, [] {});
        EXPECT_EQ(reply.rfind("unknown command", 0), 0U) << line << ": " << reply;
    }
#endif
}

TEST(Console, HelpListsTheCommands)
{
    EXPECT_EQ(verity::app::Console::Run("help", [] {}), "commands: status, shutdown (quit, exit), restart, help");
}

#if !defined(_WIN32)
// A shutdown with stdin still open (a terminal, a supervisor's pipe): the reader was left blocked in
// getline(std::cin), holding glibc's stdin lock, and exit() waited for that lock forever. The child process reads a
// pipe whose write end stays open, starts and stops the console, and must then exit; SIGALRM ends a hang.
TEST(ConsoleDeathTest, AProcessWithStdinStillOpenExitsAfterStop)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            int fds[2];
            if (::pipe(fds) != 0 || ::dup2(fds[0], STDIN_FILENO) < 0) {
                std::_Exit(2);
            }
            ::alarm(10);
            boost::asio::io_context io;
            verity::app::Console console(io, [] {}, {});
            console.start();
            std::this_thread::sleep_for(std::chrono::milliseconds(100)); // the reader is waiting on stdin
            console.stop();
            std::exit(0);
        },
        ::testing::ExitedWithCode(0), "");
}
#endif

} // namespace
