// verity-flow resume: the seamless reconnect on a live server (ADAPTATIONS.md A-RESUME, docs/server/PROTOCOL-EXT.md).
//
//   verity-flow resume --exe <verity-server> --dbtool <verity-dbtool> --root <server folder>
//
// WebSocket clients (Play.h) play through the original packets, plus the extension's text frames:
//   1. a dropped connection resumes: hello, resume, then the original INIT / LOGIN (empty password) / WELCOME, with a
//      new token; the old token is then refused;
//   2. an empty-password LOGIN fails as the original's (WrongUserPassword) with no resume, for another account than
//      the token's, and a second time on the same connection;
//   3. a resume while the character is still online gets the original's LoggedIn;
//   4. a ban during the window: the resumed login gets the original's Banned;
//   5. a planned restart under load: four players in the game and two TCP connections; the console `restart` closes
//      every WebSocket with 4001 "restarting" and exits with 75; on a new server process every player resumes onto
//      the position the shutdown saved, and the TCP clients see a plain close. A resume while the server saves, on a
//      new connection or on one opened before the restart, is refused (shutting_down) or cannot connect, never ok;
//      the same token then resumes on the new process;
//   6. in the activity log, a WebSocket `logout` is a plain logout and releases the token; a drop is held for resume,
//      and the window's end, unresumed, is its logout.
//
// Each run copies <root> to a temporary folder (without its SQLite files and logs; MaxClones raised to 20 there, for
// the six connections at once from 127.0.0.1) and uses a new SQLite database in it (verity-dbtool init); listeners on
// 127.0.0.1 only, on proved-free high ports, the server at below-normal priority (Server.h). One PASS or FAIL line per
// check, "resume flow: OK" last; exit 0 when every check passes.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::resume {

int ResumeFlow(const std::vector<std::string>& args);

} // namespace verity::flows::resume
