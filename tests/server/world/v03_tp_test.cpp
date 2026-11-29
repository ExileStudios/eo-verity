// [v03] show_others_tp in the in-process world (A-V03-TPOTHERS): OTHERS TP (family 200, action 18) to the 0.3.29K
// players where the original tells others of the same player's HP, a map's drain and a heal item, and nothing with the
// setting off or to a 0.0.28 connection.
#include "world/Game.h"
#include "world/Protocol.h"

#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

#include <tuple>

namespace verity::test {
namespace {

constexpr int kOthersTp = 200;
constexpr int kList = 18;
constexpr int kDrain = 1;
constexpr int kRecovery = 2;
// Item 1, a potion of 7 TP; item 2, one of 5 HP and 4 TP; item 3 a filler (the item file's last record reads as
// type 0, QUIRKS.md).
constexpr int kTpPotion = 1;
constexpr int kBothPotion = 2;

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

int at(const std::string& d, std::size_t from, std::size_t width)
{
    return from + width <= d.size() ? static_cast<int>(eo::DecodeNumber(d.substr(from, width))) : -1;
}

// An entry: the player id, the TP percent, the amount.
using Entry = std::tuple<int, int, int>;

// OTHERS TP's kind and entries.
std::pair<int, std::vector<Entry>> Parse(const Packet& p)
{
    std::vector<Entry> entries;
    for (std::size_t i = 1; i + 5 <= p.data.size(); i += 5) {
        entries.emplace_back(at(p.data, i, 2), at(p.data, i + 2, 1), at(p.data, i + 3, 2));
    }
    EXPECT_EQ((p.data.size() - 1) % 5, 0U) << eo::Hex(p.data);
    return {at(p.data, 0, 1), entries};
}

World::Options Tp(bool on, int effect = 0)
{
    World::Options o;
    o.clients.v0329 = true;
    o.v03.showOthersTp = on;
    o.data.items = {
        {"Mana", {{"type", 3}, {"tp", 7}}, {}}, {"Elixir", {{"type", 3}, {"hp", 5}, {"tp", 4}}, {}}, {"Last", {}, {}}};
    o.data.maps[1].timedEffect = effect;
    return o;
}

// Three players on one tile of map 1, in view of each other: a 0.3 player, a 0.3 watcher and a 0.0.28 one, each with
// TP to lose (and potions to use).
struct Three {
    InGame drained;
    InGame watcher;
    InGame oldie;
};

Three JoinThree(World& world)
{
    const std::map<std::string, std::string> place{
        {"nav_x", "4"},   {"nav_y", "4"},   {"mp_max", "60"},          {"mp_now", "30"},
        {"hp_max", "40"}, {"hp_now", "20"}, {"invblob", "1:3:2:3:EOF"}};
    Three t{Join(world, "tpme", place, 0, 3, 29), Join(world, "tpsee", place, 0, 3, 29), Join(world, "tpold", place)};
    return t;
}

// What each of the three gets while the world runs `ticks`, read in turn.
struct Got {
    std::vector<Packet> drained;
    std::vector<Packet> watcher;
    std::vector<Packet> oldie;
};

Got Watch(World& world, Three& t, int ticks)
{
    Got g;
    for (int i = 0; i < ticks; ++i) {
        world.tick();
        for (auto [p, out] :
             {std::pair{&t.drained, &g.drained}, std::pair{&t.watcher, &g.watcher}, std::pair{&t.oldie, &g.oldie}}) {
            for (auto got = p->client->next(0); got; got = p->client->next(0)) {
                out->push_back(*got);
            }
        }
    }
    return g;
}

std::vector<Packet> Without(const std::vector<Packet>& packets, int family)
{
    std::vector<Packet> out;
    for (const Packet& p : packets) {
        if (p.family != family) {
            out.push_back(p);
        }
    }
    return out;
}

std::string Hexes(const std::vector<Packet>& packets)
{
    std::string out;
    for (const Packet& p : packets) {
        // a ping's value is drawn at random (Connection_Ping), so two worlds differ there: only its place counts
        const bool ping = p.family == OP_SECURITY && p.action == AC_SET;
        out +=
            std::to_string(p.family) + "/" + std::to_string(p.action) + ":" + (ping ? "ping" : eo::Hex(p.data)) + " ";
    }
    return out;
}

// The drained player's own drain (EFFECT HIT, MapDamageType_TpDrain): the amount and the TP left, and the max.
std::tuple<int, int, int> OwnDrain(const std::vector<Packet>& packets)
{
    for (const Packet& p : Only(packets, OP_EFFECT, AC_HIT)) {
        return {at(p.data, 1, 2), at(p.data, 3, 2), at(p.data, 5, 2)};
    }
    return {-1, -1, -1};
}

constexpr int kDrainTicks = 12 * kTicksPerSecond; // the drain comes every 10 s (Effectcontrol.cpp broadcast_gate)

TEST(WorldV03OthersTp, ADrainGoesToTheZeroThreePlayersOnTheMapWithEveryDrainedPlayer)
{
    World world(Tp(true, 2));
    Three t = JoinThree(world);
    const Got g = Watch(world, t, kDrainTicks);
    const auto [amount, left, max] = OwnDrain(g.drained);
    ASSERT_GT(amount, 0) << "the drained player's own EFFECT HIT: " << Hexes(g.drained);
    const int percent = 100 * left / max;
    const auto seen = Only(g.watcher, kOthersTp, kList);
    ASSERT_FALSE(seen.empty()) << Hexes(g.watcher);
    const auto [kind, entries] = Parse(seen.front());
    EXPECT_EQ(kind, kDrain);
    // every drained player on the map is in the list, as in the HP drain's: both 0.3 players here
    const auto listed = [&](int id) {
        return std::any_of(entries.begin(), entries.end(), [id](const Entry& e) { return std::get<0>(e) == id; });
    };
    EXPECT_TRUE(listed(t.drained.client->playerId) && listed(t.watcher.client->playerId)) << eo::Hex(seen.front().data);
    EXPECT_NE(std::find(entries.begin(), entries.end(), Entry{t.drained.client->playerId, percent, amount}),
              entries.end())
        << "the drained player's entry: id, TP percent, amount";
    EXPECT_FALSE(Only(g.drained, kOthersTp, kList).empty()) << "the drained player gets the list too, as HP's";
    EXPECT_TRUE(Only(g.oldie, kOthersTp, kList).empty()) << "never to a 0.0.28 connection";
}

TEST(WorldV03OthersTp, OffAndOnAZeroZeroConnectionTheDrainIsTheOriginalsByteForByte)
{
    Got off;
    Got on;
    for (bool show : {false, true}) {
        World world(Tp(show, 2));
        Three t = JoinThree(world);
        (show ? on : off) = Watch(world, t, kDrainTicks);
    }
    EXPECT_TRUE(Only(off.watcher, kOthersTp, kList).empty());
    EXPECT_TRUE(Only(off.drained, kOthersTp, kList).empty());
    EXPECT_FALSE(Only(on.watcher, kOthersTp, kList).empty());
    // off: what every player gets is what on gives without OTHERS TP, the original's packets
    EXPECT_EQ(Hexes(off.watcher), Hexes(Without(on.watcher, kOthersTp)));
    EXPECT_EQ(Hexes(off.drained), Hexes(Without(on.drained, kOthersTp)));
    EXPECT_EQ(Hexes(off.oldie), Hexes(on.oldie)) << "a 0.0.28 connection gets the same either way";
}

TEST(WorldV03OthersTp, AMapWithoutTpDrainSendsNoList)
{
    World world(Tp(true, 1)); // an HP drain map
    Three t = JoinThree(world);
    const Got g = Watch(world, t, kDrainTicks);
    EXPECT_FALSE(Only(g.watcher, OP_EFFECT, AC_TARGET).empty()) << "the HP drain's list: " << Hexes(g.watcher);
    EXPECT_TRUE(Only(g.watcher, kOthersTp, kList).empty());
}

std::vector<Packet> Use(World& world, Three& t, int item, Got& g)
{
    t.drained.client->send(OP_ITEM, AC_DO, n(item, 2));
    g = Watch(world, t, kActionGapTicks);
    return g.drained;
}

TEST(WorldV03OthersTp, ATpPotionGoesToTheZeroThreePlayersNearby)
{
    World world(Tp(true));
    Three t = JoinThree(world);
    Got g;
    const auto own = Only(Use(world, t, kTpPotion, g), OP_ITEM, AC_RESULT);
    ASSERT_EQ(own.size(), 1U) << Hexes(g.drained);
    // the heal reply: the type (1), the id (2), the amount left (4), the weights (1, 1), the item's HP (4), the HP (2)
    // and the TP (2) after
    const int tp = at(own.front().data, 15, 2);
    EXPECT_EQ(tp, 37) << "30 and the potion's 7";
    const auto seen = Only(g.watcher, kOthersTp, kList);
    ASSERT_EQ(seen.size(), 1U) << Hexes(g.watcher);
    const auto [kind, entries] = Parse(seen.front());
    EXPECT_EQ(kind, kRecovery);
    ASSERT_EQ(entries.size(), 1U);
    const int max = 60; // mp_max (the base TP) with no stats or equipment
    EXPECT_EQ(entries.front(), (Entry{t.drained.client->playerId, 100 * tp / max, 7})) << "id, percent, the item's TP";
    EXPECT_TRUE(Only(g.drained, kOthersTp, kList).empty()) << "not to the player: Server_BroadcastNearby's reach";
    EXPECT_TRUE(Only(g.oldie, kOthersTp, kList).empty()) << "never to a 0.0.28 connection";
    EXPECT_TRUE(Only(g.watcher, OP_GAMEBAR, AC_UPDATE).empty()) << "no HP in the potion: no HP update";
}

TEST(WorldV03OthersTp, APotionWithHpAndTpSendsBoth)
{
    World world(Tp(true));
    Three t = JoinThree(world);
    Got g;
    Use(world, t, kBothPotion, g);
    EXPECT_EQ(Only(g.watcher, OP_GAMEBAR, AC_UPDATE).size(), 1U) << "the original's HP update: " << Hexes(g.watcher);
    const auto seen = Only(g.watcher, kOthersTp, kList);
    ASSERT_EQ(seen.size(), 1U);
    EXPECT_EQ(std::get<2>(Parse(seen.front()).second.front()), 4);
    EXPECT_EQ(Only(g.oldie, OP_GAMEBAR, AC_UPDATE).size(), 1U);
    EXPECT_TRUE(Only(g.oldie, kOthersTp, kList).empty());
}

TEST(WorldV03OthersTp, OffAPotionIsTheOriginalsByteForByte)
{
    Got off;
    Got on;
    for (bool show : {false, true}) {
        World world(Tp(show));
        Three t = JoinThree(world);
        Use(world, t, kBothPotion, show ? on : off);
    }
    EXPECT_TRUE(Only(off.watcher, kOthersTp, kList).empty());
    EXPECT_EQ(Hexes(off.watcher), Hexes(Without(on.watcher, kOthersTp)));
    EXPECT_EQ(Hexes(off.drained), Hexes(on.drained));
    EXPECT_EQ(Hexes(off.oldie), Hexes(on.oldie));
}

} // namespace
} // namespace verity::test
