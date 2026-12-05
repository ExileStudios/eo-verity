// [server] view_edge_updates in the in-process world (A-VIEWEDGE): a player or an npc that leaves a client's view is
// never left drawn there. Each viewer's client is simulated from the packets it receives, by the client's own rules
// [code: K Packetproces.cpp, Sys_players.cpp, Sys_npcs.cpp, Mapprotection.cpp; 0.0.28 the same units]:
// - a refresh and a warp's map update replace the list; a range reply, an arrival and an npc's appearance add one it
//   does not hold (K moves an npc it holds to the appearance's tile; 0.0.28 keeps its own);
// - a step or an npc's move moves one it holds; one it does not hold it asks for (PLAYERRANGE, NPCRANGE), as it asks
//   for the ones its own step's reply lists that it lacks (RANGE);
// - a removal drops a player, a kill an npc;
// - its cleanup pass, which runs a few times a second, drops what is out of its view around its own player, after a
//   grace: a player once it was out for 4 more passes (both clients), an npc at once (K) or after 6 more (0.0.28); one
//   back in view before that is kept, where it was [RemoveExpiredPlayers, RemoveExpiredNpcs, IsInViewRange];
// - its own step moves its view at once, before the server has the step (MapController's scroll).
// The check: everything a client draws (holds in its view) is where the server has it, alive.
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Map.h"
#include "Mapcontrol.h"
#include "Npc.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Players.h"
#include "Settings.h"
#include "Shopvalues.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace verity::test {
namespace {

constexpr int kDown = 0;
constexpr int kLeft = 1;
constexpr int kUp = 2;
constexpr int kRight = 3;

// The viewers stand here, in the middle of a 60 by 60 map.
constexpr int kCenter = 30;

int at(const std::string& d, std::size_t from, std::size_t width)
{
    return from + width <= d.size() ? static_cast<int>(eo::DecodeNumber(d.substr(from, width))) : -1;
}

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

const std::string kBreakText(1, static_cast<char>(eo::kBreak));

struct Tile {
    int x = 0;
    int y = 0;
    bool operator==(const Tile&) const = default;
};

std::string Text(const Tile& t)
{
    return "(" + std::to_string(t.x) + "," + std::to_string(t.y) + ")";
}

// gtest prints a Tile as its spot
void PrintTo(const Tile& t, std::ostream* out)
{
    *out << Text(t);
}

Tile Next(Tile t, int direction)
{
    return {t.x + kStepX[direction], t.y + kStepY[direction]};
}

// A client's view range: `far` steps toward its lower right, `near` any other way, from its own player.
struct Range {
    int far;
    int near;
};

bool InView(const Range& range, const Tile& center, const Tile& tile)
{
    const int dx = tile.x > center.x ? tile.x - center.x : center.x - tile.x;
    const int dy = tile.y > center.y ? tile.y - center.y : center.y - tile.y;
    if (center.x < tile.x && center.y < tile.y) {
        return dx + dy <= range.far;
    }
    return dx + dy <= range.near;
}

// The client's tokens (Client::NextToken): the text to the next break, which it passes; empty past the end.
class Tokens {
public:
    explicit Tokens(const std::string& text) : text_(text) {}

    std::string Next()
    {
        if (pos_ >= text_.size()) {
            return {};
        }
        const std::size_t end = text_.find(static_cast<char>(eo::kBreak), pos_);
        const std::size_t stop = end == std::string::npos ? text_.size() : end;
        std::string token = text_.substr(pos_, stop - pos_);
        pos_ = end == std::string::npos ? text_.size() : end + 1;
        return token;
    }

    bool Done() const { return pos_ >= text_.size(); }

private:
    const std::string& text_;
    std::size_t pos_ = 0;
};

// One player or npc a client holds: where it was last told, and its cleanup grace.
struct Held {
    Tile tile;
    int npcId = 0;
    bool out = false;
    int countdown = 0;
};

// What one client holds: the other players and the npcs, by id and index.
class SimClient {
public:
    SimClient(InGame& self, bool v03, Tile at)
        : self_(self), v03_(v03), players_(v03 ? Range{14, 12} : Range{14, 11}),
          npcs_(v03 ? Range{15, 12} : Range{14, 11}), npcGrace_(v03 ? 0 : 6), center_(at)
    {
    }

    // F12: the refresh's list replaces what the client holds; then a cleanup pass.
    void Refresh()
    {
        self_.client->send(OP_REFRESH, AC_REQUEST, kBreakText);
        Receive();
        Pass();
    }

    // Every packet that came for the client, in order (and the answers to what it asked for).
    void Receive()
    {
        for (auto got = self_.client->next(0); got; got = self_.client->next(0)) {
            Apply(*got);
        }
    }

    // Packets the test already took from the client's connection, then any that came since.
    void Take(const std::vector<Packet>& got)
    {
        for (const Packet& p : got) {
            Apply(p);
        }
        Receive();
    }

    // The client's cleanup pass, `times` times.
    void Pass(int times = 1)
    {
        for (int i = 0; i < times; ++i) {
            Cull(players, players_, kPlayerGrace);
            Cull(npcs, npcs_, npcGrace_);
        }
    }

    // Receive, then enough passes for every grace to run out: what the client holds once it dropped all it is out of
    // view of.
    void Absorb()
    {
        Receive();
        Pass(8);
    }

    // The client's own step, its two halves apart: Begin moves its view (as the client does when it sends the
    // step), Land is the server taking the step.
    void Begin(int direction)
    {
        Receive();
        from_ = center_;
        direction_ = direction;
        center_ = Next(center_, direction);
    }

    void Land(World& world) { Take(Step(world, self_, direction_, from_.x, from_.y)); }

    void Walk(World& world, int direction)
    {
        Begin(direction);
        Land(world);
    }

    bool Holds(const InGame& other) const { return players.count(other.client->playerId) != 0; }

    // What the client draws (holds in its view) that is not where the server has it, or not there at all; and a
    // player it holds out of view that the server has in view (drawn nowhere: the client asks for no player it holds).
    std::vector<std::string> Wrong(World& world) const
    {
        std::vector<std::string> wrong;
        for (const auto& [id, held] : players) {
            const Player* p = world.gui().players->GetById(id);
            if (!InView(players_, center_, held.tile)) {
                if (p != nullptr && p->logged_in && p->map_id == 1 && InView(players_, center_, Tile{p->x, p->y})) {
                    wrong.push_back(std::string(p->name.c_str()) + " held at " + Text(held.tile) +
                                    ", drawn nowhere; the server has it at " + Text(Tile{p->x, p->y}));
                }
                continue;
            }
            if (p == nullptr || !p->logged_in || p->map_id != 1) {
                wrong.push_back("player " + std::to_string(id) + " at " + Text(held.tile) + ", not on the map");
            } else if (!(held.tile == Tile{p->x, p->y})) {
                wrong.push_back(std::string(p->name.c_str()) + " at " + Text(held.tile) + ", the server at " +
                                Text(Tile{p->x, p->y}));
            }
        }
        const auto& list = world.gui().map_control->maps[0].npc_list;
        for (const auto& [index, held] : npcs) {
            if (!InView(npcs_, center_, held.tile)) {
                continue;
            }
            const Npc* npc = index >= 1 && index <= static_cast<int>(list.size()) ? list[index - 1] : nullptr;
            if (npc == nullptr || !npc->alive) {
                wrong.push_back("npc " + std::to_string(index) + " at " + Text(held.tile) + ", which is dead");
            } else if (!(held.tile == Tile{npc->x, npc->y})) {
                wrong.push_back("npc " + std::to_string(index) + " at " + Text(held.tile) + ", the server at " +
                                Text(Tile{npc->x, npc->y}));
            }
        }
        return wrong;
    }

    // Everything drawn is where the server has it; `what` names the moment for a failure.
    void Check(World& world, const std::string& what) const
    {
        for (const std::string& w : Wrong(world)) {
            ADD_FAILURE() << what << ": " << self_.name << " draws " << w;
        }
    }

    std::map<int, Held> players; // NOLINT(misc-non-private-member-variables-in-classes)
    std::map<int, Held> npcs;    // NOLINT(misc-non-private-member-variables-in-classes)
    int asks = 0;                // NOLINT(misc-non-private-member-variables-in-classes): what it asked for so far

private:
    static constexpr int kPlayerGrace = 4;

    void Ask(int family, const std::string& data)
    {
        ++asks;
        self_.client->sendAtOnce(family, AC_REQUEST, data);
    }

    // ParseNearbyEntities: the count, then a name and an avatar a player, then the npcs (6 bytes each).
    void Parse(const std::string& d)
    {
        if (d.empty()) {
            return;
        }
        const int count = at(d, 0, 1);
        Tokens tokens(d);
        tokens.Next();
        for (int i = 0; i < count && !tokens.Done(); ++i) {
            tokens.Next();
            const std::string avatar = tokens.Next();
            const int id = at(avatar, 0, 2);
            if (avatar.size() >= 42 && id != self_.client->playerId && players.count(id) == 0) {
                players[id] = Held{{at(avatar, 4, 2), at(avatar, 6, 2)}};
            }
        }
        AddNpcs(tokens.Next(), 0);
    }

    // npcs of 6 bytes each (the index, the id, x, y, the direction), from `from`
    void AddNpcs(const std::string& d, std::size_t from)
    {
        for (std::size_t i = from; i + 6 <= d.size(); i += 6) {
            const int index = at(d, i, 1);
            const Held held{{at(d, i + 3, 1), at(d, i + 4, 1)}, at(d, i + 1, 2)};
            const auto found = npcs.find(index);
            if (found == npcs.end()) {
                npcs[index] = held;
            } else if (v03_) {
                found->second = held; // K moves the npc it holds; 0.0.28 keeps its own
            }
        }
    }

    void Apply(const Packet& p)
    {
        const std::string& d = p.data;
        if (p.family == OP_REFRESH && p.action == AC_RESULT) {
            players.clear();
            npcs.clear();
            Parse(d);
        } else if (p.family == OP_MAP && p.action == AC_UPDATE) {
            const int kind = at(d, 0, 1);
            players.clear();
            if (kind == 2 || v03_) {
                npcs.clear();
            }
            Parse(d.substr(kind == 2 ? 4 : 1));
        } else if ((p.family == OP_RANGE && p.action == AC_RESULT) ||
                   (p.family == OP_PLAYERS && p.action == AC_UPDATE)) {
            Parse(d);
        } else if (p.family == OP_NPC && p.action == AC_UPDATE) {
            const std::size_t count = static_cast<std::size_t>(std::max(0, at(d, 0, 1)));
            AddNpcs(d.substr(0, std::min(d.size(), 1 + 6 * count)), 1);
        } else if (p.family == OP_MOVE && p.action == AC_SET) {
            const auto held = players.find(at(d, 0, 2));
            if (held != players.end()) {
                held->second.tile = {at(d, 3, 1), at(d, 4, 1)};
            } else {
                Ask(OP_PLAYERRANGE, d.substr(0, 2));
            }
        } else if (p.family == OP_MOVE && p.action == AC_RESULT) {
            Tokens tokens(d);
            const std::string ids = tokens.Next();
            const std::string indexes = tokens.Next();
            std::string missing;
            for (std::size_t i = 0; i + 2 <= ids.size(); i += 2) {
                missing += players.count(at(ids, i, 2)) == 0 ? ids.substr(i, 2) : "";
            }
            missing += kBreakText;
            for (std::size_t i = 0; i < indexes.size(); ++i) {
                missing += npcs.count(at(indexes, i, 1)) == 0 ? indexes.substr(i, 1) : "";
            }
            if (missing.size() > 1) {
                Ask(OP_RANGE, missing);
            }
        } else if ((p.family == OP_PLAYER || p.family == OP_PLAYERS) && p.action == AC_DELETE) {
            players.erase(at(d, 0, 2));
        } else if (p.family == OP_NPC && p.action == AC_SET) {
            Tokens tokens(d);
            const std::string moves = tokens.Next();
            const std::string attacks = tokens.Next();
            for (std::size_t i = 0; i + 4 <= moves.size(); i += 4) {
                const auto held = npcs.find(at(moves, i, 1));
                if (held != npcs.end()) {
                    held->second.tile = {at(moves, i + 1, 1), at(moves, i + 2, 1)};
                } else {
                    Ask(OP_NPCRANGE, n(1, 1) + kBreakText + moves.substr(i, 1));
                }
            }
            for (std::size_t i = 0; i + 9 <= attacks.size(); i += 9) {
                if (npcs.count(at(attacks, i, 1)) == 0) {
                    Ask(OP_NPCRANGE, n(1, 1) + kBreakText + attacks.substr(i, 1));
                }
            }
        } else if (p.family == OP_NPC && (p.action == AC_HIT || p.action == AC_CONFIRM)) {
            npcs.erase(at(d, 3, 2));
        } else if (p.family == OP_M_NPC && (p.action == AC_HIT || p.action == AC_CONFIRM)) {
            npcs.erase(at(d, 5, 2));
        } else if (p.family == OP_NPC && p.action == AC_JUNK) {
            const int id = at(d, 0, 2);
            std::erase_if(npcs, [id](const auto& held) { return held.second.npcId == id; });
        }
    }

    void Cull(std::map<int, Held>& held, const Range& range, int grace) const
    {
        for (auto it = held.begin(); it != held.end();) {
            Held& h = it->second;
            if (InView(range, center_, h.tile)) {
                h.out = false;
                ++it;
            } else if (grace == 0) {
                it = held.erase(it);
            } else if (!h.out) {
                h.out = true;
                h.countdown = grace;
                ++it;
            } else if (--h.countdown <= 0) {
                it = held.erase(it);
            } else {
                ++it;
            }
        }
    }

    InGame& self_;
    bool v03_;
    Range players_;
    Range npcs_;
    int npcGrace_;
    Tile center_;
    Tile from_;
    int direction_ = 0;
};

World::Options Options(bool on)
{
    World::Options o;
    o.clients.v0329 = true; // the 0.3.29K client and the 0.0.28 one, side by side
    o.viewEdgeUpdates = on;
    o.data.maps[1].width = 60;
    o.data.maps[1].height = 60;
    return o;
}

std::map<std::string, std::string> At(Tile t, std::map<std::string, std::string> more = {})
{
    more["nav_map"] = "1";
    more["nav_x"] = std::to_string(t.x);
    more["nav_y"] = std::to_string(t.y);
    return more;
}

// The two viewers on the middle tile: a 0.3.29K client and a 0.0.28 one.
struct Viewers {
    InGame k;
    InGame old;
};

Viewers JoinViewers(World& world, Tile at = {kCenter, kCenter})
{
    return {Join(world, "vk", At(at), 0, 3, 29), Join(world, "vold", At(at))};
}

// One viewer, of the 0.3.29K client or the 0.0.28 one.
InGame JoinViewer(World& world, bool v03, Tile at = {kCenter, kCenter})
{
    return v03 ? Join(world, "vk", At(at), 0, 3, 29) : Join(world, "vold", At(at));
}

const char* ClientName(bool v03)
{
    return v03 ? "K" : "0.0.28";
}

// One way out of the view: a walker (or an npc) starts on `start`, inside the 0.3.29K client's view, and goes
// `direction`, away from the viewers.
struct Way {
    const char* name;
    Tile start;
    int direction;
};

// The eight ways out, each from the edge of the 0.3.29K client's view of a player: 12 steps away, or 14 toward the
// lower right.
const std::vector<Way>& PlayerWays()
{
    static const std::vector<Way> ways{{"up", {30, 18}, kUp},         {"down", {30, 42}, kDown},
                                       {"left", {18, 30}, kLeft},     {"right", {42, 30}, kRight},
                                       {"upleft", {24, 24}, kUp},     {"upright", {36, 24}, kRight},
                                       {"downleft", {24, 36}, kLeft}, {"downright", {37, 37}, kRight}};
    return ways;
}

std::string Hexes(const std::vector<Packet>& packets)
{
    std::string out;
    for (const Packet& p : packets) {
        // a ping's value is drawn at random (Connection_Ping): only its place counts
        const bool ping = p.family == OP_SECURITY && p.action == AC_SET;
        out +=
            std::to_string(p.family) + "/" + std::to_string(p.action) + ":" + (ping ? "ping" : eo::Hex(p.data)) + " ";
    }
    return out;
}

// A label of letters only (a name takes no digits): the prefix, then the i-th letter.
std::string Label(const char* prefix, std::size_t i)
{
    return std::string(prefix) + static_cast<char>('a' + i);
}

std::string Lines(const std::vector<std::string>& lines)
{
    std::string out;
    for (const std::string& line : lines) {
        out += "\n  " + line;
    }
    return out;
}

// A case run with the setting off and on, for one client: off, the original leaves something drawn where it is not
// (the case is real); on, nothing.
template <typename Run> void RealOffFixedOn(const char* what, bool v03, Run run)
{
    const std::vector<std::string> off = run(false, v03);
    EXPECT_FALSE(off.empty()) << what << ", " << ClientName(v03) << ": the original draws nothing wrong";
    const std::vector<std::string> on = run(true, v03);
    EXPECT_TRUE(on.empty()) << what << ", " << ClientName(v03) << ", on:" << Lines(on);
}

// Eight walkers on the edge of the viewers' view, then each in turn walks three steps out of it while the viewers
// stand still. Returns the 0.0.28 viewer's packets, in order, and how many times the K viewer held a walker where it
// was not.
struct Walked {
    std::string oldPackets;
    int wrongK = 0;
};

Walked WalkOutOfView(bool on)
{
    World world(Options(on));
    Viewers v = JoinViewers(world);
    std::vector<InGame> walkers;
    for (const Way& way : PlayerWays()) {
        walkers.push_back(Join(world, Label("w", walkers.size()), At(way.start)));
    }
    SimClient k(v.k, true, {kCenter, kCenter});
    std::vector<Packet> oldGot;
    k.Refresh();
    for (auto got = v.old.client->next(0); got; got = v.old.client->next(0)) {
        oldGot.push_back(*got);
    }
    EXPECT_EQ(k.players.size(), PlayerWays().size() + 1)
        << "the K viewer starts with every walker and the other viewer";
    Walked result;
    for (std::size_t i = 0; i < walkers.size(); ++i) {
        Tile tile = PlayerWays()[i].start;
        for (int step = 1; step <= 3; ++step) {
            Step(world, walkers[i], PlayerWays()[i].direction, tile.x, tile.y);
            tile = Next(tile, PlayerWays()[i].direction);
            k.Absorb();
            for (auto got = v.old.client->next(0); got; got = v.old.client->next(0)) {
                oldGot.push_back(*got);
            }
            const auto held = k.players.find(walkers[i].client->playerId);
            if (held != k.players.end() && !(held->second.tile == tile)) {
                ++result.wrongK;
            }
        }
    }
    result.oldPackets = Hexes(oldGot);
    return result;
}

// --- players ---

TEST(WorldViewEdge, AWalkerLeavingAStillViewerInEachOfTheEightWaysIsDropped)
{
    World world(Options(true));
    Viewers v = JoinViewers(world);
    std::vector<InGame> walkers;
    for (const Way& way : PlayerWays()) {
        walkers.push_back(Join(world, Label("w", walkers.size()), At(way.start)));
    }
    SimClient k(v.k, true, {kCenter, kCenter});
    SimClient old(v.old, false, {kCenter, kCenter});
    k.Refresh();
    old.Refresh();
    ASSERT_EQ(k.players.size(), PlayerWays().size() + 1) << "the K viewer starts with every walker and the other one";
    for (std::size_t i = 0; i < walkers.size(); ++i) {
        const Way& way = PlayerWays()[i];
        Tile tile = way.start;
        for (int step = 1; step <= 3; ++step) {
            Step(world, walkers[i], way.direction, tile.x, tile.y);
            tile = Next(tile, way.direction);
            k.Absorb();
            old.Absorb();
            const std::string what = std::string(way.name) + ", step " + std::to_string(step);
            k.Check(world, what);
            old.Check(world, what);
        }
        EXPECT_FALSE(k.Holds(walkers[i])) << way.name << ": out of view, dropped";
    }
    // F12 changes nothing: what the clients held is what the server has
    const std::size_t heldK = k.players.size();
    k.Refresh();
    EXPECT_EQ(k.players.size(), heldK);
}

TEST(WorldViewEdge, AViewerWalkingTowardTheSpotAWalkerLeftNeverSeesItThere)
{
    World world(Options(true));
    Viewers v = JoinViewers(world);
    InGame walker = Join(world, "wup", At({30, 18}));
    SimClient k(v.k, true, {kCenter, kCenter});
    k.Refresh();
    ASSERT_TRUE(k.Holds(walker));
    // the walker leaves, two steps up, while the viewer stands
    Step(world, walker, kUp, 30, 18);
    Step(world, walker, kUp, 30, 17);
    k.Absorb();
    k.Check(world, "after the walker left");
    // the viewer walks up toward (30, 18), the walker's last tile in its view
    for (int step = 1; step <= 4; ++step) {
        k.Walk(world, kUp);
        k.Absorb();
        k.Check(world, "the viewer's step " + std::to_string(step));
    }
}

TEST(WorldViewEdge, OffTheOriginalLeavesTheWalkerDrawnAndTheZeroZeroViewerGetsTheSamePackets)
{
    const Walked off = WalkOutOfView(false);
    const Walked on = WalkOutOfView(true);
    EXPECT_GT(off.wrongK, 0) << "the original: a walker that left the K client's view stays drawn where it left";
    EXPECT_EQ(on.wrongK, 0);
    EXPECT_EQ(on.oldPackets, off.oldPackets) << "the 0.0.28 client's own view is a step inside the server's: the same "
                                                "packets, byte for byte, on or off";
}

// The viewer steps two away from a walker it shows (11 up), a cleanup pass a step, so the walker is out of its view
// and in its grace; the walker steps on, out of the server's reach of the viewer; the viewer steps back before the
// grace ends.
std::vector<std::string> StepAwayAndBack(bool on, bool v03)
{
    World world(Options(on));
    InGame viewer = JoinViewer(world, v03);
    InGame walker = Join(world, "wup", At({30, 19}));
    SimClient c(viewer, v03, {kCenter, kCenter});
    c.Refresh();
    EXPECT_TRUE(c.Holds(walker)) << "11 up: the client shows the walker";
    for (int step = 0; step < 2; ++step) {
        c.Walk(world, kDown);
        c.Pass();
    }
    EXPECT_TRUE(c.Holds(walker)) << "13 away: out of view, in the grace";
    Step(world, walker, kUp, 30, 19); // to (30, 18): 14 from the viewer, past the server's 12
    c.Receive();
    c.Pass();
    for (int step = 0; step < 2; ++step) {
        c.Walk(world, kUp);
        c.Pass();
    }
    return c.Wrong(world);
}

TEST(WorldViewEdge, AViewerBackWithinTheCleanupGraceNeverKeepsAWalkerWhereItWas)
{
    RealOffFixedOn("back within the grace", true, StepAwayAndBack);
    RealOffFixedOn("back within the grace", false, StepAwayAndBack);
}

// The viewer's step is in flight: its client already shows the view from the next tile, where a walker it holds
// (listed by the server's wider reach, kept in its grace) is in view; the walker steps out of the server's reach of
// the viewer's old tile; then the server takes the viewer's step. K: the walker 15 to the lower right (the K client's
// view of a player is 14), both going right. 0.0.28: 12 up (its view is 11), both going up.
std::vector<std::string> StepInFlight(bool on, bool v03)
{
    World world(Options(on));
    InGame viewer = JoinViewer(world, v03);
    const Tile start = v03 ? Tile{38, 37} : Tile{30, 18};
    const int direction = v03 ? kRight : kUp;
    InGame walker = Join(world, "wedge", At(start));
    SimClient c(viewer, v03, {kCenter, kCenter});
    c.Refresh();
    EXPECT_TRUE(c.Holds(walker)) << "the refresh lists the walker; one pass leaves it in its grace";
    c.Begin(direction);
    c.Pass();
    Step(world, walker, direction, start.x, start.y);
    c.Receive();
    c.Pass();
    c.Land(world);
    c.Pass();
    return c.Wrong(world);
}

TEST(WorldViewEdge, AViewerWhoseStepIsInFlightNeverKeepsAWalkerWhereItWas)
{
    RealOffFixedOn("a step in flight", true, StepInFlight);
    RealOffFixedOn("a step in flight", false, StepInFlight);
}

// --- npcs ---

// An npc that chases the nearest player (npc_type 2) and stands at its spawn point (spawn type 6), so it starts on
// an exact tile; each way's bait stands 3 or 4 steps beyond it, the nearest player to it, and the npc walks out of the
// viewers' view toward the bait. The viewers are 12 steps away (15 to the lower right): no npc takes them.
struct NpcWay {
    const char* name;
    Tile npc;
    Tile bait;
};

const std::vector<NpcWay>& NpcWays()
{
    static const std::vector<NpcWay> ways{{"up", {30, 18}, {30, 15}},       {"down", {30, 42}, {30, 45}},
                                          {"left", {18, 30}, {15, 30}},     {"right", {42, 30}, {45, 30}},
                                          {"upleft", {24, 24}, {22, 22}},   {"upright", {36, 24}, {38, 22}},
                                          {"downleft", {24, 36}, {22, 38}}, {"downright", {37, 38}, {39, 40}}};
    return ways;
}

World::Options ChasingNpcs(bool on)
{
    World::Options o = Options(on);
    o.data.npcs = {{"Rat", {{"npc_type", 2}, {"hp", 1000}}, {}}};
    for (const NpcWay& way : NpcWays()) {
        o.data.maps[1].npcs.push_back(NpcSpawn{way.npc.x, way.npc.y, 1, 6, 1, 1});
    }
    return o;
}

TEST(WorldViewEdge, AnNpcLeavingAStillViewerInEachOfTheEightWaysIsDropped)
{
    World world(ChasingNpcs(true));
    world.tick(3 * kTicksPerSecond); // the npcs spawn (each spawn's time: 1 s)
    Viewers v = JoinViewers(world);
    SimClient k(v.k, true, {kCenter, kCenter});
    SimClient old(v.old, false, {kCenter, kCenter});
    k.Refresh();
    old.Refresh();
    ASSERT_EQ(k.npcs.size(), NpcWays().size()) << "the K viewer starts with every npc";
    for (std::size_t i = 0; i < NpcWays().size(); ++i) {
        const NpcWay& way = NpcWays()[i];
        Join(world, Label("b", i), At(way.bait, {{"hp_max", "999"}, {"hp_now", "999"}}));
        k.Absorb();
        old.Absorb();
        k.Check(world, std::string("bait ") + way.name);
        old.Check(world, std::string("bait ") + way.name);
    }
    const auto& list = world.gui().map_control->maps[0].npc_list;
    auto moved = [&] {
        int count = 0;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Tile now{list[i]->x, list[i]->y};
            count += now == NpcWays()[i].npc ? 0 : 1;
        }
        return count;
    };
    for (int round = 0; round < 60 && (moved() < static_cast<int>(list.size()) || !k.npcs.empty()); ++round) {
        world.tick(100);
        k.Absorb();
        old.Absorb();
        k.Check(world, "round " + std::to_string(round));
        old.Check(world, "round " + std::to_string(round));
    }
    EXPECT_EQ(moved(), static_cast<int>(list.size())) << "every npc walked toward its bait";
    EXPECT_TRUE(k.npcs.empty()) << "every npc is out of the K viewer's view, and dropped";
}

TEST(WorldViewEdge, AViewerWalkingTowardTheSpotAnNpcLeftNeverSeesItThere)
{
    World::Options o = Options(true);
    o.data.npcs = {{"Rat", {{"npc_type", 2}, {"hp", 1000}}, {}}};
    o.data.maps[1].npcs = {NpcSpawn{30, 18, 1, 6, 1, 1}};
    World world(o);
    world.tick(3 * kTicksPerSecond);
    Viewers v = JoinViewers(world);
    SimClient k(v.k, true, {kCenter, kCenter});
    k.Refresh();
    ASSERT_EQ(k.npcs.size(), 1U);
    Join(world, "bait", At({30, 15}, {{"hp_max", "999"}, {"hp_now", "999"}}));
    const Npc* npc = world.gui().map_control->maps[0].npc_list[0];
    for (int round = 0; round < 40 && npc->y > 16; ++round) {
        world.tick(100);
        k.Absorb();
        k.Check(world, "the npc walks, round " + std::to_string(round));
    }
    ASSERT_LE(npc->y, 16) << "the npc walked two steps toward its bait";
    for (int step = 1; step <= 4; ++step) {
        k.Walk(world, kUp);
        k.Absorb();
        k.Check(world, "the viewer's step " + std::to_string(step));
    }
}

// An npc chasing its bait stands 11 up from the viewer; the viewer steps two away (the 0.0.28 client runs a cleanup
// pass a step, which starts the npc's grace; the K client, which drops an npc at its next pass, runs none before it
// is back); the bait steps on and the npc follows, out of the server's reach of the viewer; the viewer steps back.
std::vector<std::string> NpcStepAwayAndBack(bool on, bool v03)
{
    World::Options o = Options(on);
    o.data.npcs = {{"Rat", {{"npc_type", 2}, {"hp", 1000}}, {}}};
    o.data.maps[1].npcs = {NpcSpawn{30, 19, 1, 6, 1, 1}};
    World world(o);
    world.tick(3 * kTicksPerSecond);
    InGame bait = Join(world, "bait", At({30, 16}, {{"hp_max", "999"}, {"hp_now", "999"}}));
    const Npc* npc = world.gui().map_control->maps[0].npc_list[0];
    for (int round = 0; round < 40 && npc->y > 17; ++round) {
        world.tick(100);
    }
    EXPECT_EQ((Tile{npc->x, npc->y}), (Tile{30, 17})) << "the npc stands next to its bait";
    InGame viewer = JoinViewer(world, v03, {30, 28});
    SimClient c(viewer, v03, {30, 28});
    c.Refresh();
    EXPECT_EQ(c.npcs.size(), 1U);
    for (int step = 0; step < 2; ++step) {
        c.Walk(world, kDown);
        if (!v03) {
            c.Pass();
        }
    }
    Step(world, bait, kUp, 30, 16);
    for (int round = 0; round < 40 && npc->y > 16; ++round) {
        world.tick(10);
    }
    EXPECT_EQ((Tile{npc->x, npc->y}), (Tile{30, 16})) << "the npc followed its bait";
    c.Receive();
    if (!v03) {
        c.Pass();
    }
    for (int step = 0; step < 2; ++step) {
        c.Walk(world, kUp);
        if (!v03) {
            c.Pass();
        }
    }
    c.Pass();
    return c.Wrong(world);
}

TEST(WorldViewEdge, AViewerBackWithinTheCleanupGraceNeverKeepsAnNpcWhereItWas)
{
    RealOffFixedOn("an npc, back within the grace", true, NpcStepAwayAndBack);
    RealOffFixedOn("an npc, back within the grace", false, NpcStepAwayAndBack);
}

// --- kills ---

// A still npc (spawn type 7, npc_type 1: it fights back only when hit) with 1 hp, which stays dead once killed.
World::Options StillNpcAt(bool on, Tile tile)
{
    World::Options o = Options(on);
    o.data.npcs = {{"Rat", {{"npc_type", 1}, {"hp", 1}}, {}}};
    o.data.maps[1].npcs = {NpcSpawn{tile.x, tile.y, 1, 7, 1, 1}};
    o.data.spells = {{"Bolt",
                      {{"skill_type", 1}, {"target_type", 0}, {"min_damage", 5}, {"max_damage", 5}, {"cast_time", 0}},
                      "zap"},
                     {"Last", {}, ""}};
    return o;
}

// The npc is killed by a swing from the far side of it, out of the viewers' view; both clients see the death.
void KillWithASwing(Tile npcTile, Tile from, int direction)
{
    World::Options o = StillNpcAt(true, npcTile);
    World world(o);
    world.tick(3 * kTicksPerSecond);
    Viewers v = JoinViewers(world);
    SimClient k(v.k, true, {kCenter, kCenter});
    SimClient old(v.old, false, {kCenter, kCenter});
    k.Refresh();
    old.Refresh();
    ASSERT_EQ(k.npcs.size(), 1U) << "the K viewer shows the npc";
    InGame killer = Join(world, "kill", At(from));
    Npc* npc = world.gui().map_control->maps[0].npc_list[0];
    npc->spawn_time = 60000; // no respawn while the test runs
    npc->base_spawn_time = 60000;
    for (int swing = 0; swing < 100 && npc->alive; ++swing) {
        Swing(world, killer, direction);
    }
    ASSERT_FALSE(npc->alive) << "no kill in 100 swings";
    k.Absorb();
    old.Absorb();
    k.Check(world, "after the kill");
    old.Check(world, "after the kill");
}

TEST(WorldViewEdge, AnNpcKilledBySwingsFromOutOfViewIsSeenToDie)
{
    KillWithASwing({30, 18}, {30, 17}, kDown);  // 12 up; the killer 13 up
    KillWithASwing({37, 38}, {38, 38}, kLeft);  // 15 to the lower right; the killer 16
    KillWithASwing({18, 30}, {17, 30}, kRight); // 12 left; the killer 13
}

TEST(WorldViewEdge, AnNpcKilledByASpellIsSeenToDieByBothClients)
{
    // 15 to the lower right of the K viewer, 13 to the lower right of the 0.0.28 one: both clients show it, and the
    // spell's reach, measured from the npc's tile, is 12 toward the viewers
    World::Options o = StillNpcAt(true, {37, 38});
    World world(o);
    world.tick(3 * kTicksPerSecond);
    InGame k0 = Join(world, "vk", At({kCenter, kCenter}), 0, 3, 29);
    InGame old0 = Join(world, "vold", At({31, 31}));
    SimClient k(k0, true, {kCenter, kCenter});
    SimClient old(old0, false, {31, 31});
    k.Refresh();
    old.Refresh();
    ASSERT_EQ(k.npcs.size(), 1U);
    ASSERT_EQ(old.npcs.size(), 1U);
    InGame caster = Join(world, "cast", At({38, 38}, {{"skillblob", "1:1:EOF"}, {"mp_max", "50"}, {"mp_now", "50"}}));
    Npc* npc = world.gui().map_control->maps[0].npc_list[0];
    npc->spawn_time = 60000;
    npc->base_spawn_time = 60000;
    for (int cast = 0; cast < 50 && npc->alive; ++cast) {
        caster.client->send(OP_MAGIC, AC_REQUEST, n(1, 2) + ActionClock());
        caster.client->during(kActionGapTicks);
        caster.client->send(OP_MAGIC, AC_TARGET, n(2, 1) + ActionClock() + n(1, 2) + n(npc->index, 2) + ActionClock());
        caster.client->during(kActionGapTicks);
    }
    ASSERT_FALSE(npc->alive) << "no kill in 50 casts";
    k.Absorb();
    old.Absorb();
    k.Check(world, "after the spell's kill");
    old.Check(world, "after the spell's kill");
}

// --- warps ---

// The walker's client takes the warp the server offered it (MAP REQUEST): WARP ACCEPT with the map and the session
// (Packets.cpp: the session after the map for a warp on the map, after the map's checksums and size for another).
void AcceptWarp(InGame& walker, const std::vector<Packet>& got)
{
    for (const Packet& p : got) {
        if (p.family == OP_MAP && p.action == AC_REQUEST) {
            const int map = at(p.data, 1, 2);
            const int session = at(p.data, 0, 1) == WarpType_Local ? at(p.data, 3, 2) : at(p.data, 10, 2);
            walker.client->send(OP_MAP, AC_CONFIRM, n(map, 2) + n(session, 2));
            walker.client->during(10);
            return;
        }
    }
    ADD_FAILURE() << "no warp offered to " << walker.name;
}

enum class WarpBy { StepToAnotherMap, StepOnTheMap, Idle, Admin, AdminLeaving };

const char* Name(WarpBy by)
{
    switch (by) {
    case WarpBy::StepToAnotherMap:
        return "a step onto a warp to another map";
    case WarpBy::StepOnTheMap:
        return "a step onto a warp on the same map";
    case WarpBy::Idle:
        return "standing next to a warp";
    case WarpBy::Admin:
        return "Player_Warp";
    case WarpBy::AdminLeaving:
        return "Player_Warp, leaving at once";
    }
    return "";
}

// Map 1's warps: (30, 17) to map 2 and (39, 37) to (5, 5) on map 1; for the idle warp, (30, 18) to map 2.
World::Options Warps(bool on, WarpBy by)
{
    World::Options o = Options(on);
    o.data.maps[2] = MapSpec{60, 60};
    if (by == WarpBy::Idle) {
        o.data.maps[1].warps = {{30, 18, 2, 5, 5}};
    } else {
        o.data.maps[1].warps = {{30, 17, 2, 5, 5}, {39, 37, 1, 5, 5}};
    }
    return o;
}

Tile WarpStart(WarpBy by)
{
    return by == WarpBy::StepOnTheMap ? Tile{37, 37} : Tile{30, 19};
}

// The walker warps away, the way `by` names. A step takes its last step before the warp out of a view first: up from
// (30, 19) to (30, 18), out of the 0.0.28 client's view, then onto the warp at (30, 17); right from (37, 37) to
// (38, 37), out of both clients' view, then onto the warp at (39, 37).
void WarpAway(World& world, InGame& walker, WarpBy by)
{
    Player* p = world.gui().players->GetById(walker.client->playerId);
    MapCoord to;
    to.x = 5;
    to.y = 5;
    switch (by) {
    case WarpBy::StepToAnotherMap:
        Step(world, walker, kUp, 30, 19);
        AcceptWarp(walker, Step(world, walker, kUp, 30, 18));
        break;
    case WarpBy::StepOnTheMap:
        Step(world, walker, kRight, 37, 37);
        AcceptWarp(walker, Step(world, walker, kRight, 38, 37));
        break;
    case WarpBy::Idle:
        AcceptWarp(walker, walker.client->during(14 * kTicksPerSecond));
        break;
    case WarpBy::Admin:
        world.gui().server_ctrl->Player_Warp(p, 1, to, WarpEffect_Admin, false);
        AcceptWarp(walker, walker.client->during(10));
        break;
    case WarpBy::AdminLeaving:
        world.gui().server_ctrl->Player_Warp(p, 2, to, WarpEffect_Admin, true);
        AcceptWarp(walker, walker.client->during(10));
        break;
    }
}

TEST(WorldViewEdge, AWalkerThatWarpsAwayFromAStillViewerIsDroppedOnOrOff)
{
    for (const bool on : {false, true}) {
        for (const WarpBy by :
             {WarpBy::StepToAnotherMap, WarpBy::StepOnTheMap, WarpBy::Idle, WarpBy::Admin, WarpBy::AdminLeaving}) {
            const std::string what = std::string(Name(by)) + (on ? ", on" : ", off");
            World world(Warps(on, by));
            Viewers v = JoinViewers(world);
            InGame walker = Join(world, "warper", At(WarpStart(by)));
            SimClient k(v.k, true, {kCenter, kCenter});
            SimClient old(v.old, false, {kCenter, kCenter});
            k.Refresh();
            old.Refresh();
            ASSERT_TRUE(k.Holds(walker) && old.Holds(walker)) << what << ": both clients show the walker";
            WarpAway(world, walker, by);
            const Player* p = world.gui().players->GetById(walker.client->playerId);
            ASSERT_NE(p, nullptr);
            EXPECT_TRUE(p->map_id == 2 || (Tile{p->x, p->y} == Tile{5, 5})) << what << ": the walker warped";
            k.Absorb();
            old.Absorb();
            k.Check(world, what);
            old.Check(world, what);
            EXPECT_FALSE(k.Holds(walker)) << what;
            EXPECT_FALSE(old.Holds(walker)) << what;
        }
    }
}

// As StepAwayAndBack, but the walker steps onto a warp to another map while the viewer is away.
std::vector<std::string> WarpWhileAway(bool on, bool v03)
{
    World::Options o = Options(on);
    o.data.maps[2] = MapSpec{60, 60};
    o.data.maps[1].warps = {{30, 18, 2, 5, 5}};
    World world(o);
    InGame viewer = JoinViewer(world, v03);
    InGame walker = Join(world, "warper", At({30, 19}));
    SimClient c(viewer, v03, {kCenter, kCenter});
    c.Refresh();
    EXPECT_TRUE(c.Holds(walker));
    for (int step = 0; step < 2; ++step) {
        c.Walk(world, kDown);
        c.Pass();
    }
    AcceptWarp(walker, Step(world, walker, kUp, 30, 19));
    EXPECT_EQ(world.gui().players->GetById(walker.client->playerId)->map_id, 2);
    c.Receive();
    c.Pass();
    for (int step = 0; step < 2; ++step) {
        c.Walk(world, kUp);
        c.Pass();
    }
    return c.Wrong(world);
}

TEST(WorldViewEdge, AViewerBackWithinTheCleanupGraceNeverKeepsAWalkerThatWarpedAway)
{
    RealOffFixedOn("a warp while away", true, WarpWhileAway);
    RealOffFixedOn("a warp while away", false, WarpWhileAway);
}

// The viewer steps two away from a walker it shows (11 up), which stays in its grace; the walker is warped on the map
// (Player_Warp) next to the viewer: the removal, sent from the tile it left, misses the viewer, and the arrival reaches
// it, but a client adds no player it holds already. What it draws then, and once back.
std::vector<std::string> WarpNearWhileHeld(bool on, bool v03)
{
    World world(Options(on));
    InGame viewer = JoinViewer(world, v03);
    InGame walker = Join(world, "warper", At({30, 19}));
    SimClient c(viewer, v03, {kCenter, kCenter});
    c.Refresh();
    EXPECT_TRUE(c.Holds(walker));
    for (int step = 0; step < 2; ++step) {
        c.Walk(world, kDown);
        c.Pass();
    }
    MapCoord to;
    to.x = 31;
    to.y = 31;
    world.gui().server_ctrl->Player_Warp(world.gui().players->GetById(walker.client->playerId), 1, to, WarpEffect_Admin,
                                         false);
    AcceptWarp(walker, walker.client->during(10));
    c.Receive();
    c.Pass();
    std::vector<std::string> wrong = c.Wrong(world);
    for (int step = 0; step < 2; ++step) {
        c.Walk(world, kUp);
        c.Pass();
    }
    for (const std::string& w : c.Wrong(world)) {
        wrong.push_back("back: " + w);
    }
    return wrong;
}

TEST(WorldViewEdge, AWalkerWarpedNextToAViewerThatHoldsItIsDrawnWhereItArrived)
{
    RealOffFixedOn("a warp next to a viewer that holds the walker", true, WarpNearWhileHeld);
    RealOffFixedOn("a warp next to a viewer that holds the walker", false, WarpNearWhileHeld);
}

// --- the far edge: the step's reach ---

// A walker 15 toward the still viewer's lower right, where both clients drop a player, steps out to 16 and back, four
// times. Returns how many times the viewer's client asked for a player (PLAYERRANGE) meanwhile.
int AsksAtTheFarEdge(bool on, bool v03)
{
    World world(Options(on));
    InGame viewer = JoinViewer(world, v03);
    InGame walker = Join(world, "wedge", At({38, 37}));
    SimClient client(viewer, v03, {kCenter, kCenter});
    client.Refresh();
    client.Absorb();
    EXPECT_FALSE(client.Holds(walker)) << "15 away toward the lower right: dropped";
    const int before = client.asks;
    Tile tile{38, 37};
    for (int round = 1; round <= 4; ++round) {
        Step(world, walker, kRight, tile.x, tile.y);
        tile = Next(tile, kRight);
        client.Absorb();
        Step(world, walker, kLeft, tile.x, tile.y);
        tile = Next(tile, kLeft);
        client.Absorb();
        client.Check(world, "round " + std::to_string(round));
    }
    return client.asks - before;
}

TEST(WorldViewEdge, AWalkerOnTheFarEdgeIsNotAskedForStepAfterStep)
{
    for (const bool v03 : {true, false}) {
        EXPECT_GT(AsksAtTheFarEdge(false, v03), 0)
            << ClientName(v03) << ", off: the original sends each step back to 15, and the client asks again";
        EXPECT_EQ(AsksAtTheFarEdge(true, v03), 0) << ClientName(v03) << ", on";
    }
}

// --- items ---

World::Options WithStones(bool on)
{
    World::Options o = Options(on);
    o.data.items = {{"Stone", {}, {}}};
    return o;
}

// Each ITEM DELETE of `index` in `got`, by its place in it.
std::vector<std::size_t> DeletesOf(const std::vector<Packet>& got, int index)
{
    std::vector<std::size_t> places;
    for (std::size_t i = 0; i < got.size(); ++i) {
        if (got[i].family == OP_ITEM && got[i].action == AC_DELETE && at(got[i].data, 0, 2) == index) {
            places.push_back(i);
        }
    }
    return places;
}

// A stone 12 below the viewer (in its item view), picked up by a player 2 further down: 14 below the viewer, past the
// picker's reach of 12 that way. Returns the viewer's ITEM DELETEs of the stone.
std::size_t DeletesOfAPickedItem(bool on)
{
    World world(WithStones(on));
    InGame viewer = JoinViewer(world, true);
    InGame picker = Join(world, "picker", At({30, 44}));
    const int index = world.gui().map_control->AddGroundItem(1, 1, 30, 42, 1, 0, 0);
    viewer.client->during(5);
    picker.client->send(OP_ITEM, AC_PICKUP, n(index, 2));
    EXPECT_EQ(Only(picker.client->during(10), OP_ITEM, AC_PICKUP).size(), 1U) << "the picker took it";
    return DeletesOf(viewer.client->during(2), index).size();
}

TEST(WorldViewEdge, AnItemPickedUpIsRemovedForEveryClientInItsItemView)
{
    EXPECT_EQ(DeletesOfAPickedItem(false), 0U) << "off: the original's removal goes only near the picker";
    EXPECT_EQ(DeletesOfAPickedItem(true), 1U);
}

// The ground items' next quarter starts at 15000 and clears the old items in it (PurgeGroundItemsInRange). An old
// item of index 15000 lies beside the near viewer and 19 from the far one; a player beside it drops a stone, which
// takes index 15000.
struct Purged {
    std::vector<Packet> nearGot;
    std::vector<Packet> farGot;
};

Purged PurgeOnADrop(bool on)
{
    World world(WithStones(on));
    world.gui().settings->jail_map = 2; // map 1 is the default jail, where a drop is refused
    InGame nearViewer = JoinViewer(world, true);
    InGame farViewer = Join(world, "vfar", At({50, 30}), 0, 3, 29);
    InGame dropper = Join(world, "dropper", At({32, 30}, {{"invblob", "1:5:EOF"}}));
    MapItem& map = world.gui().map_control->maps[0];
    map.next_ground_item_id = 15000;
    EXPECT_EQ(world.gui().map_control->AddGroundItem(1, 1, 31, 30, 1, 0, 0), 15000);
    map.next_ground_item_id = 15000; // the indexes went round
    nearViewer.client->during(5);
    farViewer.client->during(0);
    dropper.client->send(OP_ITEM, AC_DROP, n(1, 2) + n(1, 3) + n(32, 1) + n(30, 1));
    EXPECT_EQ(Only(dropper.client->during(10), OP_ITEM, AC_DROP).size(), 1U) << "the stone was dropped";
    return {nearViewer.client->during(2), farViewer.client->during(0)};
}

// The new stone's ITEM ADD (the id, then the index), by its place in `got`, or -1.
int AddOf(const std::vector<Packet>& got, int index)
{
    for (std::size_t i = 0; i < got.size(); ++i) {
        if (got[i].family == OP_ITEM && got[i].action == AC_ADD && at(got[i].data, 2, 2) == index) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

TEST(WorldViewEdge, AnItemClearedForTheNextQuarterIsRemovedBeforeItsIndexIsShownAgain)
{
    const Purged off = PurgeOnADrop(false);
    EXPECT_GE(AddOf(off.nearGot, 15000), 0) << "the new stone is shown";
    EXPECT_TRUE(DeletesOf(off.nearGot, 15000).empty()) << "off: the original tells no one of the cleared item";
    EXPECT_TRUE(off.farGot.empty()) << Hexes(off.farGot);

    const Purged on = PurgeOnADrop(true);
    const std::vector<std::size_t> deletes = DeletesOf(on.nearGot, 15000);
    const int add = AddOf(on.nearGot, 15000);
    ASSERT_EQ(deletes.size(), 1U) << Hexes(on.nearGot);
    ASSERT_GE(add, 0);
    EXPECT_LT(deletes[0], static_cast<std::size_t>(add)) << "the old item goes before the new one takes its index";
    EXPECT_TRUE(DeletesOf(on.farGot, 15000).empty()) << "past the far viewer's item view";
}

} // namespace
} // namespace verity::test
