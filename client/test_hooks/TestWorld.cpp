// For the page's tests only (test-hook builds in the browser; nothing in a play build or natively): after each draw,
// the tile the view is centred on, the tile under the pointer, whether a clicked path is being walked, every npc and
// every player in view, as
//   Module.verityWorld = { x, y, cursor: { x, y }, path, npcs: [{ id, x, y, walking, w, h }],
//                          players: [{ id, x, y, walking, own }] },
// with an npc's frame size (w, h: the box a click on the map hits it in, Sys_mouse.cpp), so a test can click one that
// has walked (tests/e2e/lib/session.mjs, npc: and playermenu:) or keep clear of it. It reads the game's
// state and changes nothing. Built once per client tree (client/CMakeLists.txt): the 0.0.28 units keep their npcs
// by value, the 0.3.29K units by pointer; the rest is the same.
#include <vcl.h>
#pragma hdrstop

#if defined(__EMSCRIPTEN__) && defined(VERITY_TEST_HOOKS)

#include "Mapprotection.h"
#include "Packetcontrols.h"
#include "Pathfinder.h"
#include "Sys_npcs.h"
#include "Sys_players.h"
#include "Tmainform.h"

#include <verity/legacy/Loop.h>

#include <emscripten/em_js.h>

#include <vector>

// Each figure is 7 numbers: id, x, y, walking, own, frame width, frame height.
// clang-format off
EM_JS(void, ShowWorld, (int x, int y, int cursor_x, int cursor_y, int path, const int* npcs, int npc_count,
                        const int* players, int player_count), {
    const read = (from, count) => {
        const list = [];
        for (let i = 0; i < count; i++) {
            const at = (from >> 2) + 7 * i;
            list.push({ id: HEAP32[at], x: HEAP32[at + 1], y: HEAP32[at + 2], walking: HEAP32[at + 3] !== 0,
                own: HEAP32[at + 4] !== 0, w: HEAP32[at + 5], h: HEAP32[at + 6] });
        }
        return list;
    };
    Module.verityWorld = { x, y, cursor: { x: cursor_x, y: cursor_y }, path: path !== 0, npcs: read(npcs, npc_count),
        players: read(players, player_count) };
});
// clang-format on

namespace {

const Npc& Figure(const Npc& npc)
{
    return npc;
}

const Npc& Figure(const Npc* npc)
{
    return *npc;
}

void Add(std::vector<int>& list, int id, unsigned int x, unsigned int y, bool walking, bool own, int width = 0,
         int height = 0)
{
    list.insert(list.end(),
                {id, static_cast<int>(x), static_cast<int>(y), walking ? 1 : 0, own ? 1 : 0, width, height});
}

void PublishWorld()
{
    if (!MainForm || !MainForm->map || !MainForm->npcs || !MainForm->players || !MainForm->net_client)
        return;
    std::vector<int> npcs;
    for (const auto& kept : MainForm->npcs->npcs) {
        const Npc& npc = Figure(kept);
#if defined(VERITY_GAME_0329K)
        // K's list holds only the npcs in view: it removes one that leaves (Sys_npcs.cpp), and its out_of_range,
        // set true by the constructor (Sys_npc.cpp), is never read or cleared.
        const bool in_view = true;
#else
        const bool in_view = !npc.out_of_range;
#endif
        if (!npc.dying && in_view)
            Add(npcs, npc.npc_id, npc.x, npc.y, npc.walking || npc.walk_start, false, npc.frame_width,
                npc.frame_height);
    }
    std::vector<int> players;
    const int own_id = MainForm->net_client->GetPlayerId();
    for (const Player& player : MainForm->players->players)
        Add(players, player.player_id, player.x, player.y, player.walking || player.walk_start,
            player.player_id == own_id);
    const bool path = MainForm->map->path_finder && MainForm->map->path_finder->IsPathActive();
    ShowWorld(MainForm->map->center_x, MainForm->map->center_y, MainForm->map->GetCursorX(),
              MainForm->map->GetCursorY(), path ? 1 : 0, npcs.data(), static_cast<int>(npcs.size() / 7), players.data(),
              static_cast<int>(players.size() / 7));
}

const bool kInstalled = [] {
    verity::legacy::AddIdleHooks(nullptr, PublishWorld);
    return true;
}();

} // namespace

#endif
