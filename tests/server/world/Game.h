// A player in the game, in the in-process world: the twins of Walk.h's (tools/flows) Join, Look, Step and
// Swing. The npcs of a test map stand still (spawn type 7), so what a live flow waits for is exact here.
#pragma once

#include "world/Flows.h"
#include "world/World.h"

#include <map>
#include <string>
#include <vector>

namespace verity::test {

// The client's directions (0 down, 1 left, 2 up, 3 right) as steps on the map.
inline constexpr int kStepX[4] = {0, -1, 0, 1};
inline constexpr int kStepY[4] = {1, 0, -1, 0};
// The client's spacing of actions (Walk.h's 0.6 s): a step or a swing sooner after the last is queued or refused.
inline constexpr int kActionGapTicks = 60;

// Sets columns of a character that is not in the game (Walk.h's Place, tools/flows).
void Place(World& world, int characterId, const std::map<std::string, std::string>& columns);

// Adds a character to an account, column by column.
void InsertCharacter(World& world, const std::string& account, const std::map<std::string, std::string>& row);

// A column of a character as stored (text form; empty for NULL).
std::string Column(World& world, int characterId, const std::string& column);

// WELCOME REQUEST and WELCOME MSG (Play.h's Enter, tools/flows): true when the server let the character in.
bool EnterGame(Client& c, int characterId);

struct InGame {
    Client* client = nullptr;
    int characterId = 0;
    std::string name;
};
// An account and a character `walker<label>` (a label of 6 letters at most: a name has 12 at most) with `columns`
// over the new character's, in the game, from a client of that version (Walk.h's Join, tools/flows).
InGame Join(World& world, const std::string& label, const std::map<std::string, std::string>& columns, int major = 0,
            int minor = 0, int patch = 28);

// The client's clock in an action (Client::CanAct): hundredths of a second since midnight, of the world's clock.
std::string ActionClock();

// What the server's refresh shows (Refresh_BuildReply): the player's own tile and the npcs by index.
struct NpcSeen {
    int id = 0;
    int x = 0;
    int y = 0;
};
struct View {
    int x = -1;
    int y = -1;
    std::map<int, NpcSeen> npcs;
};
View Refresh(World& world, InGame& p);

// A step (MOVE SET) and a swing (ATTACK DO) in `direction`, spaced as the client spaces them; what came back.
std::vector<Packet> Step(World& world, InGame& p, int direction, int fromX, int fromY);
std::vector<Packet> Swing(World& world, InGame& p, int direction);

// The packets of one family and action in a list.
std::vector<Packet> Only(const std::vector<Packet>& packets, int family, int action);

} // namespace verity::test
