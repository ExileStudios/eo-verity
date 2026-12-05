// ADAPTATIONS.md A-PWTHREAD: under [security] password_hash = argon2id, the password work of a login, an account's
// create and a password change (Argon2id: tens of ms and 19 MiB each) is done on the database thread, before its
// result is handed to the game thread. Every other player's packets go on while it runs, and each reply is the one,
// and comes in the order, the check on the game thread gave (BACKLOG 1.3.1 item 13).
#include "world/Flows.h"
#include "world/Game.h"
#include "world/Protocol.h"
#include "world/World.h"

#include "Packets.h"
#include "Playercommand.h"
#include "db/Database.h"
#include "db/PasswordStore.h"
#include "security/Password.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace verity::test {
namespace {

using Clock = std::chrono::steady_clock;

double msSince(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// The policy eshost runs: [security] password_hash = argon2id with the defaults (OWASP's 19 MiB, 2 passes).
security::PasswordPolicy defaultArgon2id()
{
    security::PasswordPolicy p;
    p.scheme = security::Scheme::Argon2id;
    return p;
}

// A cheaper Argon2id for the tests that check replies, not time.
security::PasswordPolicy fastArgon2id()
{
    security::PasswordPolicy p = defaultArgon2id();
    p.memoryKib = 8192;
    p.iterations = 1;
    return p;
}

World::Options withHashColumn()
{
    World::Options o;
    o.prepareDatabase = [](const std::filesystem::path& sqlite) {
        auto c = db::MakeSqliteConnection(sqlite.string());
        c->open();
        db::AddPasswordHashColumn(*c);
    };
    return o;
}

// Puts the policy back for the next test in the process.
struct PolicyGuard {
    PolicyGuard() = default;
    PolicyGuard(const PolicyGuard&) = delete;
    PolicyGuard& operator=(const PolicyGuard&) = delete;
    PolicyGuard(PolicyGuard&&) = delete;
    PolicyGuard& operator=(PolicyGuard&&) = delete;
    ~PolicyGuard() { security::SetPolicy(security::PasswordPolicy{}); }
};

void exec(World& world, const std::string& sql)
{
    auto c = db::MakeSqliteConnection(world.database().string());
    c->open();
    c->exec(sql);
}

std::optional<std::string> storedHash(World& world, const std::string& account)
{
    auto c = db::MakeSqliteConnection(world.database().string());
    c->open();
    const auto r = c->query("SELECT password_hash FROM endl_accounts WHERE account = '" + account + "'");
    return r->rows.empty() ? std::nullopt : r->rows[0][0];
}

// The account's row is written by the database thread after the create's reply: wait for it.
void waitForAccount(World& world, const std::string& account)
{
    auto c = db::MakeSqliteConnection(world.database().string());
    c->open();
    const std::string find = "SELECT ident FROM endl_accounts WHERE account = '" + account + "'";
    for (int tries = 0; tries < 30 && c->query(find)->rows.empty(); ++tries) {
        world.settle();
    }
}

int changePassword(Client& c, const std::string& account, const std::string& old, const std::string& now)
{
    c.send(OP_ACCOUNT, AC_UPDATE, eo::Fields({account, old, now}));
    const Packet reply = c.expect(OP_ACCOUNT, AC_RESULT);
    return static_cast<int>(eo::DecodeNumber(reply.data.substr(0, 2)));
}

double percentile(std::vector<double> samples, double p)
{
    if (samples.empty()) {
        return 0;
    }
    std::sort(samples.begin(), samples.end());
    const auto at = static_cast<std::size_t>(p * static_cast<double>(samples.size() - 1));
    return samples[at];
}

// The eshost report: with logins in a loop, another player's refresh round trip went from about 2 ms to 50-210 ms.
// Here one connection logs in again and again (a wrong password: each is a full Argon2id verify), while an in-game
// player's refresh is queued on the loop every 1 to 4 ms, as its socket's read is, and timed until its reply is sent.
TEST(LoginWork, AnotherPlayersRefreshStaysFastWhileLoginsRun)
{
    PolicyGuard guard;
    World world(withHashColumn());
    InGame b = Join(world, "probe", {});
    Client& a = world.connect("10.0.0.7");
    a.init();
    security::SetPolicy(defaultArgon2id());
    ASSERT_EQ(CreateAccount(world, a, {"loginloop"}), AccountReply_Created);
    waitForAccount(world, "loginloop");

    // What one check costs on this build (the measure the fix rests on).
    const std::optional<std::string> hash = storedHash(world, "loginloop");
    ASSERT_TRUE(hash.has_value() && !hash->empty());
    std::vector<double> verifies;
    for (int i = 0; i < 5; ++i) {
        const auto start = Clock::now();
        EXPECT_FALSE(security::Verify(*hash, "wrongpass"));
        verifies.push_back(msSince(start));
    }
    std::printf("argon2id verify (m=19456 KiB, t=2): median %.1f ms\n", percentile(verifies, 0.5));

    std::atomic<bool> measuring{true};
    std::vector<double> roundTrips; // touched only on the loop (this thread, in runPending)
    const std::string refresh(1, static_cast<char>(eo::kBreak));
    std::mt19937 random(20261202U);
    std::uniform_int_distribution<int> spacing(0, 3000);
    std::thread prober([&] {
        while (measuring) {
            const auto posted = Clock::now();
            world.post([&, posted] {
                if (!measuring) {
                    return;
                }
                const std::size_t before = b.client->connection().received.size();
                b.client->sendAtOnce(OP_REFRESH, AC_REQUEST, refresh);
                if (b.client->connection().received.size() > before) {
                    roundTrips.push_back(msSince(posted));
                }
            });
            // 1 to 4 ms at random, waited by the clock: a sleep wakes on the host's timer ticks, the same ticks the
            // database thread's 25 ms sleep wakes on, and the probes would keep missing the callbacks.
            const auto next = posted + std::chrono::microseconds(1000 + spacing(random));
            while (measuring && Clock::now() < next) {
                std::this_thread::yield();
            }
        }
    });
    world.takeLongestCallbackMs();
    for (int i = 0; i < 12; ++i) {
        EXPECT_EQ(Login(a, "loginloop", "wrongpass").code, LoginReply_WrongUserPassword);
    }
    EXPECT_EQ(Login(a, "loginloop", "secret1").code, LoginReply_Ok);
    const double longestCallback = world.takeLongestCallbackMs();
    measuring = false;
    prober.join();
    world.runPending();

    const double p50 = percentile(roundTrips, 0.5);
    const double p95 = percentile(roundTrips, 0.95);
    const double worst = percentile(roundTrips, 1.0);
    std::printf("refresh round trip during 13 logins: %zu samples, p50 %.2f ms, p95 %.2f ms, max %.2f ms; longest "
                "database callback %.2f ms\n",
                roundTrips.size(), p50, p95, worst, longestCallback);
    ASSERT_GT(roundTrips.size(), 20U);
    // What the server holds the loop for: one database callback, the longest any probe could wait behind it. The
    // round trip's median is the probe's own time; its tail on a host whose cores are all busy is the host's
    // scheduling of a below-normal test process (printed, not checked: no flaky tests).
    EXPECT_LT(longestCallback, 10.0);
    EXPECT_LT(p50, 10.0);
}

// Each kind of password work, done once: no database result's callback does it on the loop. The loop is this thread
// (World::runPending runs every callback here), so the proof is the count of Argon2id runs this thread made: none.
// A count, not a time: a 10 ms bound on the longest callback once failed at 40 ms on a host busy at idle priority,
// where the scheduler, not the server, took the time. The longest callback is still printed.
TEST(LoginWork, NoCallbackDoesTheArgon2idWorkItself)
{
    PolicyGuard guard;
    World world(withHashColumn());
    Client& old = world.connect("10.0.0.1");
    old.init();
    ASSERT_EQ(CreateAccount(world, old, {"legacyone"}), AccountReply_Created); // under legacy: no hash yet
    waitForAccount(world, "legacyone");
    security::SetPolicy(defaultArgon2id());
    world.takeLongestCallbackMs();
    std::uint64_t runs = security::Argon2idRunsOnThisThread();
    const auto onTheLoop = [&runs] {
        const std::uint64_t now = security::Argon2idRunsOnThisThread();
        const std::uint64_t made = now - runs;
        runs = now;
        return made;
    };

    Client& c = world.connect("10.0.0.2");
    c.init();
    ASSERT_EQ(CreateAccount(world, c, {"hashedone"}), AccountReply_Created); // the create's hash
    waitForAccount(world, "hashedone");
    EXPECT_EQ(onTheLoop(), 0U) << "the create";
    ASSERT_EQ(Login(c, "hashedone", "secret1").code, LoginReply_Ok); // a verify
    EXPECT_EQ(onTheLoop(), 0U) << "the login";
    ASSERT_EQ(changePassword(c, "hashedone", "secret1", "secret2"), AccountReply_Changed); // a verify and a hash
    world.settle();
    EXPECT_EQ(onTheLoop(), 0U) << "the change";

    ASSERT_EQ(Login(old, "legacyone", "secret1").code, LoginReply_Ok); // upgrade_on_login: the rehash
    world.settle();
    EXPECT_EQ(onTheLoop(), 0U) << "the upgrade";
    std::printf("longest database callback over the four: %.2f ms\n", world.takeLongestCallbackMs());
    const std::optional<std::string> upgraded = storedHash(world, "legacyone");
    ASSERT_TRUE(upgraded.has_value());
    EXPECT_TRUE(security::Verify(*upgraded, "secret1"));
    const std::optional<std::string> changed = storedHash(world, "hashedone");
    ASSERT_TRUE(changed.has_value());
    EXPECT_TRUE(security::Verify(*changed, "secret2"));
    // the count sees this thread's work: the two checks just made
    EXPECT_EQ(onTheLoop(), 2U);
}

// Every reply of the login, the create and the password change, in order, the same under argon2id as under legacy
// (the original's own comparison on the game thread).
std::vector<int> replyScript(bool argon2id)
{
    PolicyGuard guard;
    World world(withHashColumn());
    if (argon2id) {
        security::SetPolicy(fastArgon2id());
    }
    std::vector<int> codes;
    Client& c = world.connect("10.0.0.1");
    c.init();
    codes.push_back(CreateAccount(world, c, {"scriptone"}));
    waitForAccount(world, "scriptone");
    Client& taken = world.connect("10.0.0.5");
    taken.init();
    codes.push_back(CreateAccount(world, taken, {"scriptone"})); // Exists
    codes.push_back(Login(c, "nosuchname", "secret1").code);
    codes.push_back(Login(c, "scriptone", "wrongpass").code);
    codes.push_back(Login(c, "scriptone", "").code);
    codes.push_back(Login(c, "scriptone", "SECRET1").code); // the original lower-cases what is typed
    codes.push_back(changePassword(c, "scriptone", "wrongpass", "secret2"));
    codes.push_back(changePassword(c, "scriptone", "secret1", "secret2"));
    world.settle();
    Client& d = world.connect("10.0.0.2");
    d.init();
    codes.push_back(Login(d, "scriptone", "secret1").code);
    codes.push_back(Login(d, "scriptone", "secret2").code); // c is still on the account
    c.connection().peerClosed();
    world.tick(kTicksPerSecond * 3);
    Client& e = world.connect("10.0.0.3");
    e.init();
    exec(world, "UPDATE endl_accounts SET banned = 1 WHERE account = 'scriptone'");
    codes.push_back(Login(e, "scriptone", "secret2").code);
    world.tick(kTicksPerSecond);
    exec(world, "UPDATE endl_accounts SET banned = 0 WHERE account = 'scriptone'");
    Client& f = world.connect("10.0.0.4");
    f.init();
    codes.push_back(Login(f, "scriptone", "wrongpass").code);
    codes.push_back(Login(f, "scriptone", "secret2").code);
    return codes;
}

TEST(LoginWork, TheRepliesAndTheirOrderAreTheOriginals)
{
    const std::vector<int> legacy = replyScript(false);
    const std::vector<int> hashed = replyScript(true);
    const std::vector<int> expected = {AccountReply_Created,
                                       AccountReply_Exists,
                                       LoginReply_WrongUser,
                                       LoginReply_WrongUserPassword,
                                       LoginReply_WrongUserPassword,
                                       LoginReply_Ok,
                                       AccountReply_ChangeFailed,
                                       AccountReply_Changed,
                                       LoginReply_WrongUserPassword,
                                       LoginReply_LoggedIn,
                                       LoginReply_Banned,
                                       LoginReply_WrongUserPassword,
                                       LoginReply_Ok};
    EXPECT_EQ(legacy, expected);
    EXPECT_EQ(hashed, legacy);
}

// Requests sent at once, before a reply: their answers come in the order the game thread gave before the change.
TEST(LoginWork, RequestsSentTogetherAreAnsweredInTheirOrder)
{
    PolicyGuard guard;
    World world(withHashColumn());
    security::SetPolicy(defaultArgon2id());
    Client& c = world.connect("10.0.0.1");
    c.init();
    ASSERT_EQ(CreateAccount(world, c, {"togetherone"}), AccountReply_Created);
    waitForAccount(world, "togetherone");
    Client& other = world.connect("10.0.0.2");
    other.init();
    ASSERT_EQ(CreateAccount(world, other, {"togethertwo"}), AccountReply_Created);
    waitForAccount(world, "togethertwo");
    world.settle();
    // two players' logins queued behind each other on the database thread
    c.sendAtOnce(OP_LOGIN, AC_REQUEST, eo::Fields({"togetherone", "wrongpass"}));
    other.sendAtOnce(OP_LOGIN, AC_REQUEST, eo::Fields({"togethertwo", "secret1"}));
    const Packet first = c.expect(OP_LOGIN, AC_RESULT);
    const Packet second = other.expect(OP_LOGIN, AC_RESULT);
    EXPECT_EQ(eo::DecodeNumber(first.data.substr(0, 2)), static_cast<unsigned long>(LoginReply_WrongUserPassword));
    EXPECT_EQ(eo::DecodeNumber(second.data.substr(0, 2)), static_cast<unsigned long>(LoginReply_Ok));
    // and the player's own next request, sent after its login was answered, finds the login done
    c.send(OP_LOGIN, AC_REQUEST, eo::Fields({"togetherone", "secret1"}));
    EXPECT_EQ(eo::DecodeNumber(c.expect(OP_LOGIN, AC_RESULT).data.substr(0, 2)),
              static_cast<unsigned long>(LoginReply_Ok));
}

// A connection that closes while the database thread checks its password: the result finds no player and is dropped,
// as any query's result for a closed connection is; the next player logs in.
TEST(LoginWork, AConnectionThatClosesDuringItsCheckIsDropped)
{
    PolicyGuard guard;
    World world(withHashColumn());
    security::SetPolicy(defaultArgon2id());
    Client& c = world.connect("10.0.0.1");
    c.init();
    ASSERT_EQ(CreateAccount(world, c, {"closingone"}), AccountReply_Created);
    waitForAccount(world, "closingone");
    world.settle();
    c.sendAtOnce(OP_LOGIN, AC_REQUEST, eo::Fields({"closingone", "secret1"}));
    c.connection().peerClosed();
    world.tick(kTicksPerSecond);
    for (const std::string& line : world.log()) {
        EXPECT_EQ(line.find("unhandled exception"), std::string::npos) << line;
    }
    Client& d = world.connect("10.0.0.2");
    d.init();
    EXPECT_EQ(Login(d, "closingone", "secret1").code, LoginReply_Ok);
}

} // namespace
} // namespace verity::test
