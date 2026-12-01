// verity-worldtool's command line (docs/server/EOSERV_IMPORT.md 8.3): import and verify, their options checked
// before anything runs. A usage error is "verity-worldtool: WHY" and "exit 2" on standard error.
#pragma once

#include <ostream>
#include <string>
#include <vector>

namespace verity::tools::world {

// The usage text --help prints.
std::string WorldToolUsage();

// Runs `args` (the arguments after the program's name), with `version` the tool's own (the report's "version" and the
// fingerprint's), and returns the exit code (8.6). Every command ends with "exit N": verify's on `out`, import's in its
// summary (on `err` with --report json, which keeps `out` for the report). --help and --version print and exit 0
// without it.
int WorldTool(const std::vector<std::string>& args, const std::string& version, std::ostream& out, std::ostream& err);

} // namespace verity::tools::world
