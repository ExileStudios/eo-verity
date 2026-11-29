// verity-test: the developer suite, every deterministic test of the server and the client, with one summary.
//
// It needs no game data, browser or network: what needs those is a release gate (AGENTS.md, "Done means"). The
// halves are the server's (ServerHalf.h) and the client's (ClientHalf.h), their steps' children run at the lowest CPU
// priority, their output passed through. Each prints a line "SKIPPED: <what>: <why>" for anything it left out, and the
// summary lists those lines, each half's time and its result. The exit code is 1 when a half fails, else 0.
//
// Before anything is configured, the tools the chosen halves need are checked as verity-doctor checks them (clang-cl
// on PATH for the server presets, among others): a missing one stops the run with the doctor's fix, so no configure
// step leaves a half-made build folder. A build folder whose CMakeCache.txt names a compiler that does not resolve
// (a bare name, from a configure that stopped, or a path that is gone) also stops the run, never reused as it is:
// --fresh removes those folders' CMakeCache.txt and CMakeFiles/ so the next configure starts clean (cmake --fresh).
#pragma once

#include "Doctor.h"

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace verity::suite {

// What a half is given: its options (after verity-test's --), the repository it runs in, and where its output goes.
struct HalfRun {
    std::vector<std::string> args;
    std::filesystem::path repo;
    std::function<void(std::string_view)> print;
};

// One half: its name and what runs it, returning its exit code.
struct Half {
    std::string name;
    std::function<int(const HalfRun&)> run;
};

// The repository's halves.
std::vector<Half> Halves();

// The doctor's parts and the build folders (under build/) each half needs.
std::vector<std::string> PartsOf(const std::string& half);
std::vector<std::string> BuildsOf(const std::string& half);

struct Options {
    std::string only; // empty: every half
    bool fresh = false;
    bool help = false;
    std::vector<std::string> extra; // after --: passed to the half chosen with --only
};
// Throws std::invalid_argument for a command line it does not take.
Options ParseOptions(const std::vector<std::string>& args, const std::vector<Half>& halves);
std::string Usage();

// The suite, the halves run in `repo`: `print` takes everything it writes, the halves' output as it comes. Returns
// the exit code.
int RunSuite(const Options& options, const std::vector<Half>& halves, const doctor::Probe& probe,
             const std::filesystem::path& repo, const std::filesystem::path& buildRoot,
             const std::function<void(std::string_view)>& print);

} // namespace verity::suite
