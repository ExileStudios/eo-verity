// verity-flow sql: client text in the server's SQL, on a live server (ADAPTATIONS.md A-SQLTEXT, A-BANROW).
//
//   verity-flow sql --exe <verity-server> --dbtool <verity-dbtool> --root <server folder>
//
// The original pastes some client text between quotes in its SQL as it came: the name of an offline member in the
// guild kick (GUILD REMOVE) and in the rank change (GUILD RANK). A guild leader (Walk.h's game, placed by the guild
// master of map 108, with two offline members and a member of another guild written into the database) opens the
// guild master and sends each with a name that would end its literal: a quote, a backslash, x' OR '1'='1, a statement
// of its own. Every member keeps their guild and rank; the guilds and characters tables are all there. Then the same
// requests with plain names do what the original did: an offline member is kicked, another one ranked.
//
// An HGM bans a player whose hardware id would end its literal and add a ban of its own (`$>`): the ban list gets one
// row, with that id as it was sent; and the next server, which reads its bans from that list, refuses an init with it.
//
// Each run uses a new SQLite database (verity-dbtool init); listeners on 127.0.0.1 only, on proved-free high ports,
// the server at below-normal priority (Server.h). One PASS or FAIL line per check, "sql flow: OK" last; exit 0 when
// every check passes.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::sql {

int SqlFlow(const std::vector<std::string>& args);

} // namespace verity::flows::sql
