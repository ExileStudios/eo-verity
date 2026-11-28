// verity-clientdev learn-startup: client/tools/startup-assets.json from a measured session, what the original asked
// for, in order, before its menu and from the menu into the game (verity-assets turns each stage into one start-up
// pack).
//
// The session is tests/e2e/flows/loading.steps (0.3.29K: k-loading.steps), cold and without the idle prefetch, so
// every read the game makes is logged (the page's verityAskedLog: path, bitmap id or null, time); its marks "menu" and
// "in-game" end the two stages. A read already in an earlier stage is not repeated. --version 0.3.29k writes
// client/tools/startup-assets-0.3.29k.json, the list verity-assets --version 0.3.29k reads.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace verity::clientdev::startup {

// The list's file text for a session's JSON, and the summary line ("menu: N, game: M"); throws std::runtime_error for
// a session it cannot read.
struct Learned {
    std::string file;
    std::string summary;
};
Learned Learn(const std::string& sessionJson);

// The command: learn-startup [--version 0.3.29k] <session marks .json>, run from the repository's root. Exit 1 for a
// usage error or a session without its log.
int Command(const std::vector<std::string>& args, const std::filesystem::path& repo);

} // namespace verity::clientdev::startup
