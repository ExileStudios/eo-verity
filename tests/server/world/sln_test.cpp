// [sln] in the in-process world (ADAPTATIONS.md A-SLN): what the SLN reads from the game port. With [sln] on, the
// online list is answered before the login (as EOSERV answers it with SLN on), a character of a bot_accounts account
// carries icon 20 there, and the Watchdog's LIST shows it with admin level 20 and its REQUEST "S" leaves it out of the
// online and peak counts. A player in the game is answered by the original, bots and all. With [sln] off (the default)
// nothing changes.
#include "world/Game.h"
#include "world/Protocol.h"

#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace verity::test {
namespace {

constexpr int kRawPlayersList = 9;   // Server_BuildOnlineList's raw reply
constexpr int kRawPlayersNames = 11; // Server_BuildOnlineNames's
constexpr int kRawWatchdogList = 12; // Message_BuildPlayerList's

// Also each request's one-byte body: the original drops a packet with no data (Player_HandlePacket's length check).
const std::string kBreakText(1, static_cast<char>(eo::kBreak));

std::vector<std::string> fields(const std::string& d, std::size_t from)
{
    std::vector<std::string> parts;
    std::size_t start = from;
    while (start < d.size()) {
        const std::size_t at = d.find(kBreakText, start);
        if (at == std::string::npos) {
            parts.push_back(d.substr(start));
            break;
        }
        parts.push_back(d.substr(start, at - start));
        start = at + 1;
    }
    return parts;
}

struct Raw {
    int code = -1;
    std::string data;
};

std::optional<Raw> raw(Client& c, int ticks = 30)
{
    // the raw replies (Client_SendRaw) start with two break bytes; an encoded packet that comes first is passed over
    for (;;) {
        const auto packet = c.nextRaw(ticks);
        if (!packet) {
            return std::nullopt;
        }
        if (packet->size() >= 3 && packet->compare(0, 2, kBreakText + kBreakText) == 0) {
            return Raw{static_cast<unsigned char>((*packet)[2]), packet->substr(3)};
        }
    }
}

struct Listed {
    std::string name;
    int icon = -1; // the online list's icon, or the Watchdog list's admin level
};

// Server_BuildOnlineList: count(2) break, then per player name break title break level(1) icon(1) class(1) guild(3)
// break.
std::vector<Listed> onlineList(const std::string& d)
{
    std::vector<Listed> out;
    const auto parts = fields(d, 3);
    for (std::size_t i = 0; i + 2 < parts.size(); i += 3) {
        out.push_back({parts[i], static_cast<int>(eo::DecodeNumber(parts[i + 2].substr(1, 1)))});
    }
    EXPECT_EQ(static_cast<std::size_t>(eo::DecodeNumber(d.substr(0, 2))), out.size());
    return out;
}

// Message_BuildPlayerList: count(2) break, then per player name break title break level(1) exp(4) gender(1)
// admin(1) break.
std::vector<Listed> watchdogList(const std::string& d)
{
    std::vector<Listed> out;
    const auto parts = fields(d, 3);
    for (std::size_t i = 0; i + 2 < parts.size(); i += 3) {
        out.push_back({parts[i], static_cast<int>(eo::DecodeNumber(parts[i + 2].substr(6, 1)))});
    }
    EXPECT_EQ(static_cast<std::size_t>(eo::DecodeNumber(d.substr(0, 2))), out.size());
    return out;
}

std::map<std::string, int> byName(const std::vector<Listed>& list)
{
    std::map<std::string, int> m;
    for (const auto& l : list) {
        m[l.name] = l.icon;
    }
    return m;
}

struct Counts {
    int online = -1;
    int peak = -1;
};

// The Watchdog's REQUEST "S", from a connection that has not logged in.
Counts watchdogCounts(World& world)
{
    Client& w = world.connect("10.9.9.9");
    w.init();
    w.send(OP_SYSTEM, AC_REQUEST, "S");
    const Packet p = w.expect(OP_SYSTEM, AC_RESULT);
    EXPECT_EQ(p.data.substr(0, 1), "S");
    return {static_cast<int>(eo::DecodeNumber(p.data.substr(3, 2))),
            static_cast<int>(eo::DecodeNumber(p.data.substr(5, 2)))};
}

World::Options slnOn()
{
    World::Options o;
    o.slnEnabled = true;
    o.slnBotAccounts = "walkbot[a-z]";
    return o;
}

// Two players and a bot in the game: walkerhuma and walkerhumb (accounts walkhuma, walkhumb), walkerbota (walkbota).
void populate(World& world)
{
    Join(world, "huma", {});
    Join(world, "bota", {});
    Join(world, "humb", {});
}

TEST(Sln, BeforeLoginTheOnlineListMarksBots)
{
    World world(slnOn());
    populate(world);
    Client& sln = world.connect("10.8.8.8");
    sln.init();
    sln.send(OP_PLAYERS, AC_REQUEST, kBreakText);
    const auto reply = raw(sln);
    ASSERT_TRUE(reply);
    EXPECT_EQ(reply->code, kRawPlayersList);
    const auto list = byName(onlineList(reply->data));
    ASSERT_EQ(list.size(), 3U);
    EXPECT_EQ(list.at("walkerhuma"), 1);
    EXPECT_EQ(list.at("walkerhumb"), 1);
    EXPECT_EQ(list.at("walkerbota"), 20); // the SLN's bot marker: left out of its count

    sln.send(OP_PLAYERS, AC_LIST, kBreakText);
    const auto names = raw(sln);
    ASSERT_TRUE(names);
    EXPECT_EQ(names->code, kRawPlayersNames);
    EXPECT_EQ(eo::DecodeNumber(names->data.substr(0, 2)), 2U);
    EXPECT_NE(names->data.find("walkerhuma"), std::string::npos);
    EXPECT_EQ(names->data.find("walkerbota"), std::string::npos);
}

TEST(Sln, PlayersInTheGameSeeBotsAsPlayers)
{
    World world(slnOn());
    Join(world, "bota", {});
    InGame p = Join(world, "huma", {});
    p.client->send(OP_PLAYERS, AC_REQUEST, kBreakText);
    const auto reply = raw(*p.client);
    ASSERT_TRUE(reply);
    EXPECT_EQ(reply->code, kRawPlayersList);
    const auto list = byName(onlineList(reply->data));
    EXPECT_EQ(list.at("walkerbota"), 1);
    EXPECT_EQ(list.at("walkerhuma"), 1);
}

TEST(Sln, WatchdogMarksAndLeavesOutBots)
{
    World world(slnOn());
    populate(world);
    const Counts counts = watchdogCounts(world);
    EXPECT_EQ(counts.online, 2);
    EXPECT_EQ(counts.peak, 2);

    Client& w = world.connect("10.9.9.8");
    w.init();
    w.send(OP_SYSTEM, AC_LIST, kBreakText);
    const auto reply = raw(w);
    ASSERT_TRUE(reply);
    EXPECT_EQ(reply->code, kRawWatchdogList);
    const auto list = byName(watchdogList(reply->data));
    ASSERT_EQ(list.size(), 3U);
    EXPECT_EQ(list.at("walkerhuma"), 0);
    EXPECT_EQ(list.at("walkerbota"), 20);
}

TEST(Sln, OffByDefaultNothingChanges)
{
    World::Options o;
    o.slnBotAccounts = "walkbot[a-z]"; // without enabled the expression marks no one
    World world(o);
    populate(world);
    const Counts counts = watchdogCounts(world);
    EXPECT_EQ(counts.online, 3);
    EXPECT_EQ(counts.peak, 3);

    Client& w = world.connect("10.9.9.8");
    w.init();
    w.send(OP_SYSTEM, AC_LIST, kBreakText);
    const auto reply = raw(w);
    ASSERT_TRUE(reply);
    EXPECT_EQ(byName(watchdogList(reply->data)).at("walkerbota"), 0);

    // the original answers the online list only in the game
    Client& sln = world.connect("10.8.8.8");
    sln.init();
    sln.send(OP_PLAYERS, AC_REQUEST, kBreakText);
    EXPECT_FALSE(raw(sln, 20));
}

} // namespace
} // namespace verity::test
