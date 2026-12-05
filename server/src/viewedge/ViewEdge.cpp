// A-VIEWEDGE: [server] view_edge_updates (verity_port.h). Ghosts at the edge of the view: a player or an npc that left
// a client's view stayed drawn there, standing still, until F12.
//
// Why [code]: the original sends a step to the players in view of the tile it ends on (Packets.cpp Walk_Execute,
// Server_BroadcastNearby; Npccontrol.cpp Tick, Npc_IsWithinRange), a removal (a warp, a logout) to those in view of
// the tile it leaves, and an npc's kill to those in view of the attacker (a swing) or of the npc's tile (a spell). A
// client keeps a player or an npc it was not told about at the last tile it was told of, and drops it only when that
// tile has been out of its own view around its own player for a few cleanup passes: a player 4 more passes (both
// clients), an npc at the next pass (K) or 6 more (0.0.28); one back in view before then is kept, where it was (K
// Sys_players.cpp RemoveExpiredPlayers, Sys_npcs.cpp RemoveExpiredNpcs; 0.0.28 the same units). Its own step moves its
// view at once, before the server has the step (Mapprotection.cpp's scroll). So a client is left drawing one where
// it is not when: the step that takes it out of the client's view is never sent (the K client's view is the
// server's); the client steps away and back within the grace while it moves or leaves; or its own step is in flight
// while it does.
//
// With the setting on the server keeps, for each player in the game, what that player's client holds: the players
// and the npcs with their tiles, kept by the client's own rules from every packet sent to it (Sent, below; the
// welcome, a refresh and a warp's map update replace it, a range reply, an arrival and an npc's appearance add to it,
// a step and an npc's move move what it holds, a removal and a kill drop it). Nothing is dropped by time, as the
// client's passes run on its own clock: what is kept is all the client can hold. Then:
// - a step, an npc's move or a kill the original does not send to a client that holds the walker or the npc on a
//   tile in its view goes to it as well;
// - an add (a range reply, an arrival, an npc's appearance) of one the client holds on another tile, which it would
//   not take (it adds no player it holds, and 0.0.28 no npc), is preceded by the player's removal or the npc's move;
// - after each of the player's own steps, each one its client holds on a tile now in its view that is not there on
//   the server is put right: a player one step away gets the step; one gone gets the removal; one elsewhere gets the
//   removal, then (in view) the range reply that adds it where it is; an npc that moved gets its move (the client
//   takes it from wherever it shows it); a dead one gets a kill (no killer, no drop, no damage).
// A client never asks for one it was not sent (a step or a move of one it does not hold makes K ask, PLAYERRANGE and
// NPCRANGE): what it is sent is what it holds, or the answer it gets is the truth. Three more, the same ghosts' kin:
// - a step goes to the original's reach of the walker but 14, not 15, toward the walker's lower right: both clients
//   drop a player 15 away there, so one walking on that edge was dropped, stepped, asked for (K, PLAYERRANGE), added
//   and dropped again, step after step;
// - an item picked up is removed for each client within its item view (12) of the item's tile, as well as for those
//   near the picker (the original's reach), so none keeps it drawn;
// - an item the ground items' next quarter clears (PurgeGroundItemsInRange) is removed for each client within its
//   item view of it, before the new item that takes its index is shown: a client adds no item whose index it holds
//   [code: K Sys_items.cpp MapItems::AddItem, HasItem; 0.0.28 the same], so it drew the old item in place of the new.
// With it off every function returns at once and nothing is kept.
//
// The cost: a hash lookup per packet a client is sent that adds, moves or drops; per step, one lookup for each player
// on the map the original missed, and one pass over what the walker's own client holds (the players and the npcs of
// its map it was told of).
//
// New code, built with the units because it reads their player and npc.
#include <vcl.h>

#include "MainForm.h"
#include "Map.h"
#include "Mapcontrol.h"
#include "Npc.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Players.h"
#include "verity_port.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace verity::viewedge {

namespace {

// The client's directions as steps on the map (Walk_Execute: 0 down, 1 left, 2 up, 3 right).
constexpr int kStepX[4] = {0, -1, 0, 1};
constexpr int kStepY[4] = {1, 0, -1, 0};

// A client's view: `far` steps toward the lower right (the tile below and right of the viewer on both axes), `near`
// any other way, measured from the viewer (IsInViewRange(center, tile) in both clients).
struct ViewRange {
    int far;
    int near;
};
// [code: K Sys_players.cpp IsInViewRange: 14 and 12; Sys_npcs.cpp IsInViewRange: 15 and 12]
constexpr ViewRange kPlayersV03{14, 12};
constexpr ViewRange kNpcsV03{15, 12};
// [code: 0.0.28 Tmainform.h DEFINE_IS_IN_VIEW_RANGE, the players' and the npcs' alike: 14 and 11]
constexpr ViewRange kBoth0028{14, 11};
// A step's reach with the setting on: the original's (Server_InViewRangeReverse: 15 toward the walker's lower right
// of the viewer, 12 any other way) with the far side cut to the players' 14 of both clients above.
constexpr ViewRange kStepReach{14, 12};
// [code: K Sys_items.cpp MapItems::IsInViewRange; 0.0.28 Sys_items.cpp MapItems::IsInViewRange: 12 every way]
constexpr int kItemView = 12;

bool shows(const ViewRange& range, const Player* viewer, int x, int y)
{
    const int dx = x > viewer->x ? x - viewer->x : viewer->x - x;
    const int dy = y > viewer->y ? y - viewer->y : viewer->y - y;
    if (viewer->x < x && viewer->y < y) {
        return dx + dy <= range.far;
    }
    return dx + dy <= range.near;
}

bool showsPlayerAt(const Player* viewer, int x, int y)
{
    return shows(verity::port::ClientIsV03(viewer->socket) ? kPlayersV03 : kBoth0028, viewer, x, y);
}

bool showsNpcAt(const Player* viewer, int x, int y)
{
    return shows(verity::port::ClientIsV03(viewer->socket) ? kNpcsV03 : kBoth0028, viewer, x, y);
}

bool showsItemAt(const Player* viewer, int x, int y)
{
    return shows(ViewRange{kItemView, kItemView}, viewer, x, y);
}

// The step reaches the viewer: the viewer is within kStepReach of the walker, its far side toward the walker's lower
// right (the viewer up and to the left of it).
bool stepReaches(const Player* walker, const Player* viewer)
{
    const int dx = walker->x > viewer->x ? walker->x - viewer->x : viewer->x - walker->x;
    const int dy = walker->y > viewer->y ? walker->y - viewer->y : viewer->y - walker->y;
    if (viewer->x < walker->x && viewer->y < walker->y) {
        return dx + dy <= kStepReach.far;
    }
    return dx + dy <= kStepReach.near;
}

// Another player in the game on the same map.
bool otherOnMap(const Player* viewer, const Player* subject)
{
    return viewer != subject && viewer->player_id != subject->player_id && viewer->logged_in &&
           viewer->map_id == subject->map_id;
}

// One player or npc a client holds, where it holds it; an npc's record id too (an npc JUNK drops by it).
struct Held {
    int x;
    int y;
    int npc_id;
};

// What one client holds: the other players by id, the npcs of its map by index.
struct Shadow {
    std::unordered_map<int, Held> players;
    std::unordered_map<int, Held> npcs;
};

std::unordered_map<const Player*, Shadow>& shadows()
{
    static std::unordered_map<const Player*, Shadow> table;
    return table;
}

Shadow* shadowOf(const Player* viewer)
{
    auto& table = shadows();
    const auto found = table.find(viewer);
    return found == table.end() ? nullptr : &found->second;
}

// The client's tokens (Client::NextToken): the text to the next break, which it passes; empty past the end.
class Tokens {
public:
    Tokens(std::string_view text, char separator) : text_(text), separator_(separator) {}

    std::string_view next()
    {
        if (pos_ >= text_.size()) {
            return {};
        }
        const std::size_t end = text_.find(separator_, pos_);
        const std::size_t stop = end == std::string_view::npos ? text_.size() : end;
        const std::string_view token = text_.substr(pos_, stop - pos_);
        pos_ = end == std::string_view::npos ? text_.size() : end + 1;
        return token;
    }

    bool done() const { return pos_ >= text_.size(); }

private:
    std::string_view text_;
    char separator_;
    std::size_t pos_ = 0;
};

// Reads the client's numbers out of a packet as the client does.
class Reader {
public:
    explicit Reader(Packets* packets) : packets_(packets), break_(packets->EO_GetBreakByte(EO_BREAK_BYTE)) {}

    // the number of `width` bytes at `from` (0-based), or -1 past the end
    int at(std::string_view d, std::size_t from, std::size_t width) const
    {
        if (from + width > d.size()) {
            return -1;
        }
        return static_cast<int>(packets_->DecodeNumber(System::AnsiString(d.substr(from, width))));
    }

    char separator() const { return break_; }

private:
    Packets* packets_;
    char break_;
};

// npcs of 6 bytes each (the index, the id, x, y, the direction) from `from`: added to what the client holds; one it
// holds already K moves to the new tile (Npcs::AddNpc), 0.0.28 keeps where it was. With `packets` (an add, not a
// list that replaced what it held), 0.0.28 is first sent the move of one it holds on another tile, so the add is not
// lost on it.
void addNpcs(Packets* packets, const Reader& r, Shadow& s, Player* viewer, bool v03, std::string_view d,
             std::size_t from)
{
    for (std::size_t i = from; i + 6 <= d.size(); i += 6) {
        const int index = r.at(d, i, 1);
        const Held held{r.at(d, i + 3, 1), r.at(d, i + 4, 1), r.at(d, i + 1, 2)};
        const auto found = s.npcs.find(index);
        if (packets != nullptr && !v03 && found != s.npcs.end() &&
            (found->second.x != held.x || found->second.y != held.y)) {
            String move = packets->EO_EncodeNumber(index, 1);
            move.Insert(packets->EO_EncodeNumber(held.x, 1), move.Length() + 1);
            move.Insert(packets->EO_EncodeNumber(held.y, 1), move.Length() + 1);
            move.Insert(packets->EO_EncodeNumber(r.at(d, i + 5, 1), 1), move.Length() + 1);
            for (int k = 0; k < 3; ++k) {
                move.Insert(r.separator(), move.Length() + 1);
            }
            packets->Client_SendEncoded(viewer, AC_SET, OP_NPC, move); // moves the held one (Sent)
        }
        const auto [entry, added] = s.npcs.try_emplace(index, held);
        if (!added && v03) {
            entry->second = held;
        }
    }
}

// ParseNearbyEntities: the count, then a name and an avatar a player (added when the client does not hold it, with
// the avatar's x and y), then the npcs. With `packets` (an add, not a list that replaced what it held), a player the
// client holds on another tile is first sent its removal, so the add puts it where it is.
void addNearby(Packets* packets, const Reader& r, Shadow& s, Player* viewer, bool v03, std::string_view d)
{
    if (d.empty()) {
        return;
    }
    const int count = r.at(d, 0, 1);
    Tokens tokens(d, r.separator());
    tokens.next();
    for (int i = 0; i < count && !tokens.done(); ++i) {
        tokens.next();
        const std::string_view avatar = tokens.next();
        const int id = r.at(avatar, 0, 2);
        if (avatar.size() < 42 || id == viewer->player_id) {
            continue;
        }
        const Held held{r.at(avatar, 4, 2), r.at(avatar, 6, 2), 0};
        const auto found = s.players.find(id);
        if (packets != nullptr && found != s.players.end() &&
            (found->second.x != held.x || found->second.y != held.y)) {
            // drops the held one (Sent), and the client with it
            packets->Client_SendEncoded(viewer, AC_DELETE, OP_PLAYER, packets->EO_EncodeNumber(id, 2));
        }
        s.players.try_emplace(id, held);
    }
    addNpcs(packets, r, s, viewer, v03, tokens.next(), 0);
}

// What is after the welcome's 12th break: the refresh's list (Packets.cpp's welcome; the clients read the code, the
// join message, 8 news lines, the inventory and the spells as tokens first).
std::string_view afterWelcomeTokens(std::string_view d, char separator)
{
    std::size_t pos = 0;
    for (int i = 0; i < 12; ++i) {
        const std::size_t end = d.find(separator, pos);
        if (end == std::string_view::npos) {
            return {};
        }
        pos = end + 1;
    }
    return d.substr(pos);
}

// Drops the shadows of players no longer in the game.
void sweep(Packets* packets)
{
    std::unordered_set<const Player*> present(packets->players->players.begin(), packets->players->players.end());
    std::erase_if(shadows(), [&present](const auto& entry) { return present.count(entry.first) == 0; });
}

// The direction of a step from (x, y) to the tile next to it, or -1.
int directionOf(int from_x, int from_y, int to_x, int to_y)
{
    for (int d = 0; d < 4; ++d) {
        if (from_x + kStepX[d] == to_x && from_y + kStepY[d] == to_y) {
            return d;
        }
    }
    return -1;
}

const Npc* npcAt(MapContainer* maps, int map_id, int index)
{
    if (map_id < 1 || static_cast<int>(maps->maps.size()) < map_id) {
        return nullptr;
    }
    const auto& list = maps->maps[map_id - 1].npc_list;
    if (index >= 1 && index <= static_cast<int>(list.size()) && list[index - 1]->index == index) {
        return list[index - 1];
    }
    for (const Npc* npc : list) {
        if (npc->index == index) {
            return npc;
        }
    }
    return nullptr;
}

// Each player and npc `viewer`'s client holds on a tile in its view that is not there on the server is put right.
void reconcile(Packets* packets, Player* viewer)
{
    Shadow* s = shadowOf(viewer);
    if (s == nullptr) {
        return;
    }
    std::vector<std::pair<int, Held>> players;
    for (const auto& [id, held] : s->players) {
        if (!showsPlayerAt(viewer, held.x, held.y)) {
            continue;
        }
        const Player* other = packets->players->GetById(id);
        if (other == nullptr || !other->logged_in || other->map_id != viewer->map_id || other->x != held.x ||
            other->y != held.y) {
            players.emplace_back(id, held);
        }
    }
    std::vector<std::pair<int, Held>> npcs;
    for (const auto& [index, held] : s->npcs) {
        if (!showsNpcAt(viewer, held.x, held.y)) {
            continue;
        }
        const Npc* npc = npcAt(packets->map_control, viewer->map_id, index);
        if (npc == nullptr || !npc->alive || npc->x != held.x || npc->y != held.y) {
            npcs.emplace_back(index, held);
        }
    }
    // the sends below change the shadow (Sent), so they come after the walk over it
    for (const auto& [id, held] : players) {
        Player* other = packets->players->GetById(id);
        const bool there = other != nullptr && other->logged_in && other->map_id == viewer->map_id;
        const int direction = there ? directionOf(held.x, held.y, other->x, other->y) : -1;
        if (direction >= 0) {
            String walk = packets->EO_EncodeNumber(id, 2);
            walk.Insert(packets->EO_EncodeNumber(direction, 1), walk.Length() + 1);
            walk.Insert(packets->EO_EncodeNumber(other->x, 1), walk.Length() + 1);
            walk.Insert(packets->EO_EncodeNumber(other->y, 1), walk.Length() + 1);
            packets->Client_SendEncoded(viewer, AC_SET, OP_MOVE, walk);
            continue;
        }
        packets->Client_SendEncoded(viewer, AC_DELETE, OP_PLAYER, packets->EO_EncodeNumber(id, 2));
        if (there && showsPlayerAt(viewer, other->x, other->y)) {
            // as the PLAYERRANGE reply: the count, a break, the avatar
            String add = packets->EO_EncodeNumber(1, 1);
            add.Insert(packets->EO_GetBreakByte(EO_BREAK_BYTE), add.Length() + 1);
            add.Insert(verity::v03::ShownAvatar(packets, viewer, packets->Player_SerializeAvatar(other, -1)),
                       add.Length() + 1);
            packets->Client_SendEncoded(viewer, AC_RESULT, OP_RANGE, add);
        }
    }
    const char separator = packets->EO_GetBreakByte(EO_BREAK_BYTE);
    for (const auto& [index, held] : npcs) {
        const Npc* npc = npcAt(packets->map_control, viewer->map_id, index);
        if (npc == nullptr || !npc->alive) {
            // a kill as the swing's: no killer (0), no direction, the index, no drop (its uid, item, x, y, amount),
            // no damage
            String kill = packets->EO_EncodeNumber(0, 2);
            kill.Insert(packets->EO_EncodeNumber(0, 1), kill.Length() + 1);
            kill.Insert(packets->EO_EncodeNumber(index, 2), kill.Length() + 1);
            kill.Insert(packets->EO_EncodeNumber(0, 2), kill.Length() + 1);
            kill.Insert(packets->EO_EncodeNumber(0, 2), kill.Length() + 1);
            kill.Insert(packets->EO_EncodeNumber(0, 1), kill.Length() + 1);
            kill.Insert(packets->EO_EncodeNumber(0, 1), kill.Length() + 1);
            kill.Insert(packets->EO_EncodeNumber(0, 4), kill.Length() + 1);
            kill.Insert(packets->EO_EncodeNumber(0, 3), kill.Length() + 1);
            packets->Client_SendEncoded(viewer, AC_HIT, OP_NPC, kill);
            continue;
        }
        // its move, as the npc tick's (the index, x, y, the direction), with the tick's other three lists empty
        String move = packets->EO_EncodeNumber(index, 1);
        move.Insert(packets->EO_EncodeNumber(npc->x, 1), move.Length() + 1);
        move.Insert(packets->EO_EncodeNumber(npc->y, 1), move.Length() + 1);
        move.Insert(packets->EO_EncodeNumber(npc->direction, 1), move.Length() + 1);
        for (int i = 0; i < 3; ++i) {
            move.Insert(separator, move.Length() + 1);
        }
        packets->Client_SendEncoded(viewer, AC_SET, OP_NPC, move);
    }
}

} // namespace

void Sent(Packets* packets, Player* player, unsigned char action, unsigned char family, const System::AnsiString& data)
{
    if (!verity::port::ViewEdgeUpdates()) {
        return;
    }
    const std::string_view d = data.view();
    const Reader r(packets);
    const bool v03 = verity::port::ClientIsV03(player->socket);
    if (family == OP_PLAY && action == AC_RESULT) {
        if (r.at(d, 0, 2) != WelcomeCode_EnterGame) {
            return;
        }
        sweep(packets);
        Shadow& s = shadows()[player];
        s = Shadow{};
        addNearby(nullptr, r, s, player, v03, afterWelcomeTokens(d, r.separator()));
        return;
    }
    if (family == OP_REFRESH && action == AC_RESULT) {
        Shadow& s = shadows()[player];
        s = Shadow{};
        addNearby(nullptr, r, s, player, v03, d);
        return;
    }
    if (family == OP_MAP && action == AC_UPDATE) {
        // a warp's arrival: kind 1 (0.0.28 keeps its npcs) the list from byte 2, kind 2 (the server's) from byte 5
        const int kind = r.at(d, 0, 1);
        Shadow& s = shadows()[player];
        s.players.clear();
        if (kind == 2 || v03) {
            s.npcs.clear();
        }
        addNearby(nullptr, r, s, player, v03, d.substr(std::min<std::size_t>(d.size(), kind == 2 ? 4 : 1)));
        return;
    }
    Shadow* s = shadowOf(player);
    if (s == nullptr) {
        return;
    }
    if (family == OP_MAP && action == AC_NEW) {
        s->npcs.clear();
    } else if ((family == OP_RANGE && action == AC_RESULT) || (family == OP_PLAYERS && action == AC_UPDATE)) {
        addNearby(packets, r, *s, player, v03, d);
    } else if (family == OP_NPC && action == AC_UPDATE) {
        const int count = r.at(d, 0, 1);
        addNpcs(packets, r, *s, player, v03,
                d.substr(0, std::min<std::size_t>(d.size(), 1 + 6 * static_cast<std::size_t>(count > 0 ? count : 0))),
                1);
    } else if (family == OP_MOVE && action == AC_SET) {
        const auto held = s->players.find(r.at(d, 0, 2));
        if (held != s->players.end()) {
            held->second.x = r.at(d, 3, 1);
            held->second.y = r.at(d, 4, 1);
        }
    } else if ((family == OP_PLAYER || family == OP_PLAYERS) && action == AC_DELETE) {
        s->players.erase(r.at(d, 0, 2));
    } else if (family == OP_NPC && action == AC_SET) {
        Tokens tokens(d, r.separator());
        const std::string_view moves = tokens.next();
        for (std::size_t i = 0; i + 4 <= moves.size(); i += 4) {
            const auto held = s->npcs.find(r.at(moves, i, 1));
            if (held != s->npcs.end()) {
                held->second.x = r.at(moves, i + 1, 1);
                held->second.y = r.at(moves, i + 2, 1);
            }
        }
    } else if (family == OP_NPC && (action == AC_HIT || action == AC_CONFIRM)) {
        s->npcs.erase(r.at(d, 3, 2));
    } else if (family == OP_M_NPC && (action == AC_HIT || action == AC_CONFIRM)) {
        s->npcs.erase(r.at(d, 5, 2));
    } else if (family == OP_NPC && action == AC_JUNK) {
        const int id = r.at(d, 0, 2);
        std::erase_if(s->npcs, [id](const auto& entry) { return entry.second.npc_id == id; });
    }
}

void StepLeftView(Packets* packets, Player* walker, int direction, const System::AnsiString& walk)
{
    if (!verity::port::ViewEdgeUpdates() || direction < 0 || direction > 3) {
        return;
    }
    for (Player* viewer : packets->players->players) {
        if (!otherOnMap(viewer, walker)) {
            continue;
        }
        // the step's broadcast reached it (BroadcastStep)
        if (stepReaches(walker, viewer)) {
            continue;
        }
        const Shadow* s = shadowOf(viewer);
        if (s == nullptr) {
            continue;
        }
        const auto held = s->players.find(walker->player_id);
        if (held != s->players.end() && showsPlayerAt(viewer, held->second.x, held->second.y)) {
            packets->Client_SendEncoded(viewer, AC_SET, OP_MOVE, walk);
        }
    }
    // the walker's own view moved: what its client holds in it is put right
    reconcile(packets, walker);
}

bool NpcLeftView(const Player* viewer, const Npc* npc)
{
    if (!verity::port::ViewEdgeUpdates()) {
        return false;
    }
    const Shadow* s = shadowOf(viewer);
    if (s == nullptr) {
        return false;
    }
    const auto held = s->npcs.find(npc->index);
    if (held == s->npcs.end() || (held->second.x == npc->x && held->second.y == npc->y)) {
        return false;
    }
    return showsNpcAt(viewer, held->second.x, held->second.y);
}

void KillSeen(Packets* packets, Player* attacker, const Npc* npc, bool spell, unsigned char action,
              unsigned char family, const System::AnsiString& data)
{
    if (!verity::port::ViewEdgeUpdates()) {
        return;
    }
    for (Player* viewer : packets->players->players) {
        if (!otherOnMap(viewer, attacker)) {
            continue;
        }
        // the original's broadcast reached it: Server_BroadcastNearTile from the npc's tile for a spell,
        // Server_BroadcastNearby from the attacker for a swing
        const bool reached =
            spell ? packets->Server_InViewRange(npc->x, npc->y, viewer->x, viewer->y) != 0
                  : packets->Server_InViewRangeReverse(attacker->x, attacker->y, viewer->x, viewer->y) != 0;
        if (reached) {
            continue;
        }
        const Shadow* s = shadowOf(viewer);
        if (s == nullptr) {
            continue;
        }
        const auto held = s->npcs.find(npc->index);
        if (held != s->npcs.end() && showsNpcAt(viewer, held->second.x, held->second.y)) {
            packets->Client_SendEncoded(viewer, action, family, data);
        }
    }
}

bool BroadcastStep(Packets* packets, Player* walker, const System::AnsiString& walk)
{
    if (!verity::port::ViewEdgeUpdates()) {
        return false;
    }
    for (Player* viewer : packets->players->players) {
        if (otherOnMap(viewer, walker) && stepReaches(walker, viewer)) {
            packets->Client_SendEncoded(viewer, AC_SET, OP_MOVE, walk);
        }
    }
    return true;
}

void ItemGone(Packets* packets, Player* picker, int x, int y, const System::AnsiString& data)
{
    if (!verity::port::ViewEdgeUpdates()) {
        return;
    }
    for (Player* viewer : packets->players->players) {
        // the original's broadcast (Server_BroadcastNearby from the picker) reached it
        if (!otherOnMap(viewer, picker) ||
            packets->Server_InViewRangeReverse(picker->x, picker->y, viewer->x, viewer->y) != 0) {
            continue;
        }
        if (showsItemAt(viewer, x, y)) {
            packets->Client_SendEncoded(viewer, AC_DELETE, OP_ITEM, data);
        }
    }
}

void ItemPurged(int map_id, int index, int x, int y)
{
    if (!verity::port::ViewEdgeUpdates()) {
        return;
    }
    Packets* packets = GUI->server_ctrl;
    for (Player* viewer : packets->players->players) {
        if (viewer->logged_in && viewer->map_id == map_id && showsItemAt(viewer, x, y)) {
            packets->Client_SendEncoded(viewer, AC_DELETE, OP_ITEM, packets->EO_EncodeNumber(index, 2));
        }
    }
}

} // namespace verity::viewedge
