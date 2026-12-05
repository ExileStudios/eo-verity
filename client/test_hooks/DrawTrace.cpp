// For the page's tests only (test-hook builds of 0.3.29K in the browser; nothing in a play build or natively): what
// each draw put on the screen while Modern glides (docs/client/ADAPTATIONS.md A014), one record a draw, in
//   Module.verityDrawTrace = [{ t, now, alpha, frame, age, modern, extra, serial, view: [x, y], player: [x, y],
//                               radar: [x, y], overlay: [x, y], walking, overlayOwn: [x, y], radarFrame: [x, y] }],
// where t is the page's clock (performance.now) at the end of the draw, serial the frame number the draw's Present
// will carry (Module.verityFrame.serial, verity-present.js), view the map's drawn scroll offset, player the own
// character's drawn place on the screen, radar and overlay where the corner radar and the full-map overlay draw one
// fixed map tile (their place for the tile at 0,0, with the slide and the shift), overlayOwn where the full-map overlay
// draws the own character's mark, radarFrame how far the radar's frame (its outer edge pieces) is drawn from its place.
// tests/e2e/lib/jitter.mjs reads it.
// The record reads the drawn values through the game's own getters and changes nothing. Kept to the latest
// kMaxRecords; Module.verityDrawTrace = [] starts a new one.
#include <vcl.h>
#pragma hdrstop

#if defined(__EMSCRIPTEN__) && defined(VERITY_TEST_HOOKS) && defined(VERITY_GAME_0329K)

#include "DrawRate.h"
#include "Mapprotection.h"
#include "Packetcontrols.h"
#include "Sys_players.h"
#include "Tmainform.h"

#include <emscripten/em_js.h>

// clang-format off
EM_JS(void, PushDrawRecord, (double now, double alpha, double frame, double age, int modern, int extra,
                             const int* values), {
    if (!Array.isArray(Module.verityDrawTrace)) return;
    const v = (i) => HEAP32[(values >> 2) + i];
    const trace = Module.verityDrawTrace;
    trace.push({ t: performance.now(), now, alpha, frame, age, modern: modern !== 0, extra: extra !== 0,
        serial: (Module.verityFrame ? Module.verityFrame.serial : 0) + 1, view: [v(0), v(1)], player: [v(2), v(3)],
        radar: [v(4), v(5)], overlay: [v(6), v(7)], walking: v(8) !== 0, overlayOwn: [v(9), v(10)],
        radarFrame: [v(11), v(12)] });
    if (trace.length > 20000) trace.splice(0, trace.length - 20000);
});
// clang-format on

namespace {

void Record(const VerityDrawProbeFrame& frame)
{
    if (!MainForm || !MainForm->map || !MainForm->players || !MainForm->net_client)
        return;
    MapController* map = MainForm->map;
    const int own_id = MainForm->net_client->GetPlayerId();
    for (Player& self : MainForm->players->players) {
        if (self.player_id != own_id)
            continue;
        const int sx = self.x;
        const int sy = self.y;
        const int view_x = map->GetScrollOffsetX();
        const int view_y = map->GetScrollOffsetY();
        // The own character's tile on the screen, as the view draws it, then its step's offset (Sys_player.cpp).
        const Windows::TPoint player = self.GetAnimatedPosition(view_x + 32 * sx - 32 * sy, view_y + 16 * sx + 16 * sy);
        // DrawMinimap: a tile (col, row) of the radius around the player at 4 * col - 4 * row (+ slide); the tile 0,0
        // is col = -sx + radius, row = -sy + radius, and the radius cancels.
        const int radar_x = -4 * sx + 4 * sy + VerityRadarSlide(sx, sy, 0);
        const int radar_y = -2 * sx - 2 * sy + VerityRadarSlide(sx, sy, 1);
        // DrawFullMinimap: origin -14 * centre x + 14 * centre y (and -7, -7), plus the overlay's drawn shift.
        const int overlay_x =
            -14 * map->GetCenterX() + 14 * map->GetCenterY() + VerityDrawnOverlay(2 * map->GetScrollShiftX(), 0);
        const int overlay_y =
            -7 * map->GetCenterX() - 7 * map->GetCenterY() + VerityDrawnOverlay(2 * map->GetScrollShiftY(), 1);
        // DrawFullMinimap draws the own character's mark on its tile (col sx, row sy), off it by its walk's share.
        const int own_x = overlay_x + 14 * sx - 14 * sy + VerityOverlayWalk(self, 0);
        const int own_y = overlay_y + 7 * sx + 7 * sy + VerityOverlayWalk(self, 1);
        // DrawMinimap draws the frame's edge pieces at the places of its last row and column with the slide taken off
        // (screen_x - slide_x): where the radar is.
        const int frame_x = 0;
        const int frame_y = 0;
        const int values[13] = {
            view_x, view_y, player.x, player.y, radar_x, radar_y, overlay_x, overlay_y, self.walking ? 1 : 0,
            own_x,  own_y,  frame_x,  frame_y};
        PushDrawRecord(frame.now_ms, frame.alpha, frame.frame_ms, frame.refresh_age_ms, frame.modern ? 1 : 0,
                       frame.extra ? 1 : 0, values);
        return;
    }
}

const bool kInstalled = [] {
    VeritySetDrawProbe(Record);
    return true;
}();

} // namespace

#endif
