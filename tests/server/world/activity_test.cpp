// A-ACTIVITY: [server] activity_log's lines, in the in-process world: each connection and session event prints one
// line with the setting on, nothing prints with it off, a password never shows, each connection's end is one line, and
// a refused create and a dropped connection say why.
#include "world/Flows.h"
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Players.h"
#include "verity_port.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <regex>
#include <string>
#include <vector>

namespace verity::test {
namespace {

constexpr const char* kPassword = "Zq7pw0rdXy";

// The activity lines, each without its time stamp, which must be HH:MM:SS and a space.
std::vector<std::string> Activity(const World& world)
{
    static const std::regex stamp("[0-9][0-9]:[0-9][0-9]:[0-9][0-9] .*");
    std::vector<std::string> lines;
    for (const auto& line : world.log()) {
        if (line.rfind("activity: ", 0) == 0) {
            const std::string text = line.substr(10);
            EXPECT_TRUE(std::regex_match(text, stamp)) << text;
            lines.push_back(text.substr(9));
        }
    }
    return lines;
}

// The socket a world client's player is on.
Scktcomp::TCustomWinSocket* SocketOf(World& world, const Client& c)
{
    Player* player = world.gui().players->GetById(c.playerId);
    return player != nullptr ? player->socket : nullptr;
}

int Count(const std::vector<std::string>& lines, const std::string& line)
{
    return static_cast<int>(std::count(lines.begin(), lines.end(), line));
}

std::string Joined(const std::vector<std::string>& lines)
{
    std::string all;
    for (const auto& line : lines) {
        all += line + "\n";
    }
    return all;
}

World::Options On()
{
    World::Options o;
    o.activityLog = true;
    return o;
}

// CHARACTER TAKE then CHARACTER REMOVE with the session TAKE gave: the delete (Packets.cpp, OP_CHARACTER).
void DeleteCharacter(Client& c, int characterId)
{
    c.send(OP_CHARACTER, AC_GET, eo::EncodeNumber(characterId, 4));
    const Packet asked = c.expect(OP_CHARACTER, AC_SET);
    c.send(OP_CHARACTER, AC_DELETE, asked.data.substr(0, 2) + eo::EncodeNumber(characterId, 4));
    c.expect(OP_CHARACTER, AC_RESULT);
}

TEST(WorldActivity, EachConnectionAndSessionEventPrintsOneLine)
{
    World world(On());
    const NewPlayerResult made = NewPlayer(world, "actor", "actorone", "10.9.8.7");
    Client& c = *made.client;
    const std::string id = "#" + std::to_string(c.playerId);
    EXPECT_TRUE(EnterGame(c, made.characterId));
    c.connection().peerClosed();
    world.tick(10);
    const auto lines = Activity(world);
    const std::vector<std::string> expected{
        "connect " + id + " ws 10.9.8.7",
        "account created " + id,
        "login ok " + id + " account=actor",
        "character created " + id + " account=actor name=actorone",
        "enter game " + id + " account=actor character=actorone",
        "logout " + id + " account=actor character=actorone",
        "disconnect " + id + " account=actor character=actorone ws 10.9.8.7, closed by the client",
    };
    EXPECT_EQ(lines, expected) << Joined(lines);
}

TEST(WorldActivity, ARefusedLoginADeleteAndATcpConnection)
{
    World world(On());
    const NewPlayerResult made = NewPlayer(world, "deleter", "deleted", "10.9.8.6");
    Client& c = *made.client;
    const std::string id = "#" + std::to_string(c.playerId);
    DeleteCharacter(c, made.characterId);
    Client& other = world.connect("10.9.8.5", false);
    other.init();
    const std::string otherId = "#" + std::to_string(other.playerId);
    EXPECT_EQ(Login(other, "deleter", "wrongpass").code, LoginReply_WrongUserPassword);
    EXPECT_EQ(Login(other, "nobodyhere", "wrongpass").code, LoginReply_WrongUser);
    const auto lines = Activity(world);
    EXPECT_EQ(Count(lines, "character deleted " + id + " account=deleter"), 1) << Joined(lines);
    EXPECT_EQ(Count(lines, "connect " + otherId + " tcp 10.9.8.5"), 1) << Joined(lines);
    EXPECT_EQ(Count(lines, "login refused " + otherId + " code=2 (wrong password)"), 1) << Joined(lines);
    EXPECT_EQ(Count(lines, "login refused " + otherId + " code=1 (no such account)"), 1) << Joined(lines);
}

// A refused create names its reason and the name asked for; a connection the server drops names the packet it was
// dropped for (the live report of Dec 2 2026 had only "closed by the server").
TEST(WorldActivity, ARefusedCreateAndADropNameTheirReasonAndPacket)
{
    World world(On());
    NewPlayer(world, "owner", "takenname", "10.9.8.4");
    Client& c = world.connect("10.9.8.3");
    c.init();
    ASSERT_EQ(CreateAccount(world, c, {"asker"}), AccountReply_Created);
    ASSERT_EQ(Login(c, "asker", "secret1").code, LoginReply_Ok);
    const std::string id = "#" + std::to_string(c.playerId);
    EXPECT_EQ(CreateCharacter(world, c, {"TakenName"}).code, CharacterReply_Exists);
    EXPECT_FALSE(CreateCharacter(world, c, {"freename", 1, 2, 1, 4}).reply.has_value()) << "skin 4: dropped";
    world.tick(10);
    EXPECT_TRUE(c.closed());
    const auto lines = Activity(world);
    EXPECT_EQ(Count(lines, "create refused " + id + " account=asker code=1 (exists) name=takenname"), 1)
        << Joined(lines);
    EXPECT_EQ(Count(lines, "disconnect " + id + " account=asker ws 10.9.8.3, closed by the server (CHARACTER NEW)"), 1)
        << Joined(lines);
}

// The stamp is the time of day: the world's clock here, the host's local clock on a server.
TEST(WorldActivity, EachLineStartsWithTheTimeOfDay)
{
    World world(On());
    world.tick(5 * kTicksPerSecond);
    Client& c = world.connect("10.9.8.3");
    const long long seconds = WorldClockMs() / 1000 % 86400;
    ASSERT_GT(seconds, 0);
    char stamp[32]; // room for any long long, so gcc sees no truncation (-Wformat-truncation)
    std::snprintf(stamp, sizeof stamp, "%02lld:%02lld:%02lld", seconds / 3600, seconds / 60 % 60, seconds % 60);
    const std::string last = world.log().back();
    EXPECT_EQ(last.rfind("activity: " + std::string(stamp) + " connect #", 0), 0U) << last;
    c.init();
    std::vector<std::string> lines;
    port::SetActivityLog([&lines](const std::string& line) { lines.push_back(line); });
    port::ActivityLine("a line");
    port::SetActivityLog({});
    ASSERT_EQ(lines.size(), 1U);
    EXPECT_TRUE(std::regex_match(lines[0], std::regex("[0-2][0-9]:[0-5][0-9]:[0-6][0-9] a line"))) << lines[0];
}

// A 0.3.29K character keeps its typed capitals (A-V03-NAMES): created and in the game, the lines name it as stored.
TEST(WorldActivity, ACharacterIsNamedAsStored)
{
    World::Options o = On();
    o.clients = {false, true};
    World world(o);
    const NewPlayerResult made = NewPlayer(world, "capper", "Heroine", "10.9.8.2", 0, 3, 29);
    Client& c = *made.client;
    EXPECT_TRUE(EnterGame(c, made.characterId));
    const std::string id = "#" + std::to_string(c.playerId);
    const auto lines = Activity(world);
    EXPECT_EQ(Count(lines, "character created " + id + " account=capper name=Heroine"), 1) << Joined(lines);
    EXPECT_EQ(Count(lines, "enter game " + id + " account=capper character=Heroine"), 1) << Joined(lines);
}

// A resume is one event: its own login and entry print nothing, and the drop it came back from was no logout (the
// resume service holds the token: main.cpp marks the end held).
TEST(WorldActivity, AResumeIsOneEventAndAHeldDropIsNoLogout)
{
    World world(On());
    const NewPlayerResult made = NewPlayer(world, "resumer", "resumerone", "10.9.8.1");
    Client& first = *made.client;
    EXPECT_TRUE(EnterGame(first, made.characterId));
    const std::string firstId = "#" + std::to_string(first.playerId);
    SocketOf(world, first)->activity().heldForResume = true;
    first.connection().peerClosed();
    world.tick(3 * kTicksPerSecond);
    Client& again = world.connect("10.9.8.11"); // the original refuses a quick reconnect from one address
    again.init();
    ASSERT_GT(again.playerId, 0);
    const std::string id = "#" + std::to_string(again.playerId);
    port::ActivityResumeReply(SocketOf(world, again), "resume-result ok account=resumer character=1");
    ASSERT_EQ(Login(again, "resumer", "secret1").code, LoginReply_Ok);
    EXPECT_TRUE(EnterGame(again, made.characterId));
    again.connection().peerClosed();
    world.tick(10);
    const auto lines = Activity(world);
    const std::vector<std::string> expected{
        "connect " + firstId + " ws 10.9.8.1",
        "account created " + firstId,
        "login ok " + firstId + " account=resumer",
        "character created " + firstId + " account=resumer name=resumerone",
        "enter game " + firstId + " account=resumer character=resumerone",
        "disconnect " + firstId +
            " account=resumer character=resumerone ws 10.9.8.1, closed by the client, held "
            "for resume",
        "connect " + id + " ws 10.9.8.11",
        "resume ok " + id + " account=resumer",
        "logout " + id + " account=resumer character=resumerone",
        "disconnect " + id + " account=resumer character=resumerone ws 10.9.8.11, closed by the client",
    };
    EXPECT_EQ(lines, expected) << Joined(lines);
}

// `status`'s received panel counts every packet's bytes after its length, on TCP and on WebSocket alike
// (Player_HandlePacket's Server_AddReceivedBytes; the init packet is not counted): a quiet run reads n/a below 1 KB.
TEST(WorldActivity, TheReceivedCounterCountsBothTransports)
{
    World world;
    Packets& server = *world.gui().server_ctrl;
    const auto received = [&server] { return server.received_kilobytes * 1024 + server.received_bytes; };
    Client& tcp = world.connect("10.9.6.1", false);
    tcp.init();
    const int beforeTcp = received();
    Login(tcp, "nobody", "nothing");
    const int tcpBytes = received() - beforeTcp;
    Client& ws = world.connect("10.9.6.2", true);
    ws.init();
    const int beforeWs = received();
    Login(ws, "nobody", "nothing");
    const int wsBytes = received() - beforeWs;
    EXPECT_GT(tcpBytes, 0);
    EXPECT_EQ(wsBytes, tcpBytes);
    EXPECT_EQ(server.Server_FormatReceivedTraffic().str(), "n/a") << received() << " bytes";
}

TEST(WorldActivity, OffPrintsNothingAndTheHookReturnsAtOnce)
{
    World world; // activity_log off, the default
    EXPECT_FALSE(port::ActivityLogOn());
    const NewPlayerResult made = NewPlayer(world, "quiet", "quietone");
    EXPECT_TRUE(EnterGame(*made.client, made.characterId));
    made.client->connection().peerClosed();
    world.tick(10);
    EXPECT_TRUE(Activity(world).empty()) << Joined(Activity(world));
}

// Every line is one of the events, and its fields are the connection, the names, the address and a reply code: so no
// password, hash or token can be in one. The password itself is looked for as well.
TEST(WorldActivity, ALoginNeverShowsThePasswordOrItsHash)
{
    World world(On());
    Client& c = world.connect("10.9.8.4");
    c.init();
    AccountForm form{"secretive"};
    form.password = kPassword;
    EXPECT_EQ(CreateAccount(world, c, form), AccountReply_Created);
    EXPECT_EQ(Login(c, "secretive", "Wr0ngGuess").code, LoginReply_WrongUserPassword);
    EXPECT_EQ(Login(c, "secretive", kPassword).code, LoginReply_Ok);
    const auto lines = Activity(world);
    ASSERT_FALSE(lines.empty());
    const std::regex shape("(connect|disconnect|account created|login ok|login refused|character created|"
                           "character deleted|enter game|logout|resume ok|resume refused) #[0-9]+"
                           "( account=[a-z]+)?( character=[A-Za-z]+)?( name=[a-z]+)?( (ws|tcp) [0-9.]+(, closed by "
                           "the (client|server))?)?( code=[0-9]+ \\([a-z ]+\\))?( reason=[a-z_]+)?");
    for (const auto& line : lines) {
        EXPECT_TRUE(std::regex_match(line, shape)) << line;
        EXPECT_EQ(line.find(kPassword), std::string::npos) << line;
        EXPECT_EQ(line.find("Wr0ngGuess"), std::string::npos) << line;
    }
}

// Each connection's end is one disconnect line, whoever closes it: two clients close themselves, the server closes
// one (an older client's init: the original's reply 1, then the close), and one is open when the server stops (its
// listener's Active = false closes it without the disconnect event, ScktComp's TServerWinSocket.Disconnect). The lines
// are caught past the world's end, so the stop's are counted too.
TEST(WorldActivity, EachClosedConnectionIsOneLine)
{
    std::vector<std::string> lines;
    {
        World world(On());
        port::SetActivityLog([&lines](const std::string& line) { lines.push_back(line.substr(9)); });
        for (int i = 1; i <= 2; ++i) {
            Client& c = world.connect("10.9.7." + std::to_string(i), i == 1);
            c.init();
            c.connection().peerClosed();
        }
        Client& old = world.connect("10.9.7.3");
        old.hello(0, 0, 27);
        world.connect("10.9.7.4").init();
        world.tick(20);
        EXPECT_TRUE(old.closed());
    }
    const auto starts = [](const std::string& line, const std::string& head) { return line.rfind(head, 0) == 0; };
    const auto ends = [&](const std::string& address, const std::string& by) {
        const std::string tail = " " + address + ", closed by the " + by;
        return std::count_if(lines.begin(), lines.end(), [&](const std::string& l) {
            return starts(l, "disconnect #") && l.size() > tail.size() &&
                   l.compare(l.size() - tail.size(), tail.size(), tail) == 0;
        });
    };
    EXPECT_EQ(ends("10.9.7.1", "client"), 1) << Joined(lines);
    EXPECT_EQ(ends("10.9.7.2", "client"), 1) << Joined(lines);
    EXPECT_EQ(ends("10.9.7.3", "server"), 1) << Joined(lines);
    EXPECT_EQ(ends("10.9.7.4", "server"), 1) << Joined(lines);
    const auto count = [&](const std::string& head) {
        return std::count_if(lines.begin(), lines.end(), [&](const std::string& l) { return starts(l, head); });
    };
    EXPECT_EQ(count("connect #"), 4) << Joined(lines);
    EXPECT_EQ(count("disconnect #"), 4) << Joined(lines);
}

} // namespace
} // namespace verity::test
