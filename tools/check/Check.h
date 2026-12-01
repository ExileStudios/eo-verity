// verity-check: the gate every commit passes (docs/server/BUILD.md, "The check gate"). The steps, in order; the first
// failure stops the run with exit code 1:
//   1. clang-format --dry-run -Werror over the new code (client/tools/assets, the asset tools the server presets build;
//      compat/; server/ outside src/game; tests/ outside tests/server/golden; tools/).
//   2. the source ledger (tools/ledger): the ported units differ from the archive only by the hunks in
//      docs/server/adaptations.ledger.
//   3. for each preset: cmake configure, build, ctest. By default every compiler of this OS (windows-clang,
//      windows-msvc, windows-mingw-gcc; linux-clang, linux-gcc), each in Debug and as its -release preset; --quick the
//      primary compiler only; --sanitizers adds the primary compiler's asan and ubsan presets.
//   4. --tidy: clang-tidy over the new code the primary preset's compile_commands.json compiles; the new-code sources
//      it does not compile (the client's tests, built in the client's own tree; x87_proof.cpp, MinGW's only) are
//      named, with their count, and not tidied: clang-tidy would guess their flags.
//   5. --root SERVER_FOLDER: the live flows against the primary preset's server (the password flows, the dbtool round
//      trip, the SQL, folder, packet, resume, walk and 0.3.29K flows), then the packet fuzzer's short run (--no-fuzz
//      leaves it out; with --sanitizers it fuzzes the asan build).
//   6. --replays run,...: the primary compiler's -hooks preset is built and each named oracle run is replayed in
//      lockstep (needs --root and the archive).
// Every child runs at the lowest CPU priority with no console window, its output passed through; a failing step ends
// with its last 40 lines. On Windows the MSVC environment is loaded when it is not there yet; VCPKG_ROOT must be set.
// The archive (--archive, else VERITY_ARCHIVE, else VERITY_GAME_DATA's GameServer) is the 0.0.28 GameServer folder
// with src/: without one the ledger step is skipped by name, one named without src/ stops the run.
#pragma once

#include "verity/tools/Process.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace verity::check {

// The skip line's reason, and what a missing archive needs.
inline constexpr const char* kLedgerNeeds =
    "needs the 0.0.28 GameServer source (--archive, VERITY_ARCHIVE or VERITY_GAME_DATA)";

struct Options {
    std::string archive;
    std::vector<std::string> presets; // empty: the default set
    bool sanitizers = false;
    bool tidy = false;
    bool quick = false;
    std::optional<std::filesystem::path> root;
    std::filesystem::path oracle;
    std::vector<std::string> replays;
    bool fuzz = true;
    bool help = false;
};

// The usage text --help prints.
std::string Usage();

// The command line (without the program); `env` gives the archive's default (VERITY_ARCHIVE, VERITY_GAME_DATA) and
// `repo` the oracle's (oracle-out next to the repository). Throws std::invalid_argument for an unknown option or a
// missing value, std::runtime_error for options that do not go together.
Options ParseOptions(const std::vector<std::string>& args, const tools::Environment& env,
                     const std::filesystem::path& repo);

// The archive's GameServer folder for the ledger step: none when none was named; throws std::runtime_error when one
// was named but has no src/.
std::optional<std::filesystem::path> LedgerArchive(const std::string& value);

// The presets the options build, in order.
std::vector<std::string> PresetsOf(const Options& options);

// The new code clang-format checks, under `repo`, in order.
std::vector<std::filesystem::path> NewCodeFiles(const std::filesystem::path& repo);

// The sources --tidy gives clang-tidy: of `files` (NewCodeFiles), the .cpp, .cc and .c files the compile database
// (compile_commands.json's text) compiles, in order, and those it does not. Throws std::runtime_error when the text is
// not a JSON array.
struct TidySources {
    std::vector<std::filesystem::path> tidied;
    std::vector<std::filesystem::path> skipped;
};
TidySources SplitTidySources(const std::vector<std::filesystem::path>& files, const std::string& compileCommands);

// Runs the gate in `repo`; returns 0, or throws std::runtime_error with the failing step.
int RunGate(const Options& options, const std::filesystem::path& repo, tools::Environment env);

} // namespace verity::check
