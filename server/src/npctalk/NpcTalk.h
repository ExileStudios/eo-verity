// A-NPCTALK: [game] npc_talk_scale, npc_talk_map_gap_ms, npc_talk_same_npc_gap_ms, npc_talk_rate_override. The
// original rolls the npcs' ambient lines (pub/ttd001.etf) on every 24th npc step, 7.5 s, for one npc in five of the
// npcs on maps with players, each roll passing by the npc's talk rate in whole percent (Npccontrol.cpp,
// Npcvalues.cpp RollTalk). With many npcs of a 100% rate on one map (33 crows on map 5 of the 0.0.28 world) that is a
// line a second. These settings let an operator thin the lines; the defaults leave the original's rolls exactly.
#pragma once

#include <map>
#include <string>
#include <tuple>

namespace verity::npctalk {

constexpr int kScaleMax = 1000;    // percent
constexpr int kGapMaxMs = 3600000; // an hour
constexpr int kRateMax = 100;      // a talk rate is a percent; a roll passes when rate > random(100)

struct Settings {
    int scalePercent = 100;           // npc_talk_scale: every talk rate times this, in percent (100: the original)
    int mapGapMs = 0;                 // npc_talk_map_gap_ms: the least time between two npc lines on one map (0: none)
    int sameNpcGapMs = 0;             // npc_talk_same_npc_gap_ms: the same for npcs of one ENF id on one map (0: none)
    std::map<int, int> rateOverrides; // npc_talk_rate_override: ENF id -> talk rate in percent, in place of the data's
    bool operator==(const Settings&) const = default;
    // Whether these are the defaults: the original's rolls, nothing added.
    bool Original() const;
};

// "1:5, 145:20" -> {1: 5, 145: 20}; empty -> none. Throws std::runtime_error naming the bad entry: an id from 1 to
// 64008 (an ENF id), a rate from 0 to 100, each id once.
std::map<int, int> ParseRateOverrides(const std::string& text);
// The settings' log line: "npc talk: scale 10%, map gap 30000 ms, same npc gap 120000 ms, 1 rate override (1:2)".
std::string Describe(const Settings& settings);

// The rate a roll of `npcId` uses in place of `dataRate` (its pub/ttd001.etf rate): an override when there is one,
// else dataRate x scalePercent / 100 (whole percent, rounded down), capped at 100. The defaults give dataRate itself.
int EffectiveRate(const Settings& settings, int npcId, int dataRate);

// The gaps: whether a line rolled now on `mapId` by an npc of `npcId` may be said, by the time of the last line said
// on that map and by that id there. A line said is recorded; one refused is not. With both gaps 0 every line is
// allowed and nothing is kept. A clock that went back allows the line.
class Pacer {
public:
    bool Allow(const Settings& settings, int mapId, int npcId, long long nowMs);
    void Clear();

private:
    std::map<int, long long> lastOnMap_;
    std::map<std::tuple<int, int>, long long> lastByNpc_;
};

} // namespace verity::npctalk
