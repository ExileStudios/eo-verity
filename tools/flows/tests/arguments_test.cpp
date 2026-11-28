// The flows' options: a path given relative to the current folder comes back absolute, so a program a flow starts in
// another folder (the server in its --root) still finds a file the flow named from it.
#include "Flow.h"

#include <gtest/gtest.h>

#include <filesystem>

namespace {

namespace fs = std::filesystem;
using verity::flows::Arguments;

TEST(Arguments, PathOptionsAreAbsolute)
{
    const Arguments a({"--root", "out/gate-root", "--exe", "x"}, {"--root", "--exe", "--dbtool"}, {});
    const fs::path root = a.RequiredPath("--root");
    EXPECT_TRUE(root.is_absolute());
    EXPECT_EQ(root, fs::current_path() / "out/gate-root");
    ASSERT_TRUE(a.Path("--exe"));
    EXPECT_TRUE(a.Path("--exe")->is_absolute());
    EXPECT_FALSE(a.Path("--dbtool"));
}

} // namespace
