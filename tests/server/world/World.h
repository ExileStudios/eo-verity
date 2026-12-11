// The whole server in the test process (docs/server/BUILD.md, "The developer suite"): the original units, the port's
// database, timers and sockets, with no listener, no port, no other process and no game data. A World is what
// main.cpp builds, with three stand-ins:
//   - connections are FakeConnection objects handed to the server socket (TServerSocket::attachInProcess);
//   - the 10 ms game timer fires only when the test calls tick(), and Now() reads a clock that each tick moves on
//     by the timer's interval, so cooldowns and action spacing are exact;
//   - the folder is a new temporary one with an empty SQLite database (the schema verity-dbtool init writes), and
//     the world the game loads from it is empty: a test adds its maps, items and npcs in memory (WorldData.h).
// One World at a time per process (the units keep their state in globals, GUI first of all).
#pragma once

#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "net/Connection.h"
#include "npctalk/NpcTalk.h"
#include "versions/Versions.h"
#include "world/WorldData.h"

class TGUI;

namespace verity::test {

struct Packet {
    int family = 0;
    int action = 0;
    std::string data;
};

class World;

// A connection as the server sees one: what it sends is kept for the test, what the test sends is delivered at once
// on the test thread (the loop thread, as a listener's read would run).
class FakeConnection : public net::Connection {
public:
    FakeConnection(std::string address, bool websocket) : address_(std::move(address)), websocket_(websocket) {}
    void start(Handlers handlers) override { handlers_ = std::move(handlers); }
    void send(std::string bytes) override;
    void close() override { closed_ = true; }
    void sendText(std::string text) override { texts.push_back(std::move(text)); }
    bool socketClosed() const override { return closed_; }
    std::string remoteAddress() const override { return address_; }
    bool isWebSocket() const override { return websocket_; }

    void deliver(const std::string& bytes);
    void peerClosed();
    bool closed() const { return closed_; }

    std::string received; // NOLINT(misc-non-private-member-variables-in-classes): bytes from the server, not read yet
    std::vector<std::string> texts; // NOLINT(misc-non-private-member-variables-in-classes)

private:
    std::string address_;
    bool websocket_;
    bool closed_ = false;
    Handlers handlers_;
};

// A game client over a FakeConnection: the init handshake, encoded packets, and waits that run the world.
class Client {
public:
    Client(World& world, std::shared_ptr<FakeConnection> connection) : world_(world), connection_(std::move(connection))
    {
    }

    // The init packet; the server's raw init reply (no accept sent). Empty if none came.
    std::string hello(int major = 0, int minor = 0, int patch = 28, const std::string& hdid = "1234567890");
    // hello and the accept; fails the test when the init was refused.
    std::string init(int major = 0, int minor = 0, int patch = 28, const std::string& hdid = "1234567890");
    void send(int family, int action, const std::string& data);
    // send without waiting for the database thread first: a request that comes while it works, as a real client's
    // does (also from a call World::post queued).
    void sendAtOnce(int family, int action, const std::string& data);
    // The next raw (unencoded) packet, running the world until one comes or `ticks` game ticks passed.
    std::optional<std::string> nextRaw(int ticks = 300);
    // The next packet, running the world (ticks and the database) until one comes or `ticks` game ticks passed.
    std::optional<Packet> next(int ticks = 300);
    // The next packet of this family and action (others are kept in skipped); fails the test if none comes.
    Packet expect(int family, int action, int ticks = 300);
    // Every packet that comes while the world runs `ticks` ticks.
    std::vector<Packet> during(int ticks);
    bool closed() const { return connection_->closed(); }
    FakeConnection& connection() { return *connection_; }

    bool answerPings = true;     // NOLINT(misc-non-private-member-variables-in-classes): as a client does
    std::vector<Packet> skipped; // NOLINT(misc-non-private-member-variables-in-classes)
    int playerId = 0;            // NOLINT(misc-non-private-member-variables-in-classes)

private:
    std::optional<std::string> rawPacket();
    std::optional<Packet> decoded();

    World& world_;
    std::shared_ptr<FakeConnection> connection_;
    int seqStart_ = 0;
    int count_ = 0;
    int serverMultiple_ = 0;
    int clientMultiple_ = 0;
};

class World {
public:
    struct Options {
        versions::ClientSet clients;        // the default: 0.0.28 alone, as 1.0.0
        versions::V03Settings v03;          // [v03], defaults
        bool refusedStepRefresh = true;     // [server] refused_step_refresh
        bool viewEdgeUpdates = false;       // [server] view_edge_updates
        bool ignoreWarpLevels = false;      // [game] ignore_warp_levels
        bool countLevelUpKills = false;     // [game] count_levelup_kills
        bool restoreHpOnRespawn = false;    // [game] restore_hp_on_respawn
        bool dropStaleTrades = false;       // [game] drop_stale_trades
        bool actionTimerCountsDate = false; // [game] action_timer_counts_date
        bool guildCreateAllMembers = false; // [game] guild_create_all_members
        npctalk::Settings npcTalk;          // [game] npc_talk_* (A-NPCTALK); the defaults: the original's
        bool slnEnabled = false;            // [sln] enabled (A-SLN)
        std::string slnBotAccounts;         // [sln] bot_accounts
        bool activityLog = false; // [server] activity_log: its lines go to log() as "activity: HH:MM:SS ...", the
                                  // time of day of the world's clock
        WorldData data;           // the pub records (one class by default)
        // Runs on the new database before the server opens it (a schema change, a trigger, rows).
        std::function<void(const std::filesystem::path& sqlite)> prepareDatabase;
        // Writes files into the server folder before start-up (config/server.ini ...), from text the test owns.
        std::function<void(const std::filesystem::path& root)> prepareFolder;
        // A test of a start-up the server refuses (an arena file, A-ARENAS): a terminated start-up is not a failure.
        bool startupMayStop = false;
    };

    World();
    explicit World(const Options& options);
    ~World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;
    World(World&&) = delete;
    World& operator=(World&&) = delete;

    // A new connection from `address`, accepted as a listener would accept it.
    Client& connect(const std::string& address = "10.1.2.3", bool websocket = true);
    // Fires the game timer `fires` times (each moves Now() on by its interval) and runs what the loop has.
    void tick(int fires = 1);
    // Runs the loop, with no tick, until the database thread has nothing left (or a second passed).
    void settle();
    // The server log (log lines, message boxes, unhandled exceptions, database errors), in order.
    const std::vector<std::string>& log() const;
    TGUI& gui();
    const std::filesystem::path& root() const { return root_; }
    const std::filesystem::path& database() const { return database_; }
    // Runs one call on the loop and waits (the database thread's Synchronize).
    void runPending();
    // Queues `call` on the loop from any thread, as a connection's read is queued: runPending runs it, in turn with
    // the database thread's results.
    void post(std::function<void()> call);
    // The longest one database result's callback held the loop since the last call, in ms; starts again from 0.
    double takeLongestCallbackMs();

private:
    struct Loop;
    std::unique_ptr<Loop> loop_;
    std::filesystem::path root_;
    std::filesystem::path database_;
    std::filesystem::path previousCwd_;
    std::deque<std::unique_ptr<Client>> clients_;
};

// The clock the world moves: milliseconds since the start of 2007-01-01, read by Now() (Sysutils::SetLocalClock).
long long WorldClockMs();

} // namespace verity::test
