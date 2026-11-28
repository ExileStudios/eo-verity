// The drawing rate, Classic or Modern (DrawRate.h).
#include <vcl.h>
#pragma hdrstop

#include "DrawRate.h"

#include "Animationprotector.h"
#include "Ctrl_game.h"
#include "Ctrl_interface.h"
#include "Mapprotection.h"
#include "Sys_edits.h"
#include "Sys_npcs.h"
#include "Sys_players.h"
#include "Tmainform.h"

#include <compat/BorlandRandom.h>
#include <verity/host/Host.h>
#include <verity/legacy/Loop.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

#if defined(__EMSCRIPTEN__)
#include <emscripten/em_js.h>
// clang-format off
EM_JS(int, VerityPageWantsModern, (), {
    return Module.verityDrawRate === "modern" ? 1 : 0;
});
// clang-format on
#else
int VerityPageWantsModern()
{
    return 0;
}
#endif

namespace {

// The original's animation pass (TMainForm::HandleMMTimerEvent): every tenth tick of 0.0.28's 12 ms multimedia timer,
// every twentieth of 0.3.29K's 6 ms one.
#if defined(VERITY_GAME_0329K)
constexpr int kTicksPerStep = 20;
constexpr double kTickMs = 6.0;
#else
constexpr int kTicksPerStep = 10;
constexpr double kTickMs = 12.0;
#endif
// A scroll offset that moves further than this in one pass jumped (a warp, a new map): drawn at once.
constexpr int kLargestScrollStep = 16;

struct Snapshot {
    bool redraw_needed = false;
    bool cursor_moved = false;
    bool text_changed = false;
    int amount_slider_offset = 0;
    std::vector<char> player_redraw;
    std::vector<char> npc_redraw;
};

// The scroll offsets MapController::Animate left at the last two animation passes.
struct ScrollPasses {
    int previous[2] = {0, 0};
    int last[2] = {0, 0};
    bool known = false;
};

struct DrawRate {
    bool modern = false;
    bool drawing = false; // inside OnIdle
    bool extra = false;   // this OnIdle draws an extra frame
    bool moved = false;   // the draw interpolated something (a walker or the scroll)
    bool moved_before = false;
    double alpha = 1.0;
    std::uint64_t pass = 0; // the multimedia tick count at the latest animation pass
    std::uint64_t aged_pass = ~std::uint64_t{0};
    Snapshot snapshot;
    compat::borland::RandomState extra_random;
    ScrollPasses scroll;
};

// An npc of the game's list: 0.0.28 keeps them by value, 0.3.29K by pointer.
Npc& NpcOf(Npc& npc)
{
    return npc;
}
Npc& NpcOf(Npc* npc)
{
    return *npc;
}

DrawRate& State()
{
    static DrawRate state;
    return state;
}

void BeforeIdle()
{
    DrawRate& state = State();
    state.modern = VerityPageWantsModern() != 0;
    state.drawing = true;
    state.moved_before = state.moved;
    state.moved = false;
    const int since_pass = MainForm ? MainForm->timer_ticks % kTicksPerStep : 0;
    state.pass = verity::legacy::MultimediaTicks() - static_cast<std::uint64_t>(since_pass);
    const double now = static_cast<double>(verity::host::Current().NowMs());
    const double into_tick = std::clamp((now - verity::legacy::LastMultimediaTickMs()) / kTickMs, 0.0, 1.0);
    state.alpha = std::clamp((since_pass + into_tick) / kTicksPerStep, 0.0, 1.0);
}

void AfterIdle()
{
    DrawRate& state = State();
    state.drawing = false;
    if (!state.extra)
        return;
    state.extra = false;
    compat::borland::SetThreadState(nullptr);
    const Snapshot& saved = state.snapshot;
    MainForm->redraw_needed = saved.redraw_needed;
    MainForm->map->cursor_moved = saved.cursor_moved;
    MainForm->edits->text_changed = saved.text_changed;
    MainForm->animation->game->amount_slider_offset = saved.amount_slider_offset;
    std::vector<Player>& players = MainForm->players->players;
    for (std::size_t i = 0; i < players.size() && i < saved.player_redraw.size(); ++i)
        players[i].redraw = saved.player_redraw[i];
    auto& npcs = MainForm->npcs->npcs;
    for (std::size_t i = 0; i < npcs.size() && i < saved.npc_redraw.size(); ++i)
        NpcOf(npcs[i]).redraw = saved.npc_redraw[i];
}

bool Installed()
{
    static const bool installed = [] {
        verity::legacy::AddIdleHooks(BeforeIdle, AfterIdle);
        return true;
    }();
    return installed;
}

// The hooks are installed before the first frame is drawn (static initialisation of this unit).
const bool kInstalled = Installed();

} // namespace

// Every idle hook, as the platform runs them around OnIdle (platform/src/legacy/Forms.cpp): the drawing rate's
// (installed above) and any other, such as the test builds' game-state hook (client/test_hooks).
VerityDrawPass::VerityDrawPass()
{
    verity::legacy::RunBeforeIdleHook();
}

VerityDrawPass::~VerityDrawPass()
{
    verity::legacy::RunAfterIdleHook();
}

bool VerityInterpolating()
{
    const DrawRate& state = State();
    return state.modern && state.drawing;
}

double VerityStepAlpha()
{
    return State().alpha;
}

int VerityStepBetween(int from, int to, double alpha)
{
    return from + static_cast<int>(std::lround((to - from) * alpha));
}

int VerityWalkFrame::Times(int factor) const
{
    if (!walking_ || !VerityInterpolating())
        return factor * value_;
    DrawRate& state = State();
    state.moved = true;
    return VerityStepBetween(factor * (value_ - 1), factor * value_, state.alpha);
}

void VerityScrollPassed(int x, int y)
{
    ScrollPasses& scroll = State().scroll;
    const int now[2] = {x, y};
    for (int axis = 0; axis < 2; ++axis) {
        scroll.previous[axis] = scroll.known ? scroll.last[axis] : now[axis];
        scroll.last[axis] = now[axis];
    }
    scroll.known = true;
}

namespace {

// Whether the offset is on its way between the last two passes' offsets (VerityScrollAt).
bool ScrollMoving(int offset, int axis)
{
    const ScrollPasses& scroll = State().scroll;
    if (!scroll.known || offset != scroll.last[axis])
        return false;
    const int from = scroll.previous[axis];
    return from != offset && std::abs(offset - from) <= kLargestScrollStep;
}

} // namespace

int VerityScrollAt(int offset, int axis, double alpha)
{
    if (!ScrollMoving(offset, axis))
        return offset;
    return VerityStepBetween(State().scroll.previous[axis], offset, alpha);
}

int VerityDrawnScroll(int offset, int axis)
{
    DrawRate& state = State();
    if (!state.drawing || !state.modern || !ScrollMoving(offset, axis))
        return offset;
    state.moved = true;
    return VerityScrollAt(offset, axis, state.alpha);
}

bool VerityDrawExtra()
{
    DrawRate& state = State();
    if (!state.modern || !state.moved_before || !MainForm || MainForm->animation->GetScreenMode() != ScreenMode_Game ||
        MainForm->map->warp_pending || MainForm->map->loading_map ||
        MainForm->animation->interface_controller->timed_text_visible)
        return false;
    Snapshot& saved = state.snapshot;
    saved.redraw_needed = MainForm->redraw_needed;
    saved.cursor_moved = MainForm->map->cursor_moved;
    saved.text_changed = MainForm->edits->text_changed;
    saved.amount_slider_offset = MainForm->animation->game->amount_slider_offset;
    saved.player_redraw.clear();
    for (const Player& player : MainForm->players->players)
        saved.player_redraw.push_back(player.redraw);
    saved.npc_redraw.clear();
    for (auto& npc : MainForm->npcs->npcs)
        saved.npc_redraw.push_back(NpcOf(npc).redraw);
    // The extra frame's random draws (effect flicker, wraith alpha) come from a copy of the generator, so the game's
    // own sequence is the one Classic draws from.
    state.extra_random = compat::borland::ThreadState();
    compat::borland::SetThreadState(&state.extra_random);
    state.extra = true;
    MainForm->redraw_needed = true;
    return true;
}

bool VerityAgeThisFrame()
{
    DrawRate& state = State();
    if (!state.modern)
        return true;
    if (state.aged_pass == state.pass)
        return false;
    state.aged_pass = state.pass;
    return true;
}
