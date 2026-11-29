// The 0.3.29K client's login screen, in the in-process world (the live twins: packet tests v03_pairs, v03_config,
// v03_config_limits): A-V03-PAIRS's recovery replies and ACCOUNT CONFIG / LOGIN CONFIG, and A-V03-CREATE's limits
// in LOGIN CONFIG.
#include "world/Flows.h"
#include "world/Protocol.h"
#include "world/World.h"

#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

namespace verity::test {
namespace {

constexpr int kActionConfig = 220;

World::Options Mixed()
{
    World::Options o;
    o.clients.v0329 = true;
    return o;
}

// The next packet, which must be of this family and action; its data in hex.
std::string Next(Client& c, int family, int action)
{
    const auto p = c.next();
    if (!p) {
        ADD_FAILURE() << "no packet; expected " << family << "/" << action;
        return {};
    }
    EXPECT_EQ(p->family, family);
    EXPECT_EQ(p->action, action);
    return eo::Hex(p->data);
}

std::string Fields(std::initializer_list<std::string> fields)
{
    std::string out;
    for (const auto& f : fields) {
        out += f + static_cast<char>(eo::kBreak);
    }
    return out;
}

TEST(WorldV03Screen, TheRecoveryRequestsGetTheRepliesOfAServerWithoutRecoveryAndTheConnectionStays)
{
    World world(Mixed());
    Client& a = world.connect("10.5.0.1");
    a.init(0, 3, 29);
    a.send(OP_LOGIN, AC_GET, "R");
    EXPECT_EQ(Next(a, OP_LOGIN, AC_GET), "02fe") << "1: the recovery form opens";
    a.send(OP_LOGIN, AC_NEW, "nobody");
    EXPECT_EQ(Next(a, OP_LOGIN, AC_NEW), "05fe") << "4: Recover Disabled";
    a.send(OP_LOGIN, AC_CONFIRM, "12345");
    EXPECT_EQ(Next(a, OP_LOGIN, AC_CONFIRM), "01fe") << "0: Wrong code";
    a.send(OP_LOGIN, AC_UPDATE, Fields({"nobody", "12345", "secret2"}));
    EXPECT_EQ(Next(a, OP_LOGIN, AC_UPDATE), "01fe") << "0: Recovery Failed";
    a.send(OP_ACCOUNT, AC_CONFIRM,
           eo::EncodeNumber(1, 2) + static_cast<char>(eo::kBreak) + "nobody" + static_cast<char>(eo::kBreak) +
               "a@example.org");
    EXPECT_TRUE(a.during(kTicksPerSecond).empty()) << "the signup code: no reply";
    a.send(OP_LOGIN, AC_GET, "R");
    EXPECT_EQ(Next(a, OP_LOGIN, AC_GET), "02fe");
    EXPECT_FALSE(a.closed());
}

TEST(WorldV03Screen, AnInGamePairBeforeTheGameDropsAZeroThreeConnectionAndTheRecoverRequestAZeroZeroOne)
{
    World world(Mixed());
    Client& b = world.connect("10.5.0.2");
    b.init(0, 3, 29);
    b.send(OP_ADMIN, AC_GET, eo::EncodeNumber(1, 1) + eo::EncodeNumber(1, 2));
    b.during(kTicksPerSecond);
    EXPECT_TRUE(b.closed());
    Client& c = world.connect("10.5.0.3");
    c.init(0, 0, 28);
    c.send(OP_LOGIN, AC_GET, "R");
    c.during(kTicksPerSecond);
    EXPECT_TRUE(c.closed());
}

TEST(WorldV03Screen, AZeroThreeConnectionGetsAccountConfigAndLoginConfigFirstAndAZeroZeroOneNeither)
{
    World world(Mixed());
    Client& a = world.connect("10.5.0.4");
    a.init(0, 3, 29);
    a.send(OP_ACCOUNT, AC_REQUEST, "cfgaaa");
    EXPECT_EQ(Next(a, OP_ACCOUNT, kActionConfig), "0bfe01") << "10 s, confirmation off";
    EXPECT_EQ(Next(a, OP_ACCOUNT, AC_RESULT).substr(6), "4f4b") << "then the original's OK";
    a.send(OP_LOGIN, AC_REQUEST, Fields({"nosuchname", "secret1"}));
    EXPECT_EQ(Next(a, OP_LOGIN, kActionConfig), "05fe15fe0d") << "4 skins, 20 styles, 12 letters";
    EXPECT_EQ(Next(a, OP_LOGIN, AC_RESULT), "02fe4e4f");

    Client& b = world.connect("10.5.0.5");
    b.init(0, 0, 28);
    b.send(OP_ACCOUNT, AC_REQUEST, "cfgbbb");
    EXPECT_EQ(Next(b, OP_ACCOUNT, AC_RESULT).substr(6), "4f4b");
    b.send(OP_LOGIN, AC_REQUEST, Fields({"nosuchname", "secret1"}));
    EXPECT_EQ(Next(b, OP_LOGIN, AC_RESULT), "02fe4e4f");
}

TEST(WorldV03Screen, LoginConfigCarriesTheV03Limits)
{
    World::Options o = Mixed();
    o.v03.skins = 6;
    o.v03.hairStyles = 30;
    o.v03.nameMaxLength = 14;
    World world(o);
    Client& a = world.connect("10.5.0.6");
    a.init(0, 3, 29);
    a.send(OP_LOGIN, AC_REQUEST, Fields({"nosuchname", "secret1"}));
    EXPECT_EQ(Next(a, OP_LOGIN, kActionConfig), "07fe1ffe0f");
    EXPECT_EQ(Next(a, OP_LOGIN, AC_RESULT), "02fe4e4f");
}

} // namespace
} // namespace verity::test
