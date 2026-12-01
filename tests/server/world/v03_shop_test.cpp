// The barber and a quest's level-up, in the in-process world (the live twins: verity-flow v03's Barber, QuestLevel):
// A-V03-BARBER and A-V03-GAMEBAR.
#include "world/Game.h"
#include "world/Protocol.h"

#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

#include <fstream>

namespace verity::test {
namespace {

constexpr int kBarberType = 10; // ENF npc type 10: a barber (Packets.cpp BARBER OPEN)

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

int at(const std::string& d, std::size_t from, std::size_t width)
{
    return from + width <= d.size() ? static_cast<int>(eo::DecodeNumber(d.substr(from, width))) : -1;
}

// A barber beside the player, and gold (item 1, with a second item: GetType answers 0 for the last record).
World::Options BarberShop()
{
    World::Options o;
    o.clients.v0329 = true;
    o.data.items = {{"Gold", {}, {}}, {"Last", {}, {}}};
    o.data.npcs = {{"Barber", {{"npc_type", kBarberType}}, {}}};
    o.data.maps[1].npcs = {NpcSpawn{4, 2, 1}};
    return o;
}

const std::map<std::string, std::string>& Customer()
{
    static const std::map<std::string, std::string> fields{
        {"nav_x", "3"}, {"nav_y", "2"}, {"level", "3"}, {"invblob", "1:5000:EOF"}};
    return fields;
}

struct Cut {
    std::string opened;
    int paid = -1;
};

Cut Haircut(World& world, InGame& p)
{
    const View view = Refresh(world, p);
    EXPECT_EQ(view.npcs.size(), 1U) << "the barber in view";
    const int shop = view.npcs.empty() ? 1 : view.npcs.begin()->first;
    p.client->send(OP_BARBER, AC_OPEN, n(shop, 2));
    const std::string opened = p.client->expect(OP_BARBER, AC_OPEN).data;
    p.client->send(OP_BARBER, AC_BUY, n(7, 1) + n(2, 1) + opened.substr(0, 4));
    const std::string bought = p.client->expect(OP_BARBER, AC_UPDATE).data;
    return {opened, 5000 - at(bought, 0, 4)};
}

TEST(WorldV03Barber, AZeroThreePlayerIsSentTheFieldsAndPaysTheLevelTimesThePricePerLevel)
{
    World world(BarberShop());
    world.tick(3 * kTicksPerSecond);
    InGame p = Join(world, "cut", Customer(), 0, 3, 29);
    const Cut cut = Haircut(world, p);
    ASSERT_EQ(cut.opened.size(), 10U);
    EXPECT_EQ(at(cut.opened, 4, 2), 20) << "styles";
    EXPECT_EQ(at(cut.opened, 6, 2), 0) << "base price";
    EXPECT_EQ(at(cut.opened, 8, 2), 20) << "price per level";
    EXPECT_EQ(cut.paid, 3 * 20);
}

TEST(WorldV03Barber, AZeroZeroPlayerGetsTheSessionAloneAndPaysTheOriginals200ALevel)
{
    World world(BarberShop());
    world.tick(3 * kTicksPerSecond);
    InGame p = Join(world, "oldcut", Customer());
    const Cut cut = Haircut(world, p);
    EXPECT_EQ(cut.opened.size(), 4U);
    EXPECT_EQ(cut.paid, 3 * 200);
}

// Quest 1 (version 7) gives 5000 experience at any event (verity-flow v03's kQuestLevel), with CRLF line ends as
// a quest file has them.
constexpr const char* kQuestLevel =
    "Main\r\n{\r\n\tquestname\t\"Verity level-up\"\r\n\tversion\t\t7\r\n}\r\n\r\n"
    "state Begin\r\n{\r\n\tdesc\t\t\"Any event\"\r\n\trule\t\tAlways() goto Reward\r\n}\r\n\r\n"
    "state Reward\r\n{\r\n\tdesc\t\t\"Done\"\r\n\taction\t\tGiveExp(5000)\r\n}\r\n";

std::string LevelUpBar(int minor, int patch, const std::string& label)
{
    World::Options o;
    o.clients.v0329 = true;
    o.data.items = {{"Gold", {}, {}}, {"Last", {}, {}}};
    o.prepareFolder = [](const std::filesystem::path& root) {
        std::filesystem::create_directories(root / "quests");
        std::ofstream(root / "quests" / "00001.txt", std::ios::binary) << kQuestLevel;
    };
    World world(o);
    InGame p =
        Join(world, label,
             {{"level", "0"}, {"experience", "0"}, {"invblob", "1:10:EOF"}, {"questcache", "1:0:7:0:0:0:0:0:EOF"}}, 0,
             minor, patch);
    p.client->send(OP_ITEM, AC_JUNK, n(1, 2) + n(1, 3)); // any event
    const auto got = p.client->during(3 * kTicksPerSecond);
    const auto bars = Only(got, OP_GAMEBAR, AC_RESULT);
    std::string seen;
    for (const Packet& q : got) {
        seen += std::to_string(q.family) + "/" + std::to_string(q.action) + " ";
    }
    EXPECT_EQ(bars.size(), 1U) << seen;
    return bars.empty() ? std::string() : bars[0].data;
}

TEST(WorldV03Gamebar, AQuestsLevelUpCarriesTheMaximaForAZeroThreePlayerOnly)
{
    const std::string bar = LevelUpBar(3, 29, "quest");
    ASSERT_EQ(bar.size(), 17U);
    EXPECT_GT(at(bar, 6, 1), 0) << "the new level";
    for (std::size_t field : {11U, 13U, 15U}) {
        EXPECT_GT(at(bar, field, 2), 0) << "max HP, TP and SP";
    }
}

TEST(WorldV03Gamebar, AZeroZeroPlayerGetsTheOriginals11Bytes)
{
    const std::string bar = LevelUpBar(0, 28, "oldq");
    EXPECT_EQ(bar.size(), 11U);
    EXPECT_GT(at(bar, 6, 1), 0);
}

} // namespace
} // namespace verity::test
