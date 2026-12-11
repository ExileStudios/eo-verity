// A-NPCTALK: the npcs' ambient lines, thinned by the operator's settings (NpcTalk.h).
#include "npctalk/NpcTalk.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <stdexcept>

namespace verity::npctalk {

namespace {

constexpr int kEnfIdMax = 64008; // an ENF id is a two-byte EO number

std::string trim(const std::string& s)
{
    std::size_t a = 0;
    std::size_t b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a])) != 0) {
        ++a;
    }
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) {
        --b;
    }
    return s.substr(a, b - a);
}

// A whole number from low to high, or -1.
int wholeNumber(const std::string& s, int low, int high)
{
    if (s.empty() || s.size() > 6 ||
        !std::all_of(s.begin(), s.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; })) {
        return -1;
    }
    const int n = std::stoi(s);
    return n < low || n > high ? -1 : n;
}

bool within(long long nowMs, long long lastMs, int gapMs)
{
    return nowMs < lastMs || nowMs - lastMs >= gapMs;
}

} // namespace

bool Settings::Original() const
{
    return *this == Settings{};
}

std::map<int, int> ParseRateOverrides(const std::string& text)
{
    std::map<int, int> out;
    std::size_t start = 0;
    const std::string all = trim(text);
    if (all.empty()) {
        return out;
    }
    while (start <= all.size()) {
        std::size_t comma = all.find(',', start);
        if (comma == std::string::npos) {
            comma = all.size();
        }
        const std::string entry = trim(all.substr(start, comma - start));
        const std::size_t colon = entry.find(':');
        if (colon == std::string::npos) {
            throw std::runtime_error("npc_talk_rate_override: '" + entry + "' is not id:rate");
        }
        const int id = wholeNumber(trim(entry.substr(0, colon)), 1, kEnfIdMax);
        const int rate = wholeNumber(trim(entry.substr(colon + 1)), 0, kRateMax);
        if (id < 0) {
            throw std::runtime_error("npc_talk_rate_override: '" + entry + "': the id must be an ENF id, 1 to 64008");
        }
        if (rate < 0) {
            throw std::runtime_error("npc_talk_rate_override: '" + entry + "': the rate must be a percent, 0 to 100");
        }
        if (!out.emplace(id, rate).second) {
            throw std::runtime_error("npc_talk_rate_override: npc " + std::to_string(id) + " is given twice");
        }
        start = comma + 1;
    }
    return out;
}

std::string Describe(const Settings& settings)
{
    std::string text = "npc talk: scale " + std::to_string(settings.scalePercent) + "%, map gap " +
                       std::to_string(settings.mapGapMs) + " ms, same npc gap " +
                       std::to_string(settings.sameNpcGapMs) + " ms, " + std::to_string(settings.rateOverrides.size()) +
                       " rate override" + (settings.rateOverrides.size() == 1 ? "" : "s");
    if (!settings.rateOverrides.empty()) {
        std::string list;
        for (const auto& [id, rate] : settings.rateOverrides) {
            list += (list.empty() ? "" : ", ") + std::to_string(id) + ":" + std::to_string(rate);
        }
        text += " (" + list + ")";
    }
    return text;
}

int EffectiveRate(const Settings& settings, int npcId, int dataRate)
{
    const auto it = settings.rateOverrides.find(npcId);
    if (it != settings.rateOverrides.end()) {
        return it->second;
    }
    if (settings.scalePercent == 100) {
        return dataRate; // the original's, whatever the data holds
    }
    const long long scaled = static_cast<long long>(dataRate) * settings.scalePercent / 100;
    return static_cast<int>(std::clamp<long long>(scaled, 0, kRateMax));
}

bool Pacer::Allow(const Settings& settings, int mapId, int npcId, long long nowMs)
{
    if (settings.mapGapMs <= 0 && settings.sameNpcGapMs <= 0) {
        return true;
    }
    const auto onMap = lastOnMap_.find(mapId);
    if (settings.mapGapMs > 0 && onMap != lastOnMap_.end() && !within(nowMs, onMap->second, settings.mapGapMs)) {
        return false;
    }
    const std::tuple<int, int> key{mapId, npcId};
    const auto byNpc = lastByNpc_.find(key);
    if (settings.sameNpcGapMs > 0 && byNpc != lastByNpc_.end() &&
        !within(nowMs, byNpc->second, settings.sameNpcGapMs)) {
        return false;
    }
    lastOnMap_[mapId] = nowMs;
    lastByNpc_[key] = nowMs;
    return true;
}

void Pacer::Clear()
{
    lastOnMap_.clear();
    lastByNpc_.clear();
}

} // namespace verity::npctalk
