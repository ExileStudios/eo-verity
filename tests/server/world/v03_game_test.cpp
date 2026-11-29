// The 0.3.29K client's features in the game, in the in-process world (the live twins: verity-flow v03's InGamePairs,
// captcha): A-V03-PAIRS's requests taken without a reply, A-V03-CAPTCHA's captcha.
#include "world/Game.h"
#include "world/Protocol.h"

#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

namespace verity::test {
namespace {

constexpr int kFamilyCaptcha = 249; // the 0.3.29K client's CAPTCHA family (V03Packets.cpp)
constexpr int kRight = 3;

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

TEST(WorldV03Pairs, InTheGameTheRequestsTheOriginalLacksGetNoReplyAndTheConnectionStays)
{
    World world(Mixed());
    InGame p = Join(world, "kay", {}, 0, 3, 29);
    const std::vector<std::pair<int, int>> pairs = {
        {OP_ITEM, AC_PUBLIC}, {OP_ADMIN, AC_GET}, {kFamilyCaptcha, AC_RESULT}, {kFamilyCaptcha, AC_REQUEST}};
    const std::vector<std::string> data = {n(1, 2) + "Hero", n(3, 1) + n(1, 2), n(1, 2) + "abcde", n(1, 2)};
    for (std::size_t i = 0; i < pairs.size(); ++i) {
        p.client->send(pairs[i].first, pairs[i].second, data[i]);
        int answers = 0;
        for (const Packet& got : p.client->during(kActionGapTicks)) {
            answers += got.family == OP_ITEM || got.family == OP_ADMIN || got.family == kFamilyCaptcha ? 1 : 0;
        }
        EXPECT_EQ(answers, 0) << "pair " << pairs[i].first << "/" << pairs[i].second;
        EXPECT_FALSE(p.client->closed()) << "pair " << pairs[i].first << "/" << pairs[i].second;
    }
    EXPECT_EQ(Refresh(world, p).x, 1); // still answered
}

TEST(WorldV03Pairs, AZeroZeroConnectionIsDroppedByTheRecoverRequestAsInTheOriginal)
{
    World world(Mixed());
    Client& c = world.connect("10.8.0.1");
    c.init(0, 0, 28);
    c.send(OP_LOGIN, AC_GET, n(1, 1));
    c.during(kActionGapTicks);
    EXPECT_TRUE(c.closed());
}

// A captcha every kill, reward 77, on a mixed server; the npc beside the player dies in a hit or two.
struct Kill {
    long long exp = -1;
    std::vector<Packet> captcha;
};

std::vector<Kill> KillTwice(World& world, InGame& p)
{
    std::vector<Kill> kills;
    for (int swing = 0; swing < 300 && kills.size() < 2; ++swing) {
        const auto answers = Swing(world, p, kRight);
        for (const Packet& got : answers) {
            if (got.family == OP_NPC && (got.action == AC_HIT || got.action == AC_CONFIRM)) {
                Kill k;
                k.exp = static_cast<long long>(eo::DecodeNumber(got.data.substr(18, 4)));
                for (const Packet& q : answers) {
                    if (q.family == kFamilyCaptcha) {
                        k.captcha.push_back(q);
                    }
                }
                kills.push_back(k);
            }
        }
        if (kills.size() == 1 && swing % 5 == 0) {
            world.tick(2 * kTicksPerSecond); // the npc comes back (1 s)
        }
    }
    return kills;
}

TEST(WorldV03Captcha, AKillOpensItTheNextGivesNoExperienceAndTheRightLettersCloseItWithTheReward)
{
    World::Options o = Mixed();
    o.v03.captchaKills = 1;
    o.v03.captchaRewardExp = 77;
    o.data.npcs = {{"Snake", {{"npc_type", 1}, {"hp", 1}, {"experience", 5}}, {}}};
    o.data.maps[1].npcs = {NpcSpawn{4, 2, 1}};
    World world(o);
    world.tick(3 * kTicksPerSecond);
    InGame p = Join(world, "quiz", {{"nav_x", "3"}, {"nav_y", "2"}, {"stat_constitution", "40"}}, 0, 3, 29);
    const auto kills = KillTwice(world, p);
    ASSERT_EQ(kills.size(), 2U);
    std::vector<Packet> opened;
    for (const Packet& q : kills[0].captcha) {
        if (q.action == AC_OPEN) {
            opened.push_back(q);
        }
    }
    ASSERT_EQ(opened.size(), 1U) << "the first kill opens a captcha";
    EXPECT_EQ(eo::DecodeNumber(opened[0].data.substr(2, 4)), 77U);
    const std::string text = opened[0].data.substr(6, 5);
    EXPECT_EQ(text.size(), 5U);
    for (char ch : text) {
        EXPECT_TRUE(ch >= 'A' && ch <= 'Z') << text;
    }
    EXPECT_EQ(kills[1].exp, kills[0].exp) << "the captcha open, the next kill gives no experience";
    EXPECT_TRUE(kills[1].captcha.empty());

    p.client->send(kFamilyCaptcha, AC_REQUEST, n(1, 2));
    const Packet renewed = p.client->expect(kFamilyCaptcha, AC_UPDATE);
    const std::string shown = renewed.data.substr(2, 5);
    std::string wrong = shown;
    wrong[0] = static_cast<char>('A' + (wrong[0] - 'A' + 1) % 26);
    p.client->send(kFamilyCaptcha, AC_RESULT, n(2, 2) + wrong);
    const Packet again = p.client->expect(kFamilyCaptcha, AC_UPDATE);
    EXPECT_EQ(again.data.size(), 7U) << "a wrong answer gets a new picture";
    std::string right = again.data.substr(2, 5);
    for (char& ch : right) {
        ch = static_cast<char>(ch - 'A' + 'a'); // any case
    }
    p.client->send(kFamilyCaptcha, AC_RESULT, n(2, 2) + right);
    const Packet closed = p.client->expect(kFamilyCaptcha, AC_CLOSE);
    EXPECT_EQ(static_cast<long long>(eo::DecodeNumber(closed.data.substr(0, 4))), kills[1].exp + 77);
}

TEST(WorldV03Captcha, OffByDefaultAKillOpensNone)
{
    World::Options o = Mixed();
    o.data.npcs = {{"Snake", {{"npc_type", 1}, {"hp", 1}, {"experience", 5}}, {}}};
    o.data.maps[1].npcs = {NpcSpawn{4, 2, 1}};
    World world(o);
    world.tick(3 * kTicksPerSecond);
    InGame p = Join(world, "noquiz", {{"nav_x", "3"}, {"nav_y", "2"}, {"stat_constitution", "40"}}, 0, 3, 29);
    const auto kills = KillTwice(world, p);
    ASSERT_EQ(kills.size(), 2U);
    EXPECT_TRUE(kills[0].captcha.empty());
    EXPECT_GT(kills[1].exp, kills[0].exp) << "each kill gives its experience";
}

} // namespace
} // namespace verity::test
