// In the game, in the in-process world: A-NPCTALK, [game] npc_talk_*. Map 1 holds a flock of 25 still crows (ENF 1,
// talk rate 100%, "Krr!", as the 0.0.28 world's crow) and, in some tests, 5 rats (ENF 2, 100%, "sqweek!"), all in
// view of one player. The original rolls talk on every 24th npc step, 480 game ticks (7.5 s at the 15.625 ms period),
// for one npc in five, so the player is sent 5 lines a talk step: NPC SET's third break-ended field, one entry per line
// (the npc's index, the line's length, the line). The settings thin that: a scale, an override, the gaps on a map.
#include "world/Game.h"
#include "world/Protocol.h"

#include "Packets.h"
#include "Playercommand.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace verity::test {
namespace {

namespace fs = std::filesystem;

constexpr int kTalkStepTicks = 480;                   // 24 npc steps of 20 ticks
constexpr int kWindowTicks = 25 * kTalkStepTicks / 2; // 12.5 talk steps
constexpr double kMsPerTick = 15.625;                 // the game clock's period (World.cpp kTickMicros)

std::string n(int value, int width)
{
    return eo::EncodeNumber(static_cast<unsigned long>(value), width);
}

// pub/ttd001.etf as Npcvalues.cpp LoadTalk reads it: "ETF", then per npc its id (2), rate (1), line count (1) and
// each line's length (1) and text.
std::string TalkFile(const std::map<int, std::pair<int, std::string>>& talk)
{
    std::string file = "ETF";
    for (const auto& [id, rateLine] : talk) {
        file += n(id, 2) + n(rateLine.first, 1) + n(1, 1) + n(static_cast<int>(rateLine.second.size()), 1) +
                rateLine.second;
    }
    return file;
}

World::Options TalkWorld(const npctalk::Settings& settings, bool rats)
{
    World::Options o;
    o.npcTalk = settings;
    o.data.npcs = {{"Crow", {{"npc_type", 1}, {"hp", 10}}, {}}, {"Rat", {{"npc_type", 1}, {"hp", 10}}, {}}};
    o.data.maps[1].npcs = {NpcSpawn{5, 5, 1, 7, 1, 25}};
    if (rats) {
        o.data.maps[1].npcs.push_back(NpcSpawn{6, 6, 2, 7, 1, 5});
    }
    o.prepareFolder = [](const fs::path& root) {
        std::ofstream(root / "pub" / "ttd001.etf", std::ios::binary)
            << TalkFile({{1, {100, "Krr!"}}, {2, {100, "sqweek!"}}});
    };
    return o;
}

struct Line {
    int tick = 0;
    std::string text;
};

// The lines one player in view is sent over kWindowTicks game ticks, with the tick each came at.
std::vector<Line> LinesHeard(const npctalk::Settings& settings, bool rats)
{
    std::vector<Line> heard;
    World world(TalkWorld(settings, rats));
    world.tick(3 * kTicksPerSecond); // the npcs spawn
    InGame p = Join(world, "talk", {{"nav_map", "1"}, {"nav_x", "4"}, {"nav_y", "4"}});
    if (p.client == nullptr) {
        ADD_FAILURE() << "no player in the game";
        return heard;
    }
    for (int tick = 0; tick < kWindowTicks; ++tick) {
        for (const Packet& packet : p.client->during(1)) {
            if (packet.family != OP_NPC || packet.action != AC_SET) {
                continue;
            }
            // moves, break, attacks, break, talk, break, ...
            const std::size_t first = packet.data.find(static_cast<char>(eo::kBreak));
            const std::size_t second = packet.data.find(static_cast<char>(eo::kBreak), first + 1);
            const std::size_t third = packet.data.find(static_cast<char>(eo::kBreak), second + 1);
            if (first == std::string::npos || second == std::string::npos || third == std::string::npos) {
                ADD_FAILURE() << "an NPC SET without its three fields: " << eo::Hex(packet.data);
                continue;
            }
            const std::string talk = packet.data.substr(second + 1, third - second - 1);
            for (std::size_t i = 0; i + 2 <= talk.size();) {
                const auto length = static_cast<std::size_t>(eo::DecodeNumber(talk.substr(i + 1, 1)));
                heard.push_back({tick, talk.substr(i + 2, length)});
                i += 2 + length;
            }
        }
    }
    return heard;
}

std::map<std::string, int> ByText(const std::vector<Line>& lines)
{
    std::map<std::string, int> count;
    for (const Line& line : lines) {
        count[line.text]++;
    }
    return count;
}

// The defaults: the original's 5 lines every talk step, 12 or 13 steps in the window, every one a "Krr!".
TEST(WorldNpcTalk, TheDefaultsAreTheOriginalFlock)
{
    const auto heard = LinesHeard({}, false);
    EXPECT_GE(heard.size(), 60U);
    EXPECT_LE(heard.size(), 65U);
    EXPECT_EQ(ByText(heard).size(), 1U);
    for (std::size_t i = 1; i < heard.size(); ++i) {
        const int gap = heard[i].tick - heard[i - 1].tick;
        EXPECT_TRUE(gap == 0 || gap == kTalkStepTicks) << gap;
    }
}

// A scale of 0 and an override of 0 silence the crows; a scale of 50 halves them, near enough.
TEST(WorldNpcTalk, ScaleAndOverride)
{
    npctalk::Settings silent;
    silent.scalePercent = 0;
    EXPECT_TRUE(LinesHeard(silent, false).empty());
    npctalk::Settings noCrows;
    noCrows.rateOverrides = {{1, 0}};
    const auto rats = ByText(LinesHeard(noCrows, true));
    EXPECT_EQ(rats.count("Krr!"), 0U);
    EXPECT_GT(rats.count("sqweek!") != 0U ? rats.at("sqweek!") : 0, 0);
    npctalk::Settings half;
    half.scalePercent = 50;
    const auto halved = LinesHeard(half, false).size();
    EXPECT_GE(halved, 15U);
    EXPECT_LE(halved, 50U);
}

// A map gap of 30 s (1920 ticks, 4 talk steps): one line a time, the next at the first talk step the gap allows.
TEST(WorldNpcTalk, MapGap)
{
    npctalk::Settings s;
    s.mapGapMs = 30000;
    const auto heard = LinesHeard(s, false);
    ASSERT_GE(heard.size(), 3U);
    for (std::size_t i = 1; i < heard.size(); ++i) {
        const double gapMs = (heard[i].tick - heard[i - 1].tick) * kMsPerTick;
        EXPECT_GE(gapMs, 30000.0);
        EXPECT_LT(gapMs, 30000.0 + kTalkStepTicks * kMsPerTick);
    }
}

// A same npc gap of 2 minutes, longer than the window: the flock says one "Krr!", and the rats, another id, one
// "sqweek!".
TEST(WorldNpcTalk, SameNpcGap)
{
    npctalk::Settings s;
    s.sameNpcGapMs = 120000;
    EXPECT_EQ(ByText(LinesHeard(s, true)), (std::map<std::string, int>{{"Krr!", 1}, {"sqweek!", 1}}));
}

} // namespace
} // namespace verity::test
