// A player who walks and swings in the game, taking the truth from the server's own refresh (OP_REFRESH AC_REQUEST,
// what F12 sends): where the server has the player and every npc in view. The walk, sql and v03 flows play through
// it; each puts its character where it wants it in the database before it enters the game.
#pragma once

#include "AccountFlow.h"
#include "EoClient.h"
#include "Server.h"
#include "Sqlite.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace verity::flows::walk {

inline constexpr int OP_MOVE = 6;
inline constexpr int OP_ATTACK = 11;
inline constexpr int OP_REFRESH = 25;
inline constexpr int OP_NPC = 26;
inline constexpr int AC_DO = 10;
inline constexpr int AC_HIT = 16;
// FacingDirection: down, left, up, right, and the step each takes.
inline constexpr std::array<std::pair<int, int>, 4> kSteps = {{{0, 1}, {-1, 0}, {0, -1}, {1, 0}}};
// The client's clock may not repeat an action within 44 hundredths of a second (Walk_Execute, Attack_Execute); the
// early-action queue holds one sooner than 350 ms (Packets.cpp). Every action here waits longer than both.
inline constexpr Seconds kActionGap{0.6};
inline constexpr Seconds kAnswer{1.5};
inline constexpr int kSlowSpawnKind = 7;
inline constexpr int kSnake = 6;
// How long a check may look for its npc: map 1's snakes spawn 30 s after the server starts (its map file).
inline constexpr Seconds kDeadline{90.0};

// A character's columns to set: a number or text each.
using Columns = std::vector<std::pair<std::string, Value>>;
// The character that hunts snakes: enough HP to outlive any hunt. With constitution 40 and 60 HP the snakes around it
// killed it in one run in six: the server warped it to the respawn map (MAP REQUEST), and the hunt saw no more
// snakes. Max HP is the base plus constitution x 1.25 below level 10 (Player::CalculateHP_TP_SP), so at least 500.
Columns Fighter();

struct Npc {
    long long id = 0;
    long long x = 0;
    long long y = 0;
    bool operator==(const Npc&) const = default;
};
struct View {
    long long x = 0;
    long long y = 0;
    std::vector<std::pair<long long, Npc>> npcs; // by index, in the refresh's order

    // The npc of `index`, or nullptr.
    const Npc* Find(long long index) const;
};
// Refresh_BuildReply: the player count, a break, each player (name, a break, 46 bytes, a break), then each npc (index
// 1, id 2, x 1, y 1, direction 1) up to a break, then the items. Throws FlowError when it does not list `name` (the
// player has left the map: died, or warped).
View ParseRefresh(std::string_view data, std::string_view name);

// The first one-npc spawn of the slowest kind, as MapContainer::LoadMaps reads a map file: (map, x, y).
std::array<long long, 3> SlowSpawn(const std::filesystem::path& maps);

// Columns of a character that is not in the game. The table's update trigger re-applies the server's MySQL rules
// through functions only the server registers: it is set aside for this one write and put back.
void Place(const std::filesystem::path& db, long long character, const Columns& columns);
// The same for an account's columns.
void SetAccount(const std::filesystem::path& db, const std::string& account, const Columns& columns);

class Client {
public:
    Client(Session session, std::string playerName) : s(std::move(session)), name(std::move(playerName)) {}

    // The client's clock in hundredths of a second since midnight, as Client::CanAct reads it, after waiting out the
    // action gap.
    std::string Tick();
    // Every packet within `seconds`.
    std::vector<Packet> Packets(Seconds seconds);
    // The server's refresh. It flushes the action queue, so the next action is spaced as if it were one.
    View Look();
    std::vector<Packet> Step(int direction, long long x, long long y);
    std::vector<Packet> Swing(int direction);

    Session s;
    std::string name;

private:
    std::optional<std::chrono::steady_clock::time_point> last_;
};

// (direction, npc index) of an npc on a tile next to the player (of `ids` only, when given).
std::optional<std::pair<int, long long>> Beside(const View& view, const std::optional<std::set<long long>>& ids);
// One step toward the nearest npc (never onto one); a wall in the way only costs the try.
void Towards(Client& c, const View& view, const std::optional<std::set<long long>>& ids);
// The data of the packets of `family` and one of `actions`.
std::vector<std::string> Has(const std::vector<Packet>& packets, int family, const std::vector<int>& actions);
// The tiles npc `index` stepped to in these packets: NPC SET's moves, before its first break, 4 bytes each (the
// index, x, y, the direction), sent to every player in range of a moved npc (Npccontrol.cpp Tick, pos_buffer).
std::vector<std::pair<long long, long long>> NpcMoves(const std::vector<Packet>& packets, long long index);

// A server on data/<dbName> with `env` on top of the listeners' settings; throws FlowError with its log when it does
// not start.
account::Started Start(const std::filesystem::path& exe, const std::filesystem::path& root, const std::string& dbName,
                       const std::map<std::string, std::string>& env);
// An account "walk<label>" and character "walker<label>" on a running server, placed by `columns`, in the game, from
// a client that gives `version` at init.
Client Join(int ws, const std::filesystem::path& db, const std::string& label, const Columns& columns,
            Version version = kVersion0028);
// A new database data/walk_flow_<label>.sqlite (verity-dbtool init), a server on it, and Join's client.
struct Game {
    account::Started started;
    std::unique_ptr<Client> client;
    std::filesystem::path db;
};
Game NewGame(const std::filesystem::path& exe, const std::filesystem::path& dbtool, const std::filesystem::path& root,
             const std::string& label, const std::map<std::string, std::string>& env, const Columns& columns,
             Version version = kVersion0028);
// The server's last 25 log lines, as a flow prints them when a step throws.
std::string LastLog(Server& server);

} // namespace verity::flows::walk
