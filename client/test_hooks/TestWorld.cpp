// For the page's tests only (test-hook builds in the browser; nothing in a play build or natively): after each draw,
// the tile the view is centred on, every npc and every player in view, as
//   Module.verityWorld = { x, y, npcs: [{ id, x, y, walking }], players: [{ id, x, y, walking, own }] },
// so a test can click one that has walked (tests/e2e/lib/session.mjs, npc: and playermenu:). It reads the game's
// state and changes nothing.
#include <vcl.h>
#pragma hdrstop

#if defined(__EMSCRIPTEN__) && defined(VERITY_TEST_HOOKS)

#include "Mapprotection.h"
#include "Packetcontrols.h"
#include "Sys_npcs.h"
#include "Sys_players.h"
#include "Tmainform.h"

#include <verity/legacy/Loop.h>

#include <emscripten/em_js.h>

#include <vector>

// Each figure is 5 numbers: id, x, y, walking, own.
// clang-format off
EM_JS(void, ShowWorld, (int x, int y, const int* npcs, int npc_count, const int* players, int player_count), {
    const read = (from, count) => {
        const list = [];
        for (let i = 0; i < count; i++) {
            const at = (from >> 2) + 5 * i;
            list.push({ id: HEAP32[at], x: HEAP32[at + 1], y: HEAP32[at + 2], walking: HEAP32[at + 3] !== 0,
                own: HEAP32[at + 4] !== 0 });
        }
        return list;
    };
    Module.verityWorld = { x, y, npcs: read(npcs, npc_count), players: read(players, player_count) };
});
// clang-format on

namespace {

void Add(std::vector<int>& list, int id, unsigned int x, unsigned int y, bool walking, bool own)
{
    list.insert(list.end(), {id, static_cast<int>(x), static_cast<int>(y), walking ? 1 : 0, own ? 1 : 0});
}

void PublishWorld()
{
    if (!MainForm || !MainForm->map || !MainForm->npcs || !MainForm->players || !MainForm->net_client)
        return;
    std::vector<int> npcs;
    for (const Npc& npc : MainForm->npcs->npcs) {
        if (!npc.dying && !npc.out_of_range)
            Add(npcs, npc.npc_id, npc.x, npc.y, npc.walking || npc.walk_start, false);
    }
    std::vector<int> players;
    const int own_id = MainForm->net_client->GetPlayerId();
    for (const Player& player : MainForm->players->players)
        Add(players, player.player_id, player.x, player.y, player.walking || player.walk_start,
            player.player_id == own_id);
    ShowWorld(MainForm->map->center_x, MainForm->map->center_y, npcs.data(), static_cast<int>(npcs.size() / 5),
              players.data(), static_cast<int>(players.size() / 5));
}

const bool kInstalled = [] {
    verity::legacy::AddIdleHooks(nullptr, PublishWorld);
    return true;
}();

} // namespace

#endif
