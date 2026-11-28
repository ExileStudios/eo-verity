// Server::WaitForListening against toollib's child_echo standing in for the server (it ignores the server's arguments
// and echoes each console line to its log): a start-up that keeps working past a slice is waited for, one that stops
// working is not.
#include "Server.h"

#include <gtest/gtest.h>

#include <filesystem>

namespace {

using verity::flows::Seconds;
using verity::flows::Server;

const std::filesystem::path kEcho = VERITY_CHILD_ECHO;

TEST(Server, AStartUpThatKeepsWorkingIsWaitedFor)
{
    Server server(kEcho, std::filesystem::temp_directory_path(), {});
    // console lines are read in turn: three slices of work by the clock, then the line the wait looks for
    server.Command("busy 2500", Seconds(0));
    server.Command("listening: here", Seconds(0));
    EXPECT_TRUE(server.WaitForListening(Seconds(1)));
    EXPECT_EQ(server.log().back(), "err: listening: here");
    server.Stop(Seconds(10));
}

TEST(Server, AStartUpThatStopsWorkingFailsAfterOneSlice)
{
    Server server(kEcho, std::filesystem::temp_directory_path(), {});
    server.Command("sleep 2500", Seconds(0));
    server.Command("listening: late", Seconds(0));
    EXPECT_FALSE(server.WaitForListening(Seconds(1)));
    server.Stop(Seconds(10));
}

} // namespace
