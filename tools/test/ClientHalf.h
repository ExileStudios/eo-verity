// verity-test's client half: every deterministic client test, with no game data, browser or network.
//
//   verity-test --only client [-- --web --no-native]
//
// Steps, in order (the first failure stops the half with exit code 1):
//   page    the page scripts' unit tests under node (tests/e2e/unit/*.test.mjs: fake clock and page, no browser)
//   native  one native Debug build of both game trees' test programs (verity-clientdev build --client both
//           --tests-only: the platform built once, no SDL3, no game executables), and their unit tests (Windows only)
//   web     the same unit tests built with Emscripten and run under node: with --web, and always where there is no
//           native build. They are the native tests compiled for wasm, so nothing runs only there; the client gate and
//           the release run them every time
// Builds reuse build/client-*-debug-both-tests, so a second run builds only what changed. A step that needs a tool
// verity-doctor lists (LLVM, Visual Studio, emsdk, node) fails when it is missing; nothing is skipped for want of a
// tool, only for want of a platform (native off Windows) or by the options above, each named in a
// "SKIPPED: <what>: <why>" line, as is every test a step's output says it skipped (SkipsIn). Every child gets a
// private temporary folder (TMP, TEMP, TMPDIR) under out/, removed at the end; what a test left in it is listed, so a
// leak shows.
#pragma once

#include "Suite.h"

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace verity::suite::client {

// The tests a step's output lines say it skipped: a verbose runner's "... skipped 'why'" (the test's name in
// parentheses on that line, or on the line before when the test has a description), and doctest's "[doctest] test
// cases: ... | N skipped" counts, each named after the program of the last "+ <command>" line.
std::vector<std::string> SkipsIn(const std::vector<std::string>& lines);

// A new, empty folder out/verity-test-quick-<random> in `repo` (gitignored, so a run writes nothing outside the
// checkout).
std::filesystem::path PrivateTemp(const std::filesystem::path& repo);

// Removes `folder`, first naming what was left in it (the first ten names in order, then " ..."); a clean folder
// prints nothing. Returns the names that were left.
std::vector<std::string> RemoveTemp(const std::filesystem::path& folder,
                                    const std::function<void(std::string_view)>& print);

struct ClientOptions {
    bool web = false;      // also build the tests with Emscripten and run them
    bool noNative = false; // leave out the native build and its tests
    bool help = false;
};
// The half's options (after verity-test's --); throws std::invalid_argument for one it does not take.
ClientOptions ParseClientOptions(const std::vector<std::string>& args);
std::string ClientUsage();

// The half.
int RunClientHalf(const HalfRun& run);

} // namespace verity::suite::client
