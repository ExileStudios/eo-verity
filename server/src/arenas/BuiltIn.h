// A-ARENAS: the original's built-in arenas as an arena file holds them, for a tool that must tell whether a set of
// arenas is the one the server runs without the file (verity-worldtool's import writes no file then). The arenas are
// MainForm.cpp FormCreate's, in its order: AddArenaSpawn for each spawn (which gives the map arena_block 4), then
// SetArenaBlock(.., 2) for the two rooms.
#pragma once

#include "arenas/ArenaFile.h"

namespace verity::arenas {

// The five arenas the server adds when it has no pub/dta001.eaf: every one active, spawn_time 60 (a round a minute),
// min_players 4 or 2.
ArenaFile BuiltIn();

// Whether the server, given `file`, runs exactly the built-in arenas: the same maps in the same order, each active with
// the same block, the same spawns in the same order and the same seconds between rounds (Seconds). The rid and the
// version are not compared: the server does not read them.
bool RunsAsBuiltIn(const ArenaFile& file);

} // namespace verity::arenas
