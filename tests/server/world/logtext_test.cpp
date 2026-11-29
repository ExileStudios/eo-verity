// A-LOGTEXT: a client's text in a line-based log stays on its own line. A message, an account name or an error that
// quotes a value with a newline in it gets the newline as \x0A, so it cannot add a line that looks like the
// server's: logs/chatNN.log (Server_AppendChatLog), the activity log's console lines, logs/error.log.
#include "world/Flows.h"
#include "world/Game.h"
#include "world/Protocol.h"

#include "MainForm.h"
#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "Players.h"
#include "Settings.h"
#include "verity_port.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace verity::test {
namespace {

namespace fs = std::filesystem;

constexpr const char* kForged = "\n[forged] admin: x";
constexpr const char* kEscaped = "\\x0A[forged] admin: x";

// The lines of a file as a text viewer shows them: split at each newline, without the CR before it that a log
// opened in text mode gets on Windows.
std::vector<std::string> LinesOf(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    const std::string all{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    std::vector<std::string> lines;
    std::istringstream split(all);
    for (std::string line; std::getline(split, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    return lines;
}

// Every chat log's lines, in file order (logs/chat01.log first).
std::vector<std::string> ChatLog(World& world)
{
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(world.root() / "logs")) {
        if (entry.path().filename().string().rfind("chat", 0) == 0) {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    std::vector<std::string> lines;
    for (const auto& file : files) {
        for (auto& line : LinesOf(file)) {
            lines.push_back(std::move(line));
        }
    }
    return lines;
}

int Containing(const std::vector<std::string>& lines, const std::string& text)
{
    return static_cast<int>(std::count_if(lines.begin(), lines.end(),
                                          [&](const std::string& l) { return l.find(text) != std::string::npos; }));
}

std::string Joined(const std::vector<std::string>& lines)
{
    std::string all;
    for (const auto& line : lines) {
        all += line + "\n";
    }
    return all;
}

// Each logged channel's message with a newline is one chat-log line, the newline as \x0A; the whisper's line keeps
// the original's 0xFF break byte between the target's name and the message.
TEST(WorldLogText, AChatMessageWithANewlineIsOneLineOfTheChatLog)
{
    World world;
    world.gui().server_ctrl->settings->chat_log = 1;
    world.gui().server_ctrl->settings->jail_map = 2; // world chat is refused from the jail, map 1 by default
    InGame sender = Join(world, "sender", {{"nav_x", "2"}, {"nav_y", "2"}});
    InGame target = Join(world, "target", {{"nav_x", "3"}, {"nav_y", "2"}});
    Player* player = world.gui().players->GetById(sender.client->playerId);
    ASSERT_NE(player, nullptr);
    player->admin_level = AdminLevel_LightGuide; // the admins' channel, and world chat without its token budget
    (void)sender.client->during(10);

    sender.client->send(OP_CHAT, AC_PRIVATE, target.name + "\xFF" + "whisper" + kForged);
    (void)sender.client->during(kActionGapTicks);
    sender.client->send(OP_CHAT, AC_PLAY, std::string("global") + kForged);
    (void)sender.client->during(kActionGapTicks);
    sender.client->send(OP_CHAT, AC_CAST, std::string("admins") + kForged);
    (void)sender.client->during(kActionGapTicks);

    const std::vector<std::string> lines = ChatLog(world);
    EXPECT_EQ(lines.size(), 3U) << Joined(lines);
    EXPECT_EQ(Containing(lines, "[forged]"), 3) << Joined(lines);
    EXPECT_EQ(Containing(lines, "] to [" + target.name + ","), 1) << Joined(lines);
    EXPECT_EQ(Containing(lines, target.name + "\xFF" + "whisper" + kEscaped), 1) << "[PRV]\n" << Joined(lines);
    EXPECT_EQ(Containing(lines, std::string("] global") + kEscaped), 1) << "[GLB]\n" << Joined(lines);
    EXPECT_EQ(Containing(lines, std::string("] admins") + kEscaped), 1) << "[ADM]\n" << Joined(lines);
    for (const auto& line : lines) {
        EXPECT_NE(line.rfind("[forged]", 0), 0U) << "a line of its own: " << line;
        EXPECT_EQ(line.find('\r'), std::string::npos) << line;
    }
}

// An account's name keeps what Db_SanitizeString leaves of the request, a newline among it: the activity log's
// lines name the account with the newline as \x0A, each event on one console line.
TEST(WorldLogText, AnAccountNameWithANewlineIsOneActivityLine)
{
    World::Options o;
    o.activityLog = true;
    World world(o);
    Client& c = world.connect("10.9.8.1");
    c.init();
    AccountForm form;
    form.name = std::string("a") + kForged; // 16 characters once sanitized: the column holds 16
    ASSERT_EQ(CreateAccount(world, c, form), AccountReply_Created);
    ASSERT_EQ(Login(c, form.name, form.password).code, LoginReply_Ok) << Joined(world.log());
    // the console prints each line the log gets, then a newline
    std::vector<std::string> console;
    for (const auto& entry : world.log()) {
        std::istringstream split(entry);
        for (std::string line; std::getline(split, line);) {
            console.push_back(line);
        }
    }
    const std::string id = "#" + std::to_string(c.playerId);
    // Db_SanitizeString takes out the brackets and the colon, and lowers the case
    EXPECT_EQ(Containing(console, "login ok " + id + " account=a\\x0Aforged admin x"), 1) << Joined(console);
    for (const auto& line : console) {
        EXPECT_NE(line.rfind("forged", 0), 0U) << "a line of its own: " << line;
    }
}

// An exception's message can quote a client's value (StrToInt's "'...' is not a valid integer value"): its line in
// logs/error.log is one line.
TEST(WorldLogText, AnErrorQuotingANewlineIsOneLineOfTheErrorLog)
{
    World world;
    try {
        (void)StrToInt(AnsiString((std::string("1") + kForged).c_str()));
        FAIL() << "StrToInt took the text";
    } catch (Sysutils::Exception& e) {
        world.gui().ApplicationEvents1Exception(nullptr, &e);
    }
    const std::vector<std::string> lines = LinesOf(world.root() / "logs" / "error.log");
    ASSERT_EQ(lines.size(), 1U) << Joined(lines);
    EXPECT_NE(lines[0].find(std::string("'1") + kEscaped + "' is not a valid integer value"), std::string::npos)
        << lines[0];
}

} // namespace
} // namespace verity::test
