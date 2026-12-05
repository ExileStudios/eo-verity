// A-SLN: what the SLN reads from the game port (verity_port.h, namespace verity::sln). The check-in carries no player
// count; the SLN connects and reads the online list before any login, as EOSERV answers it with SLN on [code: EOSERV
// src/handlers/Players.cpp Players_List: PLAYERS REQUEST and LIST for any connection state, `character->bot &&
// !from_character` shown with ICON_SLN_BOT, 20]. The original answers both only to a player in the game [code:
// Packets.cpp OP_PLAYERS AC_REQUEST, AC_LIST: `if (!player->logged_in) return false`], so with [sln] on they are
// answered before the login too, with bots marked; a player in the game is answered by the original's code, bots and
// all, as before. The Watchdog's packets, which the original answers before the login [code: Packets.cpp OP_SYSTEM],
// mark the bots the same way: in LIST with admin level 20, and left out of REQUEST "S"'s online and peak counts.
//
// New code, built with the units because it reads their players and builds their packets.
#include <vcl.h>

#include "Constants.h"
#include "Packets.h"
#include "Player.h"
#include "Players.h"
#include "Sln.h"
#include "verity_port.h"

#include <atomic>
#include <map>
#include <string>

namespace verity::sln {

namespace {

// EOSERV's ICON_SLN_BOT and the SLN's rank for a bot [code: EOSERV src/fwd/character.hpp].
constexpr int kBotMarker = 20;

// Set at start-up, read on the event loop.
std::atomic<bool> gEnabled{false};
BotAccounts gBots;                 // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): set once at start-up
std::map<std::string, bool> gSeen; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): the loop's cache
int gPeak = 0;                     // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): the loop's

bool marks()
{
    return gEnabled && !gBots.empty();
}

int humansOnline(Players* players)
{
    int count = 0;
    for (Player* p : players->players) {
        if (p->logged_in && !IsBot(p)) {
            ++count;
        }
    }
    return count;
}

} // namespace

void Configure(bool enabled, const std::string& botAccounts)
{
    gEnabled = enabled;
    gBots = BotAccounts(botAccounts);
    gSeen.clear();
    gPeak = 0;
}

bool OnlineListBeforeLogin()
{
    return gEnabled;
}

bool IsBot(const Player* player)
{
    if (!marks() || player == nullptr) {
        return false;
    }
    const std::string account = player->account_name.c_str();
    const auto seen = gSeen.find(account);
    if (seen != gSeen.end()) {
        return seen->second;
    }
    const bool bot = gBots.matches(account);
    if (gSeen.size() > 4096) {
        gSeen.clear();
    }
    gSeen.emplace(account, bot);
    return bot;
}

// Server_BuildOnlineList's layout, line for line, with a bot's icon 20 [code: Packets.cpp Server_BuildOnlineList].
String OnlineList(Packets* packets)
{
    Packets* const p = packets;
    String list = p->EO_GetBreakByte(EO_BREAK_BYTE);
    int count = 0;
    for (Player* it : p->players->players) {
        if (!it->logged_in || it->hide_online) {
            continue;
        }
        list.Insert(it->name, list.Length() + 1);
        list.Insert(p->EO_GetBreakByte(EO_BREAK_BYTE), list.Length() + 1);
        list.Insert(it->title, list.Length() + 1);
        list.Insert(p->EO_GetBreakByte(EO_BREAK_BYTE), list.Length() + 1);
        list.Insert(p->EO_EncodeNumber(it->level, 1), list.Length() + 1);
        int icon = 1;
        if (IsBot(it)) {
            icon = kBotMarker;
        } else if (it->in_party) {
            icon = it->admin_level > AdminLevel_LightGuide ? (it->admin_level < AdminLevel_HighGameMaster ? 9 : 10) : 6;
        } else if (it->admin_level > AdminLevel_LightGuide) {
            icon = it->admin_level < AdminLevel_HighGameMaster ? 4 : 5;
        }
        list.Insert(p->EO_EncodeNumber(icon, 1), list.Length() + 1);
        list.Insert(p->EO_EncodeNumber(it->class_id, 1), list.Length() + 1);
        list.Insert(it->guild_tag, list.Length() + 1);
        if (it->guild_tag.Length() == 2) {
            list.Insert(" ", list.Length() + 1);
        }
        if (it->guild_tag.Length() == 1) {
            list.Insert("  ", list.Length() + 1);
        }
        if (!it->guild_tag.Length()) {
            list.Insert("   ", list.Length() + 1);
        }
        list.Insert(p->EO_GetBreakByte(EO_BREAK_BYTE), list.Length() + 1);
        count++;
    }
    list.Insert(p->EO_EncodeNumber(count, 2), 1);
    return list;
}

// Server_BuildOnlineNames's layout, without the bots [code: Packets.cpp Server_BuildOnlineNames].
String OnlineNames(Packets* packets)
{
    Packets* const p = packets;
    String names = p->EO_GetBreakByte(EO_BREAK_BYTE);
    int count = 0;
    for (Player* it : p->players->players) {
        if (!it->logged_in || it->hide_online || IsBot(it)) {
            continue;
        }
        names.Insert(it->name, names.Length() + 1);
        names.Insert(p->EO_GetBreakByte(EO_BREAK_BYTE), names.Length() + 1);
        count++;
    }
    names.Insert(p->EO_EncodeNumber(count, 2), 1);
    return names;
}

int ListedAdminLevel(const Player* player)
{
    return IsBot(player) ? kBotMarker : player->admin_level;
}

int ListedOnline(Players* players)
{
    return marks() ? humansOnline(players) : players->GetOnlineCount();
}

int ListedPeak(Players* players)
{
    return marks() ? gPeak : players->GetPeakOnline();
}

void PeakCounted(Players* players)
{
    if (!marks()) {
        return;
    }
    const int now = humansOnline(players);
    if (now > gPeak) {
        gPeak = now;
    }
}

} // namespace verity::sln
