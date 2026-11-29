// What a 0.3.29K player is shown and does, in the in-process world (the live twins: verity-flow v03's LooksSection,
// admin_replies, paperdoll_swap): A-V03-LOOKS, A-V03-ADMINCMD and A-V03-SWAP.
#include "world/Game.h"
#include "world/Protocol.h"

#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

#include <optional>

namespace verity::test {
namespace {

constexpr int kActionSwap = 35;   // PAPERDOLL SWAP (the 0.3.29K client's)
constexpr int kActionError = 250; // CHAT ERROR (the 0.3.29K client's)

World::Options Mixed()
{
    World::Options o;
    o.clients.v0329 = true;
    return o;
}

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

int at(const std::string& d, std::size_t from, std::size_t width)
{
    return from + width <= d.size() ? static_cast<int>(eo::DecodeNumber(d.substr(from, width))) : -1;
}

// (style, skin) of `name`'s avatar in a packet that carries avatars (Player_SerializeAvatar, Refresh_BuildReply):
// the name, a break, then the style 16 and the skin 18 bytes on.
std::optional<std::pair<int, int>> Looks(const std::string& data, const std::string& name)
{
    const auto found = data.find(name + static_cast<char>(eo::kBreak));
    if (found == std::string::npos) {
        return std::nullopt;
    }
    const std::size_t fields = found + name.size();
    return std::make_pair(at(data, fields + 16, 1), at(data, fields + 18, 1));
}

std::vector<std::pair<int, int>> ArrivalsOf(const std::vector<Packet>& packets, const std::string& name)
{
    std::vector<std::pair<int, int>> out;
    for (const Packet& p : packets) {
        if (p.family == OP_PLAYERS && p.action == AC_UPDATE) {
            if (auto l = Looks(p.data, name)) {
                out.push_back(*l);
            }
        }
    }
    return out;
}

TEST(WorldV03Looks, AZeroZeroPlayerSeesLooksItCanDrawAndAZeroThreePlayerSeesThemAsStored)
{
    World::Options o = Mixed();
    o.v03.hairStyles = 30;
    World world(o);
    InGame oldie = Join(world, "olden", {{"nav_x", "2"}, {"nav_y", "2"}});
    InGame mate = Join(world, "mate", {{"nav_x", "2"}, {"nav_y", "4"}}, 0, 3, 29);
    oldie.client->during(1);
    mate.client->during(1);
    InGame kay =
        Join(world, "kay", {{"nav_x", "4"}, {"nav_y", "4"}, {"hairmodal", "25"}, {"skincolor", "5"}}, 0, 3, 29);
    EXPECT_EQ(ArrivalsOf(oldie.client->during(10), kay.name), (std::vector<std::pair<int, int>>{{5, 0}}))
        << "0.0.28: style 25 arrives as 5, skin 5 as 0";
    EXPECT_EQ(ArrivalsOf(mate.client->during(10), kay.name), (std::vector<std::pair<int, int>>{{25, 5}}))
        << "0.3: as stored";
    oldie.client->send(OP_REFRESH, AC_REQUEST, std::string(1, static_cast<char>(eo::kBreak)));
    EXPECT_EQ(Looks(oldie.client->expect(OP_REFRESH, AC_RESULT).data, kay.name), std::make_pair(5, 0))
        << "0.0.28: the refresh too";
}

TEST(WorldV03Looks, OnAServerThatServesOnlyZeroZeroTheLooksAreSentAsStored)
{
    World world; // 0.0.28 alone: nothing is mapped
    InGame oldie = Join(world, "oldone", {{"nav_x", "2"}, {"nav_y", "2"}});
    oldie.client->during(1);
    InGame other = Join(world, "oldtwo", {{"nav_x", "4"}, {"nav_y", "4"}, {"hairmodal", "3"}, {"skincolor", "2"}});
    EXPECT_EQ(ArrivalsOf(oldie.client->during(10), other.name), (std::vector<std::pair<int, int>>{{3, 2}}));
}

// The chat lines a game master's command gets back: (action, text).
std::vector<std::pair<int, std::string>> Command(InGame& p, const std::string& text)
{
    p.client->send(OP_CHAT, AC_PUBLIC, text);
    std::vector<std::pair<int, std::string>> out;
    for (const Packet& got : p.client->during(kActionGapTicks)) {
        if (got.family == OP_CHAT) {
            out.emplace_back(got.action, got.data);
        }
    }
    return out;
}

TEST(WorldV03AdminCommands, AZeroThreeGameMasterGetsChatErrorAndUpdateAZeroZeroOneChatSystem)
{
    World world(Mixed());
    const std::map<std::string, std::string> gm{{"level", "0"}, {"privilege", "3"}};
    InGame kay = Join(world, "gm", gm, 0, 3, 29);
    InGame old = Join(world, "oldgm", gm);
    const auto jail = Command(kay, "$j walkeroldgm");
    ASSERT_EQ(jail.size(), 1U);
    EXPECT_EQ(jail[0].first, kActionError);
    EXPECT_EQ(jail[0].second, "Action denied: walkeroldgm is not level 5, and is protected against admin actions.");
    const auto toggle = Command(kay, "$g");
    ASSERT_EQ(toggle.size(), 1U);
    EXPECT_EQ(toggle[0].first, AC_UPDATE);
    EXPECT_EQ(toggle[0].second.rfind("World communication changed to: ", 0), 0U) << toggle[0].second;
    old.client->during(10);
    const auto oldJail = Command(old, "$j walkergm");
    ASSERT_EQ(oldJail.size(), 1U);
    EXPECT_EQ(oldJail[0].first, AC_SYSTEM);
    EXPECT_EQ(oldJail[0].second.rfind("Action denied: walkergm ", 0), 0U) << oldJail[0].second;
    const auto oldToggle = Command(old, "$g");
    ASSERT_EQ(oldToggle.size(), 1U);
    EXPECT_EQ(oldToggle[0].first, AC_SYSTEM);
}

// Two weapons with no requirement: items 1 and 2 (EIF type 10).
WorldData TwoWeapons()
{
    WorldData data;
    // and a third: ItemValues::GetType answers 0 for the file's last record (it needs GetCount() > item_id)
    data.items = {{"Stick", {{"type", 10}}, {}}, {"Club", {{"type", 10}}, {}}, {"Last", {}, {}}};
    return data;
}

std::vector<Packet> Equip(InGame& p, int item)
{
    p.client->send(OP_PAPERDOLL, AC_ADD, n(item, 2) + n(0, 1));
    std::vector<Packet> out;
    for (const Packet& got : p.client->during(kActionGapTicks)) {
        if (got.family == OP_PAPERDOLL) {
            out.push_back(got);
        }
    }
    return out;
}

// PAPERDOLL SWAP as the 0.3.29K client reads it: the item put on (14, 2), the amount of it left (16, 3), the item
// that came off (20, 2) and the amount of it held (22, 3).
struct Swapped {
    int item, left, returned, held;
    std::size_t length;
    bool operator==(const Swapped&) const = default;
};
Swapped ReadSwap(const std::string& d)
{
    return {at(d, 14, 2), at(d, 16, 3), at(d, 20, 2), at(d, 22, 3), d.size()};
}

TEST(WorldV03Swap, AnEquipOverAWornWeaponSwapsThemForAZeroThreePlayer)
{
    World::Options o = Mixed();
    o.data = TwoWeapons();
    World world(o);
    InGame p = Join(world, "swap", {{"eq_weapon", "1"}, {"invblob", "2:1:EOF"}}, 0, 3, 29);
    const auto first = Equip(p, 2);
    ASSERT_EQ(first.size(), 1U);
    EXPECT_EQ(first[0].action, kActionSwap);
    EXPECT_EQ(ReadSwap(first[0].data), (Swapped{2, 0, 1, 1, 51}));
    const auto back = Equip(p, 1);
    ASSERT_EQ(back.size(), 1U);
    EXPECT_EQ(ReadSwap(back[0].data), (Swapped{1, 0, 2, 1, 51}));
    EXPECT_FALSE(p.client->closed());
}

TEST(WorldV03Swap, AZeroZeroPlayerGetsTheOriginalsSilence)
{
    World::Options o = Mixed();
    o.data = TwoWeapons();
    World world(o);
    InGame old = Join(world, "olden", {{"eq_weapon", "1"}, {"invblob", "2:1:EOF"}});
    EXPECT_TRUE(Equip(old, 2).empty());
    EXPECT_FALSE(old.client->closed());
}

TEST(WorldV03Swap, WithHotswapOffAZeroThreePlayerGetsNoReply)
{
    World::Options o = Mixed();
    o.data = TwoWeapons();
    o.v03.hotswap = false;
    World world(o);
    InGame p = Join(world, "swapof", {{"eq_weapon", "1"}, {"invblob", "2:1:EOF"}}, 0, 3, 29);
    EXPECT_TRUE(Equip(p, 2).empty());
    EXPECT_FALSE(p.client->closed());
}

} // namespace
} // namespace verity::test
