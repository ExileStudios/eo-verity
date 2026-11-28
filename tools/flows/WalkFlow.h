// verity-flow walk: steps and swings beside npcs on a live server (ADAPTATIONS.md A-STEPSYNC).
//
//   verity-flow walk --exe <verity-server> --dbtool <verity-dbtool> --root <server folder>
//
// A WebSocket client (Walk.h) plays through the original packets and takes the truth from the server's own refresh:
//   1. [server] refused_step_refresh = on (the default): a step onto the tile of an npc standing beside the player is
//      refused and answered with OP_REFRESH AC_RESULT naming the player's own, unchanged tile.
//   2. refused_step_refresh = off: the same step gets no answer at all, as in the original, and the server has not
//      moved the player.
//   3. The first swing at an npc the server has beside the player is answered (its damage, a miss, or the kill).
//
// The character is put beside the npcs in the database before it enters the game: for 1 and 2 by the first npc a map
// places with the slowest spawn kind (7, one npc), for 3 by the snakes of map 1. An npc that steps away in the moment
// between the refresh and the step or swing makes that try inconclusive; the client follows it and tries again. Each
// run uses a new SQLite database (verity-dbtool init); listeners on 127.0.0.1 only, on proved-free high ports, the
// server at below-normal priority (Server.h). One PASS or FAIL line per check, "walk flow: OK" last; exit 0 when every
// check passes.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::walk {

int WalkFlow(const std::vector<std::string>& args);

} // namespace verity::flows::walk
