// The other players' TP drains and recoveries (OthersTp.h). The 0.3.29K tree only: 0.0.28 has no TP packet.
#include <vcl.h>
#pragma hdrstop

#include "OthersTp.h"

#if defined(VERITY_GAME_0329K)

#include "Packetcontrols.h"
#include "Sys_players.h"
#include "Tmainform.h"

namespace {

constexpr int kKindDrain = 1;
constexpr int kKindRecovery = 2;
constexpr int kEntryBytes = 5;
// Players::ShowDamage's kinds for TP, as the client shows its own: 2 a drain, 3 a heal.
constexpr char kShownDrain = 2;
constexpr char kShownRecovery = 3;
// The passes the bar stays, as the client's own TP bar after a drain or a heal.
constexpr int kBarPasses = 8;

} // namespace

void VerityShowOthersTp(int action, const System::AnsiString& packet)
{
    if (action != AC_LIST || packet.Length() < 1 || !MainForm || !MainForm->net_client || !MainForm->players)
        return;
    Client* client = MainForm->net_client;
    const int kind = client->DecodeNumber(packet.SubString(1, 1));
    char shown = 0;
    if (kind == kKindDrain)
        shown = kShownDrain;
    else if (kind == kKindRecovery)
        shown = kShownRecovery;
    else
        return;
    const int own_id = client->GetPlayerId();
    for (int at = 2; at + kEntryBytes - 1 <= packet.Length(); at += kEntryBytes) {
        const int player_id = client->DecodeNumber(packet.SubString(at, 2));
        const int percent = client->DecodeNumber(packet.SubString(at + 2, 1));
        const int amount = client->DecodeNumber(packet.SubString(at + 3, 2));
        if (player_id == own_id || !MainForm->players->HasPlayer(player_id))
            continue;
        MainForm->players->ShowDamage(player_id, amount, shown);
        MainForm->players->ShowManaBar(player_id, percent, kBarPasses);
    }
}

#else

void VerityShowOthersTp(int, const System::AnsiString&) {}

#endif
