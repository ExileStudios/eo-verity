// verity-test's server half: one build, then every deterministic server test, in a few minutes
// (docs/server/BUILD.md, "The developer suite").
//
//   verity-test --only server [-- --preset NAME --jobs N --list]
//
//   1. cmake configure and build of one preset (windows-clang on Windows, linux-clang elsewhere).
//   2. ctest on that build, without the suites that open a socket or start a server (kExcluded; verity-check's gate
//      runs them on every preset): the compat runtime against the C++Builder 5 measurements, the server's new code,
//      the original units' rules, world_tests, the whole server in the test process driven through its packets, and
//      programs_tests, verity-dbtool's and verity-server's own start-up work on temporary folders.
// Nothing here needs the game data, the archive, a network or a port. A gtest test that skipped is printed as
// "SKIPPED: <test>: needs <input>", those that need the same input on one line. The last line is
// "server: OK (<seconds> s)" (exit 0) or "server: FAILED: <step>" (exit 1).
#pragma once

#include "Suite.h"

#include <string>
#include <string_view>
#include <vector>

namespace verity::suite::server {

// The suites left out: the listeners, the socket stand-ins and the console's child process.
inline constexpr std::string_view kExcluded[] = {"Listeners", "Proxies", "SocketFixture", "ConsoleDeathTest"};

// ctest's -E pattern for kExcluded: ^(Listeners|...)\.
std::string ExcludedRegex();

// A skip's reason as what it needs: a reason that starts "needs " as it is, "X is not set" as "needs X", anything
// else (a platform, a compiler, a build type) as "needs another build (<reason>)"; a blank one is "no reason given".
std::string Needs(std::string_view reason);

// One "SKIPPED: <test>: <Needs(reason)>" line per gtest test that skipped in ctest -V's output. ctest -V prefixes each
// test's lines with its number ("12: ") and with -j they interleave, so each number is followed on its own: the
// "[ RUN      ] X" line, a line ending ": Skipped" (GTEST_SKIP's location), the reason's lines, "[  SKIPPED ] X".
std::vector<std::string> SkippedLines(std::string_view ctestOutput);

// Skips that need the same input as one line, in the order the inputs first appear:
// "SKIPPED: <n> tests (first: <test>): needs <input>".
std::vector<std::string> Grouped(const std::vector<std::string>& lines);

struct ServerOptions {
    std::string preset;
    int jobs = 4;
    bool list = false; // print what would run and stop
    bool help = false;
};
// The half's options (after verity-test's --); throws std::invalid_argument for one it does not take.
ServerOptions ParseServerOptions(const std::vector<std::string>& args);
std::string ServerUsage();

// The half.
int RunServerHalf(const HalfRun& run);

} // namespace verity::suite::server
