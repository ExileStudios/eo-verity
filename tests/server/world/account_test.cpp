// Accounts and characters in the in-process world: the init and version negotiation (A-VERSIONS), the account's
// create and login, the character's create.
#include "world/Flows.h"
#include "world/Protocol.h"
#include "world/World.h"

#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace verity::test {
namespace {

std::string reply3(const std::string& raw)
{
    return raw.size() >= 3 ? raw.substr(0, 3) : raw;
}

TEST(WorldInit, AZeroZeroTwentyEightClientIsAccepted)
{
    World world;
    Client& c = world.connect();
    const std::string reply = c.init();
    EXPECT_EQ(eo::Hex(reply3(reply)), "ffff02");
    EXPECT_FALSE(c.closed());
}

TEST(WorldInit, AnOlderClientGetsTheOriginalsReplyOneAndIsClosed)
{
    World world;
    Client& c = world.connect();
    const std::string reply = c.hello(0, 0, 27);
    EXPECT_EQ(eo::Hex(reply3(reply)), "ffff01");
    world.tick(20);
    EXPECT_TRUE(c.closed());
}

TEST(WorldInit, AZeroThreeClientOnTheDefaultServerGetsReplyTwenty)
{
    World world;
    Client& c = world.connect();
    EXPECT_EQ(eo::Hex(c.hello(0, 3, 29)), "ffff1401");
    world.tick(20);
    EXPECT_TRUE(c.closed());
}

TEST(WorldInit, AMixedServerAcceptsBothClients)
{
    World::Options o;
    o.clients.v0329 = true;
    World world(o);
    EXPECT_EQ(eo::Hex(reply3(world.connect("10.0.0.1").init(0, 0, 28))), "ffff02");
    EXPECT_EQ(eo::Hex(reply3(world.connect("10.0.0.2").init(0, 3, 29))), "ffff02");
}

TEST(WorldAccount, ACreatedAccountLogsInAndAWrongPasswordOrNameDoesNot)
{
    World world;
    Client& c = world.connect();
    c.init();
    ASSERT_EQ(CreateAccount(world, c, {"walkfirst"}), AccountReply_Created);
    EXPECT_EQ(Login(c, "walkfirst", "wrongpass").code, LoginReply_WrongUserPassword);
    EXPECT_EQ(Login(c, "nosuchname", "secret1").code, LoginReply_WrongUser);
    EXPECT_EQ(Login(c, "walkfirst", "secret1").code, LoginReply_Ok);
}

TEST(WorldAccount, ATakenNameIsRefusedAtTheCheck)
{
    World world;
    Client& a = world.connect("10.0.0.1");
    a.init();
    ASSERT_EQ(CreateAccount(world, a, {"walktaken"}), AccountReply_Created);
    Client& b = world.connect("10.0.0.2");
    b.init();
    EXPECT_EQ(CreateAccount(world, b, {"walktaken"}), AccountReply_Exists);
}

TEST(WorldCharacter, ACreatedCharacterIsInTheList)
{
    World world;
    const NewPlayerResult p = NewPlayer(world, "walkchar", "walkerchar");
    EXPECT_GT(p.characterId, 0);
}

TEST(WorldCharacter, ANameOfThreeLettersIsDroppedWithoutAReply)
{
    World world;
    Client& c = world.connect();
    c.init();
    ASSERT_EQ(CreateAccount(world, c, {"walkshort"}), AccountReply_Created);
    ASSERT_EQ(Login(c, "walkshort", "secret1").code, LoginReply_Ok);
    const CharacterResult made = CreateCharacter(world, c, {"abc"});
    EXPECT_FALSE(made.reply.has_value());
    EXPECT_TRUE(c.closed()); // the original's handler returns false: the socket closes
}

} // namespace
} // namespace verity::test
