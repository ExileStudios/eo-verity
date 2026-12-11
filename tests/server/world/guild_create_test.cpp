// In the game, in the in-process world: A-GUILDCREATE, [game] guild_create_all_members. A founder with 50,000 gold asks
// for a guild (GUILD REQUEST), ten players on the map agree (GUILD ACCEPT), and the founder makes it (GUILD CREATE).
// Off (the default): the original's Players::GuildSetMemberInfo stops after the first agreeing player in the server's
// list, so the guild has the founder and one member. On: every agreeing player still in the game and without a guild
// becomes a member and is sent GUILD NEW.
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Players.h"

#include <gtest/gtest.h>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace verity::test {
namespace {

constexpr int kSession = 350000;    // a guild session token as GUILD OPEN gives one (300000 to 400000)
constexpr int kAcceptToken = 20202; // GUILD ACCEPT's fixed token (Packets.cpp OP_GUILD AC_CONFIRM)
const std::string kTag = "TES";
const std::string kName = "Testers";

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

std::string b()
{
    return std::string(1, static_cast<char>(eo::kBreak));
}

World::Options Guilds(bool allMembers)
{
    World::Options o;
    o.guildCreateAllMembers = allMembers;
    o.data.items = {{"Gold", {}, {}}, {"Last", {}, {}}}; // gold is item 1 (the last record reads as type 0)
    return o;
}

struct Founding {
    World& world;
    InGame founder;
    std::vector<InGame> others;

    Player* player(const InGame& p) { return world.gui().players->GetById(p.client->playerId); }

    // Every client reads what came, so none of them is pinged out while the others act.
    void pump()
    {
        founder.client->during(1);
        for (InGame& o : others) {
            if (!o.client->closed()) {
                o.client->during(1);
            }
        }
    }

    // GUILD REQUEST: the database's check, then the founder's invitation to the map (CreateBegin).
    void request()
    {
        world.tick(6 * kTicksPerSecond); // the requests' five-second guard
        player(founder)->session_token = kSession;
        founder.client->send(OP_GUILD, AC_REQUEST, n(kSession, 4) + b() + kTag + b() + kName + b());
        const Packet begun = founder.client->expect(OP_GUILD, AC_RESULT);
        EXPECT_EQ(eo::DecodeNumber(begun.data.substr(0, 2)), static_cast<unsigned long>(GuildReply_CreateBegin));
        pump();
    }

    void accept(InGame& p)
    {
        p.client->send(OP_GUILD, AC_CONFIRM, n(kAcceptToken, 4) + n(founder.client->playerId, 2));
        pump();
    }

    // GUILD CREATE: the guild is made once the database's check of the name and tag comes back.
    void create()
    {
        founder.client->send(OP_GUILD, AC_NEW, n(kSession, 4) + b() + kTag + b() + kName + b() + "A test" + b());
        founder.client->expect(OP_GUILD, AC_NEW); // the members' GUILD NEW stay unread for the test
    }

    std::string tagOf(const InGame& p) { return player(p) ? player(p)->guild_tag.c_str() : "(gone)"; }
};

InGame JoinAt(World& world, const std::string& label, int x, bool founder = false)
{
    std::map<std::string, std::string> columns{{"nav_map", "1"}, {"nav_x", std::to_string(x)}, {"nav_y", "2"}};
    if (founder) {
        columns["invblob"] = "1:60000:EOF";
    }
    return Join(world, label, columns);
}

const char* const kLabels[] = {"ga", "gb", "gc", "gd", "ge", "gf", "gg", "gh", "gi", "gj", "gk"};

std::vector<InGame> JoinOthers(World& world, int count)
{
    std::vector<InGame> out;
    for (int i = 0; i < count; ++i) {
        out.push_back(JoinAt(world, kLabels[i], 1 + i % 8));
    }
    return out;
}

TEST(WorldGuildCreate, OffTheFounderAndOneOfTheTenAsTheOriginal)
{
    World world(Guilds(false));
    Founding f{world, JoinAt(world, "lead", 5, true), JoinOthers(world, 10)};
    f.request();
    for (InGame& o : f.others) {
        f.accept(o);
    }
    f.create();
    EXPECT_EQ(f.tagOf(f.founder), kTag);
    int members = 0;
    for (const InGame& o : f.others) {
        members += f.tagOf(o) == kTag ? 1 : 0;
    }
    EXPECT_EQ(members, 1) << "the original takes in one of the players who agreed";
}

TEST(WorldGuildCreate, OnEveryOneOfTheTenIsAMemberAndToldSo)
{
    World world(Guilds(true));
    Founding f{world, JoinAt(world, "lead", 5, true), JoinOthers(world, 10)};
    f.request();
    for (InGame& o : f.others) {
        f.accept(o);
    }
    f.create();
    EXPECT_EQ(f.tagOf(f.founder), kTag);
    for (InGame& o : f.others) {
        EXPECT_EQ(f.tagOf(o), kTag) << o.name;
        EXPECT_EQ(f.player(o)->guild_rank_id, GUILD_RANK_NEW_MEMBER) << o.name;
        EXPECT_EQ(Only(o.client->during(1), OP_GUILD, AC_NEW).size(), 1U) << o.name << " is sent GUILD NEW";
    }
}

TEST(WorldGuildCreate, OnOneWhoLeftBeforeTheMakingIsNotAMember)
{
    World world(Guilds(true));
    Founding f{world, JoinAt(world, "lead", 5, true), JoinOthers(world, 11)};
    f.request();
    for (int i = 0; i < 10; ++i) {
        f.accept(f.others[i]);
    }
    InGame& left = f.others[3];
    left.client->connection().peerClosed(); // leaves the game before the guild is made
    world.tick(kTicksPerSecond);
    f.pump();
    ASSERT_EQ(f.player(left), nullptr) << "still in the game";
    f.accept(f.others[10]); // the eleventh makes up the ten
    f.create();
    for (std::size_t i = 0; i < f.others.size(); ++i) {
        if (i != 3) {
            EXPECT_EQ(f.tagOf(f.others[i]), kTag) << f.others[i].name;
        }
    }
    world.tick(kTicksPerSecond);
    EXPECT_NE(Column(world, left.characterId, "ident_guild"), kTag) << "the saved row of the one who left";
}

TEST(WorldGuildCreate, OnOneInAGuildByThenKeepsIt)
{
    World world(Guilds(true));
    Founding f{world, JoinAt(world, "lead", 5, true), JoinOthers(world, 10)};
    f.request();
    for (InGame& o : f.others) {
        f.accept(o);
    }
    // In a guild of their own by the time the guild is made (a state the original's paths clear: the test sets it).
    f.player(f.others[0])->guild_tag = "OTH";
    f.create();
    EXPECT_EQ(f.tagOf(f.others[0]), "OTH");
    for (std::size_t i = 1; i < f.others.size(); ++i) {
        EXPECT_EQ(f.tagOf(f.others[i]), kTag) << f.others[i].name;
    }
}

} // namespace
} // namespace verity::test
