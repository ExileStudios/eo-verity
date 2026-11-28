// verity-flow listeners: starts the built server once per listener combination and checks that each listener serves
// a 0.0.28 client's init packet, and that bad settings stop it with the documented message (docs/server/CONFIG.md).
//
//   verity-flow listeners --exe <verity-server> --root <server folder> [--dbtool <verity-dbtool>]
//                         [--mysql HOST:PORT --mysql-container NAME]
//
// With --mysql, one more run uses [database] backend = mysql on that server (user from VERITY_DATABASE_MYSQL_USER,
// default root; password from VERITY_DB_PASSWORD): a database verity_smoke is created in the throwaway container NAME
// from server/sql/schema.mysql.sql (read from the current directory, the repository's root) and dropped afterwards.
// Never point it at a server whose data you need.
//
// The server folder holds the game's runtime files (config/server.ini, maps/, pub/, ...) and data/endless_db.sqlite
// (verity-dbtool init); with --dbtool, a folder without that database gets one for the run, removed afterwards.
// Nothing else in it is changed but a scratch copy of that database, removed afterwards: every setting is given
// through VERITY_* environment overrides.
//
// Safety: listeners bind 127.0.0.1 only, on ports proven free just before (Net.h FreePort); on Windows a result counts
// only when the PID listening on the port is the server this flow started (netstat); every server runs with no window
// at below-normal priority (Server.h) and is stopped through its console (shutdown), or killed by its own handle if it
// does not end. One PASS or FAIL line per check, then the failure count; exit 0 when none failed.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::listeners {

int ListenersFlow(const std::vector<std::string>& args);

} // namespace verity::flows::listeners
