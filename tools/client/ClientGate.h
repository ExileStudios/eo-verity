// verity-clientdev check: the client's one gate, run before every commit. It stops at the first failing stage.
//
// Stages, in order:
//   format     clang-format --dry-run -Werror over new code (platform/, client/ outside client/game/, tests/client/)
//   native     clang-cl build + unit tests + the GDI oracle (Windows)
//   sanitize   clang-cl build with ASan+UBSan + unit tests
//   web        Emscripten build + the same unit tests under node
//   web_sanitize  the Emscripten build with ASan+UBSan + the unit tests under node
//   probe      the toolchain probe in headless Chrome (JSPI, wasm EH, SDL3, WebSocket)
//   present    the Emscripten Release test build + tests/e2e/present.mjs --quick in headless Chrome: the scale, picture
//              and input exact, the corner bar clear of the game and the layout regions, at 1920 x 1080, 800 x 600 and
//              on the phone layouts; then tests/e2e/unsupported.mjs: a browser without JSPI is told it can't run the
//              game
//
//   check [--only stage,stage] [--skip stage,stage]
//
// A name in --only or --skip that is not one of these stages is a usage error (exit 2), before any stage runs.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace verity::clientdev::gate {

// The stages, in the order they run.
const std::vector<std::string>& Stages();

// The command, run from the repository's root: 0 passed, 1 a stage failed, 2 a usage error.
int Command(const std::vector<std::string>& args, const std::filesystem::path& repo);

} // namespace verity::clientdev::gate
