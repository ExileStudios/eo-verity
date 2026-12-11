// A-NPCTALK: the npcs' ambient lines thinned by [game] npc_talk_* (src/npctalk/NpcTalk.h): the rate a roll uses, the
// gaps between lines, the override list. The whole server's use of them is world_tests WorldNpcTalk.*.
#include "npctalk/NpcTalk.h"

#include <gtest/gtest.h>

#include <map>
#include <stdexcept>
#include <string>

namespace {

using verity::npctalk::Describe;
using verity::npctalk::EffectiveRate;
using verity::npctalk::Pacer;
using verity::npctalk::ParseRateOverrides;
using verity::npctalk::Settings;

std::string parseError(const std::string& text)
{
    try {
        ParseRateOverrides(text);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return "(no error)";
}

// The defaults give every data rate back as it is, out-of-range ones too (the original compares them as they are).
TEST(NpcTalk, TheDefaultsAreTheOriginalRates)
{
    const Settings s;
    EXPECT_TRUE(s.Original());
    for (const int rate : {0, 1, 10, 40, 99, 100, 150, 252}) {
        EXPECT_EQ(EffectiveRate(s, 1, rate), rate);
    }
}

// The scale multiplies every rate, rounds down and caps at 100; an override replaces the npc's rate, scale or not.
TEST(NpcTalk, ScaleAndOverride)
{
    Settings s;
    s.scalePercent = 25;
    EXPECT_FALSE(s.Original());
    EXPECT_EQ(EffectiveRate(s, 1, 100), 25);
    EXPECT_EQ(EffectiveRate(s, 1, 10), 2);
    EXPECT_EQ(EffectiveRate(s, 1, 3), 0);
    s.scalePercent = 0;
    EXPECT_EQ(EffectiveRate(s, 1, 100), 0);
    s.scalePercent = 300;
    EXPECT_EQ(EffectiveRate(s, 1, 40), 100);
    EXPECT_EQ(EffectiveRate(s, 1, 20), 60);
    s.scalePercent = 25;
    s.rateOverrides = {{1, 2}, {7, 0}};
    EXPECT_EQ(EffectiveRate(s, 1, 100), 2);
    EXPECT_EQ(EffectiveRate(s, 7, 10), 0);
    EXPECT_EQ(EffectiveRate(s, 8, 40), 10);
    s.scalePercent = 100;
    EXPECT_EQ(EffectiveRate(s, 8, 40), 40);
    EXPECT_EQ(EffectiveRate(s, 1, 100), 2);
}

TEST(NpcTalk, ParseRateOverrides)
{
    EXPECT_TRUE(ParseRateOverrides("").empty());
    EXPECT_TRUE(ParseRateOverrides("   ").empty());
    EXPECT_EQ(ParseRateOverrides("1:2"), (std::map<int, int>{{1, 2}}));
    EXPECT_EQ(ParseRateOverrides(" 1 : 2 ,145:20,64008:100, 9:0"),
              (std::map<int, int>{{1, 2}, {145, 20}, {64008, 100}, {9, 0}}));
    EXPECT_EQ(parseError("1"), "npc_talk_rate_override: '1' is not id:rate");
    EXPECT_EQ(parseError("1:2,"), "npc_talk_rate_override: '' is not id:rate");
    EXPECT_EQ(parseError("0:5"), "npc_talk_rate_override: '0:5': the id must be an ENF id, 1 to 64008");
    EXPECT_EQ(parseError("64009:5"), "npc_talk_rate_override: '64009:5': the id must be an ENF id, 1 to 64008");
    EXPECT_EQ(parseError("crow:5"), "npc_talk_rate_override: 'crow:5': the id must be an ENF id, 1 to 64008");
    EXPECT_EQ(parseError("1:101"), "npc_talk_rate_override: '1:101': the rate must be a percent, 0 to 100");
    EXPECT_EQ(parseError("1:-1"), "npc_talk_rate_override: '1:-1': the rate must be a percent, 0 to 100");
    EXPECT_EQ(parseError("1:5,1:6"), "npc_talk_rate_override: npc 1 is given twice");
}

TEST(NpcTalk, Describe)
{
    Settings s;
    s.scalePercent = 25;
    s.mapGapMs = 40000;
    s.sameNpcGapMs = 180000;
    EXPECT_EQ(Describe(s), "npc talk: scale 25%, map gap 40000 ms, same npc gap 180000 ms, 0 rate overrides");
    s.rateOverrides = {{1, 2}};
    EXPECT_EQ(Describe(s), "npc talk: scale 25%, map gap 40000 ms, same npc gap 180000 ms, 1 rate override (1:2)");
    s.rateOverrides = {{1, 2}, {145, 20}};
    EXPECT_EQ(Describe(s),
              "npc talk: scale 25%, map gap 40000 ms, same npc gap 180000 ms, 2 rate overrides (1:2, 145:20)");
}

// No gaps: every line, at any time, any number on one map.
TEST(NpcTalkPacer, NoGapsAllowEveryLine)
{
    Pacer p;
    Settings s;
    s.scalePercent = 50;
    for (int i = 0; i < 100; ++i) {
        EXPECT_TRUE(p.Allow(s, 5, 1, 1000));
    }
}

// The map gap: one line per gap on a map, whoever says it; another map keeps its own time.
TEST(NpcTalkPacer, MapGap)
{
    Pacer p;
    Settings s;
    s.mapGapMs = 30000;
    EXPECT_TRUE(p.Allow(s, 5, 1, 1000));
    EXPECT_FALSE(p.Allow(s, 5, 1, 1000));
    EXPECT_FALSE(p.Allow(s, 5, 15, 30999)); // another npc, the same map
    EXPECT_TRUE(p.Allow(s, 4, 1, 2000));    // another map
    EXPECT_TRUE(p.Allow(s, 5, 15, 31000));  // the gap passed
    EXPECT_FALSE(p.Allow(s, 5, 1, 60999));  // counted from the last line said, not the refused ones
    EXPECT_TRUE(p.Allow(s, 5, 1, 61000));
}

// The same npc gap: an id waits its own gap on a map; other ids on the map talk between.
TEST(NpcTalkPacer, SameNpcGap)
{
    Pacer p;
    Settings s;
    s.sameNpcGapMs = 120000;
    EXPECT_TRUE(p.Allow(s, 5, 1, 0));
    EXPECT_FALSE(p.Allow(s, 5, 1, 4800)); // the next crow of the flock
    EXPECT_TRUE(p.Allow(s, 5, 15, 4800)); // a shopkeeper
    EXPECT_TRUE(p.Allow(s, 4, 1, 4800));  // a crow on another map
    EXPECT_FALSE(p.Allow(s, 5, 1, 119999));
    EXPECT_TRUE(p.Allow(s, 5, 1, 120000));
}

// Both: a line needs both gaps passed; a refused line records nothing.
TEST(NpcTalkPacer, BothGaps)
{
    Pacer p;
    Settings s;
    s.mapGapMs = 30000;
    s.sameNpcGapMs = 120000;
    EXPECT_TRUE(p.Allow(s, 5, 1, 0));
    EXPECT_FALSE(p.Allow(s, 5, 1, 30000)); // the map's gap passed, the crows' not
    EXPECT_TRUE(p.Allow(s, 5, 15, 30000));
    EXPECT_FALSE(p.Allow(s, 5, 1, 59999)); // the crows' not either, and the map's not since the shopkeeper
    EXPECT_FALSE(p.Allow(s, 5, 1, 119999));
    EXPECT_TRUE(p.Allow(s, 5, 1, 120000));
}

// A clock that went back (the system's set back) lets the line through and starts the gaps again from it.
TEST(NpcTalkPacer, AClockSetBackAllows)
{
    Pacer p;
    Settings s;
    s.mapGapMs = 30000;
    EXPECT_TRUE(p.Allow(s, 5, 1, 100000));
    EXPECT_TRUE(p.Allow(s, 5, 1, 50000));
    EXPECT_FALSE(p.Allow(s, 5, 1, 60000));
    p.Clear();
    EXPECT_TRUE(p.Allow(s, 5, 1, 60000));
}

} // namespace
