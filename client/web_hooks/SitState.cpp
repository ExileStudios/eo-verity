// For the page's touch controls (client/web/verity-controls.js), in every browser build: after each pass, whether the
// player's own character sits, on the floor or on a chair, as the game holds it. On a change the window gets a
//   verity-sit event, detail { sitting: bool }
// The game sets and clears that state itself, from the server's packets (the sit and stand replies, the player list
// on entering a map or reconnecting: Sys_players.cpp) and on a turn or a step, so a refused sit is never shown. Off
// the game screen (the menus, a lost connection) it is false. It reads
// the game's state with the game's own Players::IsSittingOnFloor and IsSittingOnChair and changes nothing
// (ADAPTATIONS: Touch devices, the Sit control reads Stand while sitting).
#include <vcl.h>
#pragma hdrstop

#if defined(__EMSCRIPTEN__)

#include "Sys_players.h"
#include "Tmainform.h"

#include <verity/legacy/Loop.h>

#include <emscripten/em_js.h>

// clang-format off
EM_JS(void, ShowSitting, (int sitting), {
    window.dispatchEvent(new CustomEvent('verity-sit', { detail: { sitting: sitting !== 0 } }));
});
// clang-format on

namespace {

int last_sitting = -1;

bool OwnCharacterSits()
{
    if (!MainForm || !MainForm->animation || !MainForm->players || !MainForm->net_client)
        return false;
    if (MainForm->animation->GetScreenMode() != ScreenMode_Game)
        return false;
    const int own_id = MainForm->net_client->GetPlayerId();
    return MainForm->players->IsSittingOnFloor(own_id) || MainForm->players->IsSittingOnChair(own_id);
}

void PublishSitting()
{
    const int sitting = OwnCharacterSits() ? 1 : 0;
    if (sitting == last_sitting)
        return;
    last_sitting = sitting;
    ShowSitting(sitting);
}

const bool kInstalled = [] {
    verity::legacy::AddIdleHooks(nullptr, PublishSitting);
    return true;
}();

} // namespace

#endif
