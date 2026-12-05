// One account, one session; one character, once in the world. A friend's REOSERV let one account log in twice, and
// A-PWTHREAD moved a login's Argon2id work to the database thread, so two logins of one account now overlap for longer.
// What keeps them apart is the original's login callback (Packets.cpp MysqlCallback_Dispatch, DbQueryType_Login): it
// runs on the game thread (MySQLthread::Synchronize), refuses an account with a write pending (IsTaskPending) or a
// connection on it (Players::IsAccountIdentOnline: any connection whose account_ident is the account's, at the
// character list or in the game), and sets account_ident in the same call. Every test runs under legacy passwords and
// under Argon2id. The character half (A-ONECHAR): a character row moved to another account while a session of its
// old account is at the character list (verity-restore's restore of a bot's character does this).
#include "world/Flows.h"
#include "world/Game.h"
#include "world/Protocol.h"
#include "world/World.h"

#include "Classvalues.h"
#include "Itemvalues.h"
#include "MainForm.h"
#include "Mapcontrol.h"
#include "Mysqlcontrols.h"
#include "Npcvalues.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Players.h"
#include "PortResume.h"
#include "Skillvalues.h"
#include "db/Database.h"
#include "db/PasswordStore.h"
#include "net/Connection.h"
#include "resume/Resume.h"
#include "security/Password.h"

#include <ScktComp.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace verity::test {
namespace {

security::PasswordPolicy fastArgon2id()
{
    security::PasswordPolicy p;
    p.scheme = security::Scheme::Argon2id;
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

struct PolicyGuard {
    PolicyGuard() = default;
    PolicyGuard(const PolicyGuard&) = delete;
    PolicyGuard& operator=(const PolicyGuard&) = delete;
    PolicyGuard(PolicyGuard&&) = delete;
    PolicyGuard& operator=(PolicyGuard&&) = delete;
    ~PolicyGuard() { security::SetPolicy(security::PasswordPolicy{}); }
};

int code(const Packet& p)
{
    return p.data.size() >= 2 ? static_cast<int>(eo::DecodeNumber(p.data.substr(0, 2))) : -1;
}

std::string loginPacket(const std::string& account, const std::string& password)
{
    return eo::Fields({account, password});
}

std::optional<int> lookUp(World& world, const std::string& sql)
{
    auto c = db::MakeSqliteConnection(world.database().string());
    c->open();
    const auto r = c->query(sql);
    if (r->rows.empty() || !r->rows[0][0]) {
        return std::nullopt;
    }
    return std::stoi(*r->rows[0][0]);
}

void exec(World& world, const std::string& sql)
{
    auto c = db::MakeSqliteConnection(world.database().string());
    c->open();
    c->exec(sql);
}

struct Account {
    std::string name;
    int ident = 0;
    std::string character; // empty: none
    int characterId = 0;
};

// An account made from its own connection (closed after: an address takes two connections at most), and one
// character on it, written as Join writes one (Game.cpp).
Account makeAccount(World& world, const std::string& name, const std::string& character, const std::string& address)
{
    Client& maker = world.connect(address);
    maker.init();
    EXPECT_EQ(CreateAccount(world, maker, {name}), AccountReply_Created) << name;
    maker.connection().peerClosed();
    world.settle();
    Account a{name, lookUp(world, "SELECT ident FROM endl_accounts WHERE account = '" + name + "'").value_or(0)};
    if (!character.empty()) {
        InsertCharacter(world, name,
                        {{"ident_guild", "0"},
                         {"ident_class", "1"},
                         {"name", character},
                         {"signup", "2007-01-01"},
                         {"gender", "1"},
                         {"hairmodal", "2"},
                         {"haircolor", "1"},
                         {"skincolor", "1"},
                         {"nav_map", "1"},
                         {"nav_x", "1"},
                         {"nav_y", "1"},
                         {"hp_max", "10"},
                         {"hp_now", "10"},
                         {"mp_max", "10"},
                         {"mp_now", "10"},
                         {"sp_max", "20"},
                         {"clientusge", "0"},
                         {"money_bank", "0"}});
        a.character = character;
        a.characterId = lookUp(world, "SELECT ident FROM endl_characters WHERE name = '" + character + "'").value_or(0);
    }
    EXPECT_GT(a.ident, 0);
    return a;
}

Client& connected(World& world, const std::string& address)
{
    Client& c = world.connect(address);
    c.init();
    return c;
}

// The LOGIN RESULT codes a client got while the world ran `ticks` ticks (0: only what is already there).
std::vector<int> loginReplies(Client& c, int ticks, std::vector<Packet>* oks = nullptr)
{
    std::vector<int> codes;
    for (const Packet& p : Only(c.during(ticks), OP_LOGIN, AC_RESULT)) {
        codes.push_back(code(p));
        if (oks != nullptr && code(p) == LoginReply_Ok) {
            oks->push_back(p);
        }
    }
    return codes;
}

// Connections the server holds on the account (account_ident set: at the character list or in the game).
int sessionsOn(World& world, int accountIdent)
{
    const auto& all = world.gui().players->players;
    return static_cast<int>(
        std::count_if(all.begin(), all.end(), [&](const Player* p) { return p->account_ident == accountIdent; }));
}

// Players in the game as the character.
int inWorld(World& world, int characterId)
{
    const auto& all = world.gui().players->players;
    return static_cast<int>(std::count_if(
        all.begin(), all.end(), [&](const Player* p) { return p->logged_in && p->character_id == characterId; }));
}

Player* playerOf(World& world, Client& c)
{
    return world.gui().players->GetById(c.playerId);
}

std::size_t count(const std::string& text, const std::string& what)
{
    std::size_t n = 0;
    for (auto at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size())) {
        ++n;
    }
    return n;
}

// WELCOME REQUEST, then WELCOME MSG with its session: the MSG's reply code (2 entered, 3 refused), or -1 when the
// request was refused or nothing came.
int enter(Client& c, int characterId)
{
    c.send(OP_PLAY, AC_REQUEST, eo::EncodeNumber(static_cast<unsigned long>(characterId), 4));
    const auto selected = Only(c.during(50), OP_PLAY, AC_RESULT);
    if (selected.size() != 1 || code(selected[0]) != 1 || selected[0].data.size() < 4) {
        return -1;
    }
    const auto session = eo::DecodeNumber(selected[0].data.substr(2, 2));
    c.send(OP_PLAY, AC_PLAY,
           eo::EncodeNumber(session, 3) + eo::EncodeNumber(static_cast<unsigned long>(characterId), 4));
    const auto entered = Only(c.during(50), OP_PLAY, AC_RESULT);
    return entered.size() == 1 ? code(entered[0]) : -1;
}

// Runs the loop until `done` holds (or 30 s passed); the game timer does not fire.
template <typename Done> bool runUntil(World& world, Done done)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!done()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        world.runPending();
        std::this_thread::yield();
    }
    return true;
}

void noFault(World& world)
{
    for (const std::string& line : world.log()) {
        EXPECT_EQ(line.find("unhandled exception"), std::string::npos) << line;
    }
}

class DoubleLogin : public ::testing::TestWithParam<bool> {
protected:
    // after the World: its constructor sets the default policy
    void passwords() const
    {
        if (GetParam()) {
            security::SetPolicy(fastArgon2id());
        }
    }

private:
    PolicyGuard guard_;
};

// (a) Two connections from two addresses send the account's right login at once. The second request reaches the
// game thread before the first's result does, so both are in flight together; one is answered Ok, the other LoggedIn.
void raceTwo(bool argon2id, bool secondFirst)
{
    SCOPED_TRACE(secondFirst ? "b's request first" : "a's request first");
    World world(withHashColumn());
    if (argon2id) {
        security::SetPolicy(fastArgon2id());
    }
    const Account acct = makeAccount(world, "twinacct", "twinhero", "10.0.0.1");
    Client& a = connected(world, "10.0.1.1");
    Client& b = connected(world, "10.0.2.1");
    world.settle();
    Client& first = secondFirst ? b : a;
    Client& second = secondFirst ? a : b;
    first.sendAtOnce(OP_LOGIN, AC_REQUEST, loginPacket("twinacct", "secret1"));
    second.sendAtOnce(OP_LOGIN, AC_REQUEST, loginPacket("twinacct", "secret1"));
    // both accepted by the game thread, neither answered: the second is still queued behind the first
    EXPECT_TRUE(a.connection().received.empty());
    EXPECT_TRUE(b.connection().received.empty());
    EXPECT_GE(world.gui().mysql_controls->Db_GetQueuedQueryCount(), 1U);
    std::vector<Packet> oks;
    const std::vector<int> firstGot = loginReplies(first, 2 * kTicksPerSecond, &oks);
    const std::vector<int> secondGot = loginReplies(second, 0, &oks);
    EXPECT_EQ(firstGot, std::vector<int>{LoginReply_Ok});
    EXPECT_EQ(secondGot, std::vector<int>{LoginReply_LoggedIn});
    ASSERT_EQ(oks.size(), 1U);
    EXPECT_EQ(count(oks[0].data, acct.character), 1U);
    EXPECT_EQ(sessionsOn(world, acct.ident), 1);
    // the winner plays; the loser's next try is refused while the winner is on
    EXPECT_EQ(enter(first, acct.characterId), 2);
    EXPECT_EQ(Login(second, "twinacct", "secret1").code, LoginReply_LoggedIn);
    EXPECT_EQ(inWorld(world, acct.characterId), 1);
    EXPECT_EQ(sessionsOn(world, acct.ident), 1);
    noFault(world);
}

TEST_P(DoubleLogin, TwoConnectionsAtOnceGetOneOkAndOneLoggedIn)
{
    raceTwo(GetParam(), false);
    raceTwo(GetParam(), true);
}

// (b) The first connection at the character list, with a character selected (WELCOME REQUEST answered), and in the
// game: a second connection's login is LoggedIn, and the first goes on.
enum class Stage { AtTheList, Selected, InTheGame };

void secondWhileFirstAt(bool argon2id, Stage stage)
{
    World world(withHashColumn());
    if (argon2id) {
        security::SetPolicy(fastArgon2id());
    }
    const Account acct = makeAccount(world, "stageacct", "stagehero", "10.0.0.1");
    Client& a = connected(world, "10.0.1.1");
    ASSERT_EQ(Login(a, "stageacct", "secret1").code, LoginReply_Ok);
    if (stage == Stage::Selected) {
        a.send(OP_PLAY, AC_REQUEST, eo::EncodeNumber(static_cast<unsigned long>(acct.characterId), 4));
        ASSERT_EQ(code(a.expect(OP_PLAY, AC_RESULT)), 1);
    }
    if (stage == Stage::InTheGame) {
        ASSERT_EQ(enter(a, acct.characterId), 2);
    }
    Client& b = connected(world, "10.0.2.1");
    EXPECT_EQ(Login(b, "stageacct", "secret1").code, LoginReply_LoggedIn);
    EXPECT_EQ(sessionsOn(world, acct.ident), 1);
    if (stage != Stage::InTheGame) {
        EXPECT_EQ(enter(a, acct.characterId), 2) << "the first connection goes on";
    }
    EXPECT_EQ(inWorld(world, acct.characterId), 1);
    EXPECT_FALSE(a.closed());
    noFault(world);
}

TEST_P(DoubleLogin, ASecondLoginWhileTheFirstIsAtTheListSelectedOrInTheGameIsLoggedIn)
{
    {
        SCOPED_TRACE("at the character list");
        secondWhileFirstAt(GetParam(), Stage::AtTheList);
    }
    {
        SCOPED_TRACE("a character selected");
        secondWhileFirstAt(GetParam(), Stage::Selected);
    }
    {
        SCOPED_TRACE("in the game");
        secondWhileFirstAt(GetParam(), Stage::InTheGame);
    }
}

// (b) The first login's check has passed (account_ident set) and its own character list query is still pending when
// the second connection's login comes.
TEST_P(DoubleLogin, ASecondLoginWhileTheFirstsCharacterListIsPendingIsLoggedIn)
{
    World world(withHashColumn());
    passwords();
    const Account acct = makeAccount(world, "listacct", "listhero", "10.0.0.1");
    Client& a = connected(world, "10.0.1.1");
    Client& b = connected(world, "10.0.2.1");
    world.settle();
    a.sendAtOnce(OP_LOGIN, AC_REQUEST, loginPacket("listacct", "secret1"));
    ASSERT_TRUE(runUntil(world, [&] { return playerOf(world, a)->account_logged_in; }));
    ASSERT_TRUE(a.connection().received.empty()) << "the character list came already: the case was not reached";
    b.sendAtOnce(OP_LOGIN, AC_REQUEST, loginPacket("listacct", "secret1"));
    std::vector<Packet> oks;
    EXPECT_EQ(loginReplies(a, 2 * kTicksPerSecond, &oks), std::vector<int>{LoginReply_Ok});
    EXPECT_EQ(loginReplies(b, 0), std::vector<int>{LoginReply_LoggedIn});
    ASSERT_EQ(oks.size(), 1U);
    EXPECT_EQ(count(oks[0].data, acct.character), 1U);
    EXPECT_EQ(sessionsOn(world, acct.ident), 1);
    EXPECT_EQ(enter(a, acct.characterId), 2);
    EXPECT_EQ(inWorld(world, acct.characterId), 1);
    noFault(world);
}

// (c) One connection sends its login twice at once: one query (the original drops a player's second query of a kind
// while the first is queued or running, S-DBDEDUPE), one reply, one character list; the session plays.
TEST_P(DoubleLogin, OneConnectionsTwoLoginsAtOnceGetOneList)
{
    World world(withHashColumn());
    passwords();
    const Account acct = makeAccount(world, "dupeacct", "dupehero", "10.0.0.1");
    Client& a = connected(world, "10.0.1.1");
    world.settle();
    a.sendAtOnce(OP_LOGIN, AC_REQUEST, loginPacket("dupeacct", "secret1"));
    a.sendAtOnce(OP_LOGIN, AC_REQUEST, loginPacket("dupeacct", "secret1"));
    std::vector<Packet> oks;
    EXPECT_EQ(loginReplies(a, 2 * kTicksPerSecond, &oks), std::vector<int>{LoginReply_Ok});
    ASSERT_EQ(oks.size(), 1U);
    EXPECT_EQ(count(oks[0].data, acct.character), 1U);
    EXPECT_FALSE(a.closed());
    EXPECT_EQ(sessionsOn(world, acct.ident), 1);
    EXPECT_EQ(enter(a, acct.characterId), 2);
    EXPECT_EQ(inWorld(world, acct.characterId), 1);
    noFault(world);
}

// (c) The second login comes after the first's list: the original closes the connection (a LOGIN on a logged-in
// account is refused with false). No second list, nothing left on the account; the next connection logs in.
TEST_P(DoubleLogin, ALoginAfterTheListClosesTheConnectionAndFreesTheAccount)
{
    World world(withHashColumn());
    passwords();
    const Account acct = makeAccount(world, "againacct", "againhero", "10.0.0.1");
    Client& a = connected(world, "10.0.1.1");
    ASSERT_EQ(Login(a, "againacct", "secret1").code, LoginReply_Ok);
    a.send(OP_LOGIN, AC_REQUEST, loginPacket("againacct", "secret1"));
    EXPECT_TRUE(loginReplies(a, kTicksPerSecond).empty());
    EXPECT_TRUE(a.closed());
    EXPECT_EQ(sessionsOn(world, acct.ident), 0);
    Client& b = connected(world, "10.0.2.1");
    EXPECT_EQ(Login(b, "againacct", "secret1").code, LoginReply_Ok);
    EXPECT_EQ(enter(b, acct.characterId), 2);
    EXPECT_EQ(inWorld(world, acct.characterId), 1);
    noFault(world);
}

// (d) The resume service as main.cpp runs it (A-RESUME), on the world's database and content.
class GameContent final : public resume::ContentSource {
public:
    resume::Content pubs() const override
    {
        const auto ids = [](const auto* values) {
            return resume::PubIds{values->rid[0], values->rid[1], values->num_records};
        };
        return {ids(GUI->item_values), ids(GUI->npc_values), ids(GUI->skill_values), ids(GUI->class_values)};
    }

    std::optional<resume::MapIds> map(int id) const override
    {
        if (id < 1 || static_cast<std::size_t>(id) > GUI->map_control->maps.size()) {
            return std::nullopt;
        }
        const auto& m = GUI->map_control->maps[static_cast<std::size_t>(id) - 1];
        return resume::MapIds{m.checksum_high, m.checksum_low, m.filesize};
    }
};

class ResumeRig {
public:
    explicit ResumeRig(World& world) : world_(world)
    {
        service_ = std::make_unique<resume::Service>(
            resume::Settings{}, db::MakeSqliteConnection(world.database().string()), content_,
            [] { return std::int64_t{1'800'000'000} + WorldClockMs() / 1000; }, [](const std::string&) {});
        service_->start();
        port::SetResumeService(service_.get());
        world.gui().server->setExtensionHandlers(
            [this](Scktcomp::TCustomWinSocket* socket, const std::string& text) {
                for (std::string& reply : service_->onText(&socket->connection(), text)) {
                    socket->connection().sendText(std::move(reply));
                }
            },
            [this](Scktcomp::TCustomWinSocket* socket) { service_->ended(&socket->connection()); });
    }
    ~ResumeRig()
    {
        world_.gui().server->setExtensionHandlers({}, {});
        port::SetResumeService(nullptr);
    }
    ResumeRig(const ResumeRig&) = delete;
    ResumeRig& operator=(const ResumeRig&) = delete;
    ResumeRig(ResumeRig&&) = delete;
    ResumeRig& operator=(ResumeRig&&) = delete;

    // A text frame from the client, answered as main.cpp answers it: the first reply.
    std::string say(Client& c, const std::string& line)
    {
        const auto replies = service_->onText(static_cast<net::Connection*>(&c.connection()), line);
        return replies.empty() ? std::string() : replies.front();
    }

    // The resume request of a client that has loaded this server's content, for the map the character is on.
    std::string resumeLine(const std::string& token, int mapId) const
    {
        const resume::Content c = content_.pubs();
        const auto m = content_.map(mapId).value_or(resume::MapIds{});
        const auto pub = [](const char* name, const resume::PubIds& p) {
            return std::string(" ") + name + "=" + std::to_string(p.rid0) + "," + std::to_string(p.rid1) + "," +
                   std::to_string(p.records);
        };
        return "resume token=" + token + " compat=" + resume::kCompatibilityId + pub("item", c.item) +
               pub("npc", c.npc) + pub("spell", c.spell) + pub("class", c.cls) + " map=" + std::to_string(mapId) + "," +
               std::to_string(m.checksumHigh) + "," + std::to_string(m.checksumLow) + "," + std::to_string(m.size);
    }

private:
    World& world_;
    GameContent content_;
    std::unique_ptr<resume::Service> service_;
};

// A WebSocket player in the game that said hello: its resume token.
std::string playingWithToken(World& world, ResumeRig& rig, Client& c, const Account& acct)
{
    EXPECT_EQ(rig.say(c, "hello ext=1 client=test").rfind("hello ext=1", 0), 0U);
    EXPECT_EQ(Login(c, acct.name, "secret1").code, LoginReply_Ok);
    EXPECT_EQ(enter(c, acct.characterId), 2);
    world.settle();
    for (const std::string& text : c.connection().texts) {
        const std::string prefix = "token value=";
        if (text.rfind(prefix, 0) == 0) {
            return text.substr(prefix.size(), text.find(' ', prefix.size()) - prefix.size());
        }
    }
    ADD_FAILURE() << "no token on entering the game";
    return {};
}

// (d) The player's connection dropped; a resume on a new socket is granted (no password), and a password login of the
// same account from a third socket comes at the same time as the resumed login. One of them is Ok.
void resumeRacesPassword(bool argon2id, bool passwordFirst)
{
    SCOPED_TRACE(passwordFirst ? "the password login first" : "the resumed login first");
    World world(withHashColumn());
    if (argon2id) {
        security::SetPolicy(fastArgon2id());
    }
    ResumeRig rig(world);
    const Account acct = makeAccount(world, "backacct", "backhero", "10.0.0.1");
    Client& p = connected(world, "10.0.1.1");
    const std::string token = playingWithToken(world, rig, p, acct);
    ASSERT_FALSE(token.empty());
    p.connection().peerClosed();
    world.tick(kTicksPerSecond); // the drop's save
    ASSERT_EQ(sessionsOn(world, acct.ident), 0);
    Client& r = connected(world, "10.0.2.1");
    EXPECT_EQ(rig.say(r, "hello ext=1 client=test").rfind("hello ext=1", 0), 0U);
    ASSERT_EQ(rig.say(r, rig.resumeLine(token, 1)),
              "resume-result ok account=backacct character=" + std::to_string(acct.characterId));
    Client& q = connected(world, "10.0.3.1");
    world.settle();
    Client& first = passwordFirst ? q : r;
    Client& second = passwordFirst ? r : q;
    first.sendAtOnce(OP_LOGIN, AC_REQUEST, loginPacket(acct.name, passwordFirst ? "secret1" : ""));
    second.sendAtOnce(OP_LOGIN, AC_REQUEST, loginPacket(acct.name, passwordFirst ? "" : "secret1"));
    EXPECT_EQ(loginReplies(first, 2 * kTicksPerSecond), std::vector<int>{LoginReply_Ok});
    EXPECT_EQ(loginReplies(second, 0), std::vector<int>{LoginReply_LoggedIn});
    EXPECT_EQ(sessionsOn(world, acct.ident), 1);
    EXPECT_EQ(enter(first, acct.characterId), 2);
    EXPECT_EQ(inWorld(world, acct.characterId), 1);
    noFault(world);
}

TEST_P(DoubleLogin, AResumedLoginAndAPasswordLoginAtOnceGetOneOk)
{
    resumeRacesPassword(GetParam(), false);
    resumeRacesPassword(GetParam(), true);
}

// (d) A resume with the token of a player still in the game is granted (the token is live, not held), and the
// granted login is LoggedIn: the grant stands for the password only, never for the online check. The grant is used
// up, so the player's own connection is the only session.
TEST_P(DoubleLogin, AGrantedResumeWhileThePlayerIsStillInTheGameIsLoggedIn)
{
    World world(withHashColumn());
    passwords();
    ResumeRig rig(world);
    const Account acct = makeAccount(world, "liveacct", "livehero", "10.0.0.1");
    Client& p = connected(world, "10.0.1.1");
    const std::string token = playingWithToken(world, rig, p, acct);
    ASSERT_FALSE(token.empty());
    Client& r = connected(world, "10.0.2.1");
    EXPECT_EQ(rig.say(r, "hello ext=1 client=test").rfind("hello ext=1", 0), 0U);
    // granted: a live token has no window yet, and no other connection claims it (Resume.cpp claimedElsewhere)
    ASSERT_EQ(rig.say(r, rig.resumeLine(token, 1)),
              "resume-result ok account=liveacct character=" + std::to_string(acct.characterId));
    EXPECT_EQ(Login(r, acct.name, "").code, LoginReply_LoggedIn);
    // the grant is used up: the next empty-password login is the original's WrongUserPassword
    EXPECT_EQ(Login(r, acct.name, "").code, LoginReply_WrongUserPassword);
    EXPECT_EQ(sessionsOn(world, acct.ident), 1);
    EXPECT_EQ(inWorld(world, acct.characterId), 1);
    EXPECT_FALSE(p.closed());
    noFault(world);
}

// (f) A player in the game leaves (the socket closes, as the client's exit does) and the account logs in again at once
// from another socket: Ok on the first try, and the character the new session loads is the one the leave saved (the
// save is queued before the login's query, and IsTaskPending holds the login while it is not done).
TEST_P(DoubleLogin, ALeaveThenAnImmediateLoginLoadsTheSavedCharacter)
{
    World world(withHashColumn());
    passwords();
    InGame p = Join(world, "leave", {{"nav_map", "1"}, {"nav_x", "3"}, {"nav_y", "2"}});
    Step(world, p, 3, 3, 2); // right, to (4, 2): in memory until the save
    ASSERT_EQ(Refresh(world, p).x, 4);
    ASSERT_EQ(Column(world, p.characterId, "nav_x"), "3");
    Client& b = connected(world, "10.0.2.1");
    world.settle();
    p.client->connection().peerClosed();
    b.sendAtOnce(OP_LOGIN, AC_REQUEST, loginPacket("walkleave", "secret1"));
    EXPECT_EQ(loginReplies(b, 2 * kTicksPerSecond), std::vector<int>{LoginReply_Ok});
    ASSERT_EQ(enter(b, p.characterId), 2);
    InGame again{&b, p.characterId, p.name};
    const View view = Refresh(world, again);
    EXPECT_EQ(view.x, 4);
    EXPECT_EQ(view.y, 2);
    EXPECT_EQ(inWorld(world, p.characterId), 1);
    noFault(world);
}

// (f) A connection drops in the middle of its login: during the password check, and after it with its character
// list still pending. The account is free at once: the next connection's login is Ok on its first try.
TEST_P(DoubleLogin, ADropMidLoginLeavesTheAccountFree)
{
    World world(withHashColumn());
    passwords();
    const Account acct = makeAccount(world, "dropacct", "drophero", "10.0.0.1");
    {
        SCOPED_TRACE("dropped during the check");
        Client& a = connected(world, "10.0.1.1");
        world.settle();
        a.sendAtOnce(OP_LOGIN, AC_REQUEST, loginPacket("dropacct", "secret1"));
        a.connection().peerClosed();
        Client& b = connected(world, "10.0.1.2");
        EXPECT_EQ(Login(b, "dropacct", "secret1").code, LoginReply_Ok);
        EXPECT_EQ(sessionsOn(world, acct.ident), 1);
        b.connection().peerClosed();
        world.tick(kTicksPerSecond);
    }
    {
        SCOPED_TRACE("dropped with its list pending");
        Client& a = connected(world, "10.0.2.1");
        world.settle();
        a.sendAtOnce(OP_LOGIN, AC_REQUEST, loginPacket("dropacct", "secret1"));
        ASSERT_TRUE(runUntil(world, [&] { return playerOf(world, a)->account_logged_in; }));
        a.connection().peerClosed();
        EXPECT_EQ(sessionsOn(world, acct.ident), 0);
        Client& b = connected(world, "10.0.2.2");
        EXPECT_EQ(Login(b, "dropacct", "secret1").code, LoginReply_Ok);
        EXPECT_EQ(enter(b, acct.characterId), 2);
        EXPECT_EQ(sessionsOn(world, acct.ident), 1);
        EXPECT_EQ(inWorld(world, acct.characterId), 1);
    }
    noFault(world);
}

// (g) One session sends WELCOME MSG twice at once: the character enters once. The second MSG finds the player in
// the game and the original closes the connection (a WELCOME MSG in the game is refused with false).
TEST_P(DoubleLogin, OneSessionsTwoEntersAtOnceEnterOnce)
{
    World world(withHashColumn());
    passwords();
    const Account acct = makeAccount(world, "twiceacct", "twicehero", "10.0.0.1");
    Client& a = connected(world, "10.0.1.1");
    ASSERT_EQ(Login(a, "twiceacct", "secret1").code, LoginReply_Ok);
    a.send(OP_PLAY, AC_REQUEST, eo::EncodeNumber(static_cast<unsigned long>(acct.characterId), 4));
    const Packet selected = a.expect(OP_PLAY, AC_RESULT);
    ASSERT_EQ(code(selected), 1);
    const std::string msg = eo::EncodeNumber(eo::DecodeNumber(selected.data.substr(2, 2)), 3) +
                            eo::EncodeNumber(static_cast<unsigned long>(acct.characterId), 4);
    a.sendAtOnce(OP_PLAY, AC_PLAY, msg);
    EXPECT_EQ(inWorld(world, acct.characterId), 1);
    a.sendAtOnce(OP_PLAY, AC_PLAY, msg);
    EXPECT_LE(inWorld(world, acct.characterId), 1);
    const auto entered = Only(a.during(50), OP_PLAY, AC_RESULT);
    ASSERT_EQ(entered.size(), 1U);
    EXPECT_EQ(code(entered[0]), 2);
    EXPECT_LE(inWorld(world, acct.characterId), 1);
    noFault(world);
}

// (g) A-ONECHAR. Session A is at its account's character list when the character's row is moved to another account
// (verity-restore's restore of a bot's character: the bot may be at the list, where online is still 0). The other
// account's session lists it too. Whichever enters first plays it; the other's WELCOME MSG is refused (the original's
// own refusal of an enter, WelcomeCode_ServerBusy), so the character is never in the game twice.
void movedWhileListed(bool argon2id, bool oldSessionFirst)
{
    SCOPED_TRACE(oldSessionFirst ? "the old account's session enters first" : "the new account's session enters first");
    World world(withHashColumn());
    if (argon2id) {
        security::SetPolicy(fastArgon2id());
    }
    const Account botAcct = makeAccount(world, "vbholder", "heldhero", "10.0.0.1");
    const Account human = makeAccount(world, "humanacct", "", "10.0.0.2");
    Client& a = connected(world, "10.0.1.1");
    ASSERT_EQ(Login(a, "vbholder", "secret1").code, LoginReply_Ok);
    exec(world, "UPDATE endl_characters SET ident_account = " + std::to_string(human.ident) +
                    " WHERE ident = " + std::to_string(botAcct.characterId));
    Client& h = connected(world, "10.0.2.1");
    const LoginResult listed = Login(h, "humanacct", "secret1");
    ASSERT_EQ(listed.code, LoginReply_Ok);
    ASSERT_EQ(IdInList(listed.data, "heldhero"), botAcct.characterId);
    Client& first = oldSessionFirst ? a : h;
    Client& second = oldSessionFirst ? h : a;
    EXPECT_EQ(enter(first, botAcct.characterId), 2);
    EXPECT_EQ(enter(second, botAcct.characterId), 3) << "the character is in the game already";
    EXPECT_EQ(inWorld(world, botAcct.characterId), 1);
    noFault(world);
}

TEST_P(DoubleLogin, ACharacterMovedToAnotherAccountWhileListedEntersOnce)
{
    movedWhileListed(GetParam(), true);
    movedWhileListed(GetParam(), false);
}

INSTANTIATE_TEST_SUITE_P(Passwords, DoubleLogin, ::testing::Values(false, true),
                         [](const ::testing::TestParamInfo<bool>& info) { return info.param ? "Argon2id" : "Legacy"; });

} // namespace
} // namespace verity::test
