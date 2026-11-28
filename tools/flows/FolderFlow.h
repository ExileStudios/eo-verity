// verity-flow folder: a server folder without data/, logs/ and cache/, as a fresh clone or a new Docker volume has it
// (ADAPTATIONS.md A-FOLDERS). verity-dbtool init makes data/ for the database (before, it failed with "cannot
// create"), and the server makes logs/ and cache/ and starts (before, the original's first write to logs/boot.log
// faulted, and the process ended with code 3 and no message; without cache/ every write of the kill counts failed,
// and the shut-down ended with code 1).
//
//   verity-flow folder --exe <verity-server> --dbtool <verity-dbtool> --root <server folder>
//
// The run copies <root> to a temporary folder without data/, logs/ and cache/ (at any depth), and makes its SQLite
// database there with verity-dbtool init; listeners on 127.0.0.1 only, on proved-free high ports, the server at
// below-normal priority (Server.h). One PASS or FAIL line per check, "folder flow: OK" last; exit 0 when every check
// passes.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::folder {

int FolderFlow(const std::vector<std::string>& args);

} // namespace verity::flows::folder
