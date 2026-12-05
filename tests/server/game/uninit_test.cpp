// SEMANTICS.md S-UNINIT: the values BCB5 gave the locals the units read before setting (ADAPTATIONS.md A-UNINIT-n).
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "Doorcontrol.h"
#include "MainForm.h"
#include "Mysqlcontrols.h"
#include "Mysqlthread.h"
#include "Npc.h"
#include "Player.h"
#include "Players.h"
#include "Quest.h"
#include "Settings.h"
#include "net/Connection.h"

namespace {

class NoConnection final : public verity::net::Connection {
public:
    void start(Handlers /*handlers*/) override {}
    void send(std::string /*bytes*/) override {}
    void close() override {}
    std::string remoteAddress() const override { return "127.0.0.1"; }
    bool isWebSocket() const override { return false; }
};

// Players on one map; each needs a socket stand-in for its id.
class OnlinePlayers : public ::testing::Test {
protected:
    OnlinePlayers() = default;
    OnlinePlayers(const OnlinePlayers&) = delete;
    OnlinePlayers(OnlinePlayers&&) = delete;
    OnlinePlayers& operator=(const OnlinePlayers&) = delete;
    OnlinePlayers& operator=(OnlinePlayers&&) = delete;

    Player* add(int id, int map)
    {
        sockets_.push_back(std::make_unique<TCustomWinSocket>(nullptr, std::make_shared<NoConnection>(), id));
        auto* player = new Player(sockets_.back().get());
        player->map_id = map;
        player->guild_inviter_id = -1;
        players_.players.push_back(player);
        return player;
    }

    ~OnlinePlayers() override
    {
        for (Player* player : players_.players) {
            delete player;
        }
    }

    Players players_{nullptr, nullptr};

private:
    std::vector<std::unique_ptr<TCustomWinSocket>> sockets_;
};

constexpr int kGuildlessCountStart = 4208286; // where 0.0.28's uninitialised count started (A-UNINIT-2)

TEST_F(OnlinePlayers, CountGuildlessOnMapStartsWhereTheOriginalDid)
{
    Player* leader = add(1, 5);
    EXPECT_EQ(players_.CountGuildlessOnMap(leader), kGuildlessCountStart);
    add(2, 5);
    add(3, 5)->guild_tag = "AB"; // in a guild: not counted
    add(4, 6);                   // another map
    EXPECT_EQ(players_.CountGuildlessOnMap(leader), kGuildlessCountStart + 1);
    // So the guild request's "fewer than 10 players without a guild here" refusal never fired.
    EXPECT_FALSE(players_.CountGuildlessOnMap(leader) < 10);
}

// Oracle run D2 (s31): of 13 invited players only the first in the list was sent the new guild's GUILD/NEW, so the
// original's count started at 10 or more and the loop stopped after one.
TEST_F(OnlinePlayers, GuildSetMemberInfoTakesOnlyTheFirstInvitedPlayer)
{
    Player* leader = add(1, 5);
    add(2, 5); // not invited
    for (int id = 3; id <= 15; ++id) {
        add(id, 5)->guild_inviter_id = leader->player_id;
    }
    players_.GuildSetMemberInfo(leader, "Guild", "GLD");
    std::vector<int> joined;
    for (Player* player : players_.players) {
        if (player != leader && player->guild_tag == "GLD") {
            joined.push_back(player->player_id);
            EXPECT_EQ(player->guild_inviter_id, -1);
        }
    }
    EXPECT_EQ(joined, std::vector<int>{3});
}

TEST(DatabaseTryShutdown, ARunningThreadGivesFalse)
{
    GUI = new TGUI(nullptr);
    auto* db = new mySQLdb();
    // A stand-in worker that never runs, so its Suspended flag is the test's to set.
    db->worker_thread = new MySQLthread(nullptr, nullptr, nullptr, db->task_queue, true);
    db->worker_thread->Suspended = false;
    EXPECT_FALSE(db->Database_TryShutdown()); // A-UNINIT-1: the path that fell off the end
    db->worker_thread->Suspended = true;
    EXPECT_TRUE(db->Database_TryShutdown());
}

// A-UNINIT-5, 6 and 7: members the original never set, so they read the zeroed heap's 0. The zeroed operator new
// hides a missing set from these tests; valgrind, whose operator new replaces the zeroed one, shows the read before
// the fix.
TEST(UnsetMembers, ADoorControllerHasNoTickYet)
{
    auto doors = std::make_unique<DoorController>(nullptr);
    EXPECT_EQ(doors->last_tick.Time, 0);
    EXPECT_EQ(doors->last_tick.Date, 0);
}

TEST(UnsetMembers, ANewNpcHasNoAttackPendingAndNoHpPercent)
{
    auto npc = std::make_unique<Npc>(1, 1, 5, 5, 0, 0, 10);
    EXPECT_FALSE(npc->attack_pending);
    EXPECT_EQ(npc->hp_percent, 0);
}

// A-UNINIT-8: a connection still at the login stands on no tile; the step's check for a player on the tile it goes
// to (IsPlayerAt) reads every connection's tile, and the action queue reads the flag before its first action.
TEST_F(OnlinePlayers, AConnectionAtTheLoginStandsOnNoTileAndHasNoFastAction)
{
    Player* login = add(1, 0);
    EXPECT_EQ(login->x, 0);
    EXPECT_EQ(login->y, 0);
    EXPECT_FALSE(login->fast_action);
    EXPECT_FALSE(players_.IsPlayerAt(1, 0, 0)) << "map 0: on no map";
}

// A-UNINIT-9: a quest whose file has no version line (or no file) keeps the version it was made with.
TEST(UnsetMembers, AQuestWithNoVersionLineHasVersionZero)
{
    auto quest = std::make_unique<Quest>(1);
    EXPECT_EQ(quest->version, 0);
}

TEST(UnsetMembers, AServerIniWithoutTheirKeysGivesZero)
{
    auto settings = std::make_unique<Settings>(); // the tests run where there is no config/server.ini
    EXPECT_EQ(settings->GetGroupMax(), 0);
    EXPECT_EQ(settings->group_balance, 0);
    EXPECT_EQ(settings->GetSqlSmart(), 0);
    EXPECT_EQ(settings->db_shutdown, 0);
}

} // namespace
