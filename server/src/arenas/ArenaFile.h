// A-ARENAS: the arena pub file, the EAF (Endless Arena File), as Apollo's Data Studio writes it. The original builds
// its arenas in at start-up (MainForm.cpp FormCreate, AddArenaSpawn and SetArenaBlock); a server folder with this
// file gets the file's arenas instead, and one without it the built-in ones, as before.
//
// The layout, from Apollo's own structs (Arenas, Arena, ArenaSpawn), in the other pubs' conventions (Itemvalues.cpp
// Load: a three-letter tag, the rid as two 2-byte numbers, the record count, the version, then the records in their
// fields' order), every number an EO number (base 253, each digit + 1, unused digits 254: Constants.h EncodeNumber):
//
//   header, 10 bytes:  "EAF"  rid1 (2)  rid2 (2)  arena count (2)  version (1)
//   each arena:        map (2)  active (1)  spawn_time (1)  min_players (1)  spawns (1)
//   each of its spawns, 4 bytes: origin x (1)  origin y (1)  destination x (1)  destination y (1)
//
// So an arena is 6 + 4 x spawns bytes, and the file is exactly the header and `count` arenas: nothing after them.
// The file is pub/dta001.eaf (kFileName) and starts with "EAF" (kTag); Data Studio's first exports said "ADF", which
// the server refuses as any other wrong tag.
//
// The fields, in the original server's own terms (Data Studio writes them with these meanings):
//   active       0 is off: the server adds nothing of the arena;
//   spawn_time   the seconds between rounds, in the original server's seconds: 1.5625 real s each at the default
//                tick_ms (SecondMs, below), so 60, the original exactly, is about 94 real s. 0 means 60 too, so an
//                unset field is the original. With S the countdown starts at random(S), a round comes every S
//                seconds, and at every 2 S the countdown wraps and a held round tells the map "N" (Seconds, below;
//                Eventcontrol.cpp Tick);
//   min_players  the original's arena_block: a round is held while that many or more fighters are in the arena. The
//                original's are 4 (maps 46, 183, 184: AddArenaSpawn's) and 2 (137, 138: SetArenaBlock);
//   spawns       the tile a player waits on and the tile in the arena it is warped to.
// The original's set as a file: 46 at 60/4 with 8 spawns, 137 and 138 at 60/2, 183 and 184 at 60/4 with 5 each.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace verity::arenas {

// The tag and the file in pub/.
inline constexpr std::string_view kTag = "EAF";
inline constexpr std::string_view kFileName = "dta001.eaf";
// The header's size and an arena's before its spawns, and one spawn's.
inline constexpr std::size_t kHeaderSize = 10;
inline constexpr std::size_t kArenaSize = 6;
inline constexpr std::size_t kSpawnSize = 4;

// The original's countdown. Eventcontrol.cpp Tick runs once a second; an arena map's arena_ticks goes up by one
// each time, and each time it is a multiple of 60 the round starts: the players on the spawn tiles are warped in,
// unless min_players or more are still fighting (in_arena) there. At 120 it is set back to 0, and that round, held,
// also tells the map "N" (ARENA DROP). AddArenaSpawn starts it at random(60). So: a round every 60 seconds, the
// held notice at most every 120.
inline constexpr int kOriginalSeconds = 60;
// The original's second in real time. Eventcontrol.cpp Tick runs at every 100th firing of the game timer (MainForm.cpp
// TGUI::timerTimer: tick_counter % 100), which fires once a period of [server] tick_ms (app/Timers.h TickSchedule;
// 15.625 ms by default, the original host's 64 Hz: SEMANTICS.md S-TIMER). Past 100000 the counter goes back to 0 on
// a firing of its own, so one second in 1000 is 101 firings: 100.001 on average, 1.5625 real s at the default (one
// in 1000 is 1.578125 s), and the original's 60 seconds between rounds are about 93.75 real s.
inline constexpr double kFiringsPerSecond = 100.001;
constexpr double SecondMs(double tickMs)
{
    return tickMs * kFiringsPerSecond;
}
// The original's min_players for an arena it gives no SetArenaBlock (Mapcontrol.cpp AddArenaSpawn: arena_block = 4).
inline constexpr int kOriginalMinPlayers = 4;

struct ArenaSpawn {
    int originX = 0; // the tile a player waits on
    int originY = 0;
    int destinationX = 0; // the tile in the arena the player is warped to
    int destinationY = 0;
    bool operator==(const ArenaSpawn&) const = default;
};

struct Arena {
    int map = 0;
    int active = 1;     // 0 off
    int spawnTime = 60; // the original's seconds between rounds (SecondMs); 0 is 60, the original's
    int minPlayers = 4; // arena_block (SetArenaBlock): the round is held while this many or more are in the arena
    std::vector<ArenaSpawn> spawns;
    bool operator==(const Arena&) const = default;
};

struct ArenaFile {
    int rid1 = 0;
    int rid2 = 0;
    int version = 0;
    std::vector<Arena> arenas;
    bool operator==(const ArenaFile&) const = default;
};

// A file the server refuses: the message names the record (and the spawn) and what is wrong with it.
class ArenaFileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The seconds between an arena's rounds for its spawn_time: 0 is the original's 60.
constexpr int Seconds(int spawnTime)
{
    return spawnTime == 0 ? kOriginalSeconds : spawnTime;
}

// The file's bytes as the layout above; throws ArenaFileError on a wrong tag, a file shorter than its header, an arena
// or a spawn that runs past the end, or bytes after the last arena (a count that does not match the records). The
// message starts with "arena N" (from 1) for a record.
ArenaFile Parse(std::string_view bytes);

// The bytes Parse reads back as `file`: the writer of tests and of verity-worldtool's import. Throws std::out_of_range
// for a value its field does not hold (a 1-byte field holds 0 to 252, a 2-byte one 0 to 64008).
std::string Encode(const ArenaFile& file);

// pub/dta001.eaf in `pubFolder`, parsed; nothing when there is no such file. Throws ArenaFileError, its message
// starting with the file's path, when it cannot be read or Parse refuses it.
std::optional<ArenaFile> Load(const std::filesystem::path& pubFolder);

} // namespace verity::arenas
