// A-NPCTALK: [game] npc_talk_*, the npcs' ambient lines (verity_port.h, src/npctalk/NpcTalk.h).
#include "PortNpcTalk.h"
#include "verity_port.h"

#include <compat/SysUtils.h>

#include <atomic>

namespace verity::port {

namespace {
// Set once at start-up, before the game timer runs; read on the game thread alone.
npctalk::Settings g_settings;
npctalk::Pacer g_pacer;
std::atomic<bool> g_original{true};
} // namespace

void SetNpcTalkSettings(const npctalk::Settings& settings)
{
    g_settings = settings;
    g_pacer.Clear();
    g_original.store(settings.Original());
}

int NpcTalkRate(int npc_id, int rate)
{
    if (g_original.load()) {
        return rate;
    }
    return npctalk::EffectiveRate(g_settings, npc_id, rate);
}

bool NpcTalkAllowed(int map_id, int npc_id)
{
    if (g_original.load()) {
        return true;
    }
    const Sysutils::TTimeStamp now = Sysutils::DateTimeToTimeStamp(Sysutils::Now());
    const long long nowMs = static_cast<long long>(now.Date) * Sysutils::kMSecsPerDay + now.Time;
    return g_pacer.Allow(g_settings, map_id, npc_id, nowMs);
}

} // namespace verity::port
