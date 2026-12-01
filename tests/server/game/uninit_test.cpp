// SEMANTICS.md S-UNINIT: the values BCB5 gave the locals the units read before setting (ADAPTATIONS.md A-UNINIT-n).
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "MainForm.h"
#include "Mysqlcontrols.h"
#include "Mysqlthread.h"
#include "Player.h"
#include "Players.h"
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

} // namespace
