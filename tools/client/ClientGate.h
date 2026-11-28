// verity-clientdev check: the client's one gate, run before every commit. It stops at the first failing stage.
//
// Stages, in order:
//   format     clang-format --dry-run -Werror over new code (platform/, client/ outside client/game/, tests/client/)
//   inventory  the inventory finds no unclassified name in either archived client's source
//   ledger     client/game/ and client/game-0.3.29k/ differ from their archived clients only in recorded hunks
//   native     clang-cl build + unit tests + the GDI oracle (Windows), for each game tree (0.0.28, 0.3.29K)
//   sanitize   clang-cl build with ASan+UBSan + unit tests
//   web        Emscripten build + the same unit tests under node
//   web_sanitize  the Emscripten build with ASan+UBSan + the unit tests under node
//   probe      the toolchain probe in headless Chrome (JSPI, wasm EH, SDL3, WebSocket)
//   present    the Emscripten Release test build + tests/e2e/present.mjs --quick in headless Chrome: the scale, picture
//              and input exact, the corner bar clear of the game and the layout regions, at 1920 x 1080, 800 x 600 and
//              on the phone layouts; then tests/e2e/unsupported.mjs: a browser without JSPI is told it can't run the
//              game
//   compat     tests/e2e/compat-1.0.0.mjs on the Release test build: the 1.0.0 release's packages (--release-1.0.0,
//              else VERITY_RELEASE_1_0_0: the folder holding eo-verity-1.0.0-*.zip and SHA256SUMS) set up a site and
//              server with no edits, which this page and server run (docs/VERSIONS_PLAN.md 4.4, item 1); the server
//              is VERITY_SERVER_BIN, else build/windows-clang/server
//
//   check [--archive <GameClient/src>] [--archive-03 <GameClient/src>] [--release-1.0.0 <folder>]
//         [--only stage,stage] [--skip stage,stage]
//
// A name in --only or --skip that is not one of these stages is a usage error (exit 2), before any stage runs.
//
// The archive's GameClient/src (for inventory and ledger) is --archive, else VERITY_ARCHIVE, else VERITY_GAME_DATA's
// GameClient/src (VERITY_GAME_DATA: a folder laid out as the 0.0.28 archive). The 0.3.29K client's is --archive-03,
// else VERITY_ARCHIVE_03, else the archive's own 0.3.x/GameClient/src beside 0.0.x/0.0.28 (endless-online-archive's
// layout). These and the 1.0.0 packages come from outside the repository: without one, the stage (or its half) that
// needs it is skipped, said so in its output and in the last line, and the run goes on (exit 0 if the rest pass). A
// path that is given but does not exist fails the run.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace verity::clientdev::gate {

// The stages, in the order they run.
const std::vector<std::string>& Stages();

// The command, run from the repository's root: 0 passed (skips aside), 1 a stage failed (or a given input is
// missing), 2 a usage error.
int Command(const std::vector<std::string>& args, const std::filesystem::path& repo);

} // namespace verity::clientdev::gate
