// In the game, in the in-process world: A-TRADESTALE, [game] drop_stale_trades. Two players open a trade (TRADE
// REQUEST, TRADE ACCEPT: TRADE OPEN to both) and the second closes it (TRADE CLOSE: the first is told). Then the first
// sends what its client sends when its agree, add or remove crosses that close on the wire. Off (the default): the
// handler returns false and the server closes the first player's connection, as in the original. On: the packet is
// dropped and the first player gets TRADE CLOSE with its own id, its connection open, its trade cleared.
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Packets.h"
#include "Player.h"
#include "Players.h"

#include <gtest/gtest.h>

#include <map>
#include <string>

namespace verity::test {
namespace {

int at(const std::string& d, std::size_t from, std::size_t width)
{
    return static_cast<int>(eo::DecodeNumber(d.substr(from, width)));
}

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

std::map<std::string, std::string> At(int x)
{
    return {{"nav_map", "2"}, {"nav_x", std::to_string(x)}, {"nav_y", "5"}};
}

World::Options Options(bool on)
{
    World::Options o;
    o.dropStaleTrades = on;
    o.data.maps[2] = MapSpec{}; // map 1 is server.ini's jail map, where a trade request closes the connection
    return o;
}

// a and b side by side, their trade opened by a and closed by b; a has heard the close
struct ClosedTrade {
    InGame a;
    InGame b;
};

ClosedTrade OpenAndClose(World& world)
{
    ClosedTrade t{Join(world, "tra", At(5)), Join(world, "trb", At(6))};
    const int aId = t.a.client->playerId;
    const int bId = t.b.client->playerId;
    t.a.client->send(OP_TRADE, AC_REQUEST, n(138, 1) + n(bId, 2));
    EXPECT_EQ(at(t.b.client->expect(OP_TRADE, AC_REQUEST).data, 1, 2), aId) << "b is asked by a";
    t.b.client->send(OP_TRADE, AC_CONFIRM, n(0, 1) + n(aId, 2));
    t.a.client->expect(OP_TRADE, AC_OPEN);
    t.b.client->expect(OP_TRADE, AC_OPEN);
    t.b.client->send(OP_TRADE, AC_CLOSE, n(0, 1));
    EXPECT_EQ(at(t.a.client->expect(OP_TRADE, AC_CLOSE).data, 0, 2), bId) << "a is told b closed it";
    return t;
}

// What a stale packet of `action` with `data` does to a: closed, or the TRADE CLOSE it got (its id; -1 for none)
struct Stale {
    bool closed = false;
    int closeId = -1;
    int partnerAfter = 0;
};

Stale SendStale(bool on, int action, const std::string& data)
{
    Stale s;
    World world(Options(on));
    ClosedTrade t = OpenAndClose(world);
    t.a.client->send(OP_TRADE, action, data);
    for (const Packet& p : t.a.client->during(30)) {
        if (p.family == OP_TRADE && p.action == AC_CLOSE) {
            s.closeId = at(p.data, 0, 2);
        }
    }
    s.closed = t.a.client->closed();
    const Player* player = s.closed ? nullptr : world.gui().players->GetById(t.a.client->playerId);
    if (player != nullptr) {
        s.partnerAfter = player->trade_partner_id;
        EXPECT_FALSE(player->trade_accepted);
        EXPECT_TRUE(player->trade_items.empty());
    }
    if (!s.closed) {
        EXPECT_EQ(s.closeId, t.a.client->playerId) << "TRADE CLOSE with its own id";
    }
    return s;
}

const std::string kAgree = n(1, 1);
const std::string kAdd = n(1, 2) + n(1, 4); // a gold piece
const std::string kRemove = n(1, 2);

TEST(WorldStaleTrade, OffAnAgreeAfterThePartnersCloseClosesTheConnectionAsTheOriginal)
{
    EXPECT_TRUE(SendStale(false, AC_UPDATE, kAgree).closed);
    EXPECT_TRUE(SendStale(false, AC_DELETE, kRemove).closed);
}

TEST(WorldStaleTrade, OnAnAgreeAddOrRemoveAfterThePartnersCloseKeepsTheConnectionAndClosesTheTrade)
{
    for (const auto& [action, data] : {std::pair<int, std::string>{AC_UPDATE, kAgree}, {AC_ADD, kAdd},
                                       {AC_DELETE, kRemove}}) {
        const Stale s = SendStale(true, action, data);
        EXPECT_FALSE(s.closed) << "action " << action;
        EXPECT_GT(s.closeId, 0) << "action " << action;
        EXPECT_EQ(s.partnerAfter, -1) << "action " << action;
    }
}

// a and b trade; then b asks c and c accepts (the server pairs b with c and leaves a paired with b); then a closes.
// What b's pairing is after a's close, and whether b was told a TRADE CLOSE
struct FormerClose {
    int bPartner = 0;
    int cId = 0;
    bool bToldClose = false;
    bool aClosed = false;
};

FormerClose CloseFromAFormerPartner(bool on)
{
    FormerClose f;
    World world(Options(on));
    InGame a = Join(world, "tra", At(5));
    InGame b = Join(world, "trb", At(6));
    InGame c = Join(world, "trc", At(7));
    const int aId = a.client->playerId;
    const int bId = b.client->playerId;
    f.cId = c.client->playerId;
    b.client->send(OP_TRADE, AC_REQUEST, n(138, 1) + n(aId, 2));
    a.client->expect(OP_TRADE, AC_REQUEST);
    a.client->send(OP_TRADE, AC_CONFIRM, n(0, 1) + n(bId, 2));
    b.client->expect(OP_TRADE, AC_OPEN);
    b.client->send(OP_TRADE, AC_REQUEST, n(138, 1) + n(f.cId, 2));
    c.client->expect(OP_TRADE, AC_REQUEST);
    c.client->send(OP_TRADE, AC_CONFIRM, n(0, 1) + n(bId, 2));
    b.client->expect(OP_TRADE, AC_OPEN);
    c.client->expect(OP_TRADE, AC_OPEN);
    a.client->send(OP_TRADE, AC_CLOSE, n(0, 1));
    for (const Packet& p : b.client->during(30)) {
        f.bToldClose = f.bToldClose || (p.family == OP_TRADE && p.action == AC_CLOSE);
    }
    a.client->during(10);
    f.aClosed = a.client->closed();
    if (const Player* player = world.gui().players->GetById(bId)) {
        f.bPartner = player->trade_partner_id;
    }
    return f;
}

TEST(WorldStaleTrade, OffAFormerPartnersCloseEndsTheTradeItsPartnerHasNowAsTheOriginal)
{
    const FormerClose f = CloseFromAFormerPartner(false);
    EXPECT_EQ(f.bPartner, -1) << "b's trade with c ended on the server";
    EXPECT_TRUE(f.bToldClose);
    EXPECT_FALSE(f.aClosed);
}

TEST(WorldStaleTrade, OnAFormerPartnersCloseLeavesTheTradeItsPartnerHasNow)
{
    const FormerClose f = CloseFromAFormerPartner(true);
    EXPECT_EQ(f.bPartner, f.cId) << "b still trades with c";
    EXPECT_FALSE(f.bToldClose) << "b is told nothing";
    EXPECT_FALSE(f.aClosed);
}

TEST(WorldStaleTrade, OnAShortTradePacketStillClosesTheConnection)
{
    World world(Options(true));
    ClosedTrade t = OpenAndClose(world);
    t.a.client->send(OP_TRADE, AC_ADD, n(1, 2)); // 2 bytes of the 6 an add has
    t.a.client->during(30);
    EXPECT_TRUE(t.a.client->closed());
}

} // namespace
} // namespace verity::test
