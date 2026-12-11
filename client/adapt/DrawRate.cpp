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
// How long before the program clock's now_ms the page's latest display refresh began (verity-present.js sets
// Module.verityRefreshAt to each animation frame's time); -1 when the page has shown none. The refresh times are
// regular, but the two clocks are read coarsely: the program clock in whole ms, and Firefox's performance.now() to
// 1 ms with a jitter, so `performance.now() - at` put up to 2 ms of noise on each frame's time, a frame now and then
// moving 0 px and the next 2 (the walk is 1.1 px a 60 Hz refresh). The page clock's lead over the program clock is
// constant: taken as its least reading over the latest 64 draws, the refresh's time on the program clock is steady.
// Fills page[0] with the refresh's time on the program clock, page[1] with the refreshes counted, page[2] with the
// page clock's step (0 until 30 readings: VerityRefreshCadence); returns 0 when the page has shown none.
EM_JS(int, VerityPageRefresh, (double now_ms, double* page), {
    const at = Module.verityRefreshAt;
    if (typeof at !== "number") return 0;
    const reading = performance.now();
    if (self.verityClockRead) self.verityClockRead(reading);
    const leads = Module.verityClockLeads || (Module.verityClockLeads = []);
    leads.push(reading - now_ms);
    if (leads.length > 64) leads.shift();
    const out = page >> 3;
    HEAPF64[out] = at - Math.min(...leads);
    HEAPF64[out + 1] = Module.verityRefreshCount || 0;
    HEAPF64[out + 2] = (Module.verityClockReads || 0) >= 30 ? (Module.verityClockStep || 0) : 0;
    return 1;
});
// Whether the frame the program presented last is still waiting for the page's next refresh (verity-present.js sets
// Module.verityShownSerial when it shows one).
EM_JS(int, VerityPageFramePending, (), {
    const frame = Module.verityFrame;
    return Module.verityPresenting && frame && frame.serial !== Module.verityShownSerial ? 1 : 0;
});
// clang-format on
#else
int VerityPageWantsModern()
{
    return 0;
}
int VerityPageRefresh(double, double*)
{
    return 0;
}
int VerityPageFramePending()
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
// A pass moves the map and every walker 8 px across and 4 down (MapController::Animate's 8 and 4 * GetScrollStep(), the
// walk offsets' 8 and 4 * walk_frame): a step's slant, across twice down. The least part of a pass that keeps to that
// slant on whole pixels is a quarter, 2 px across and 1 down.
constexpr int kSlantSteps = 4;
// A refresh older than this (a hidden page, a page that shows nothing): the draw stands for its own time.
constexpr double kOldestRefreshMs = 100;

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
    int before[2] = {0, 0}; // the pass before `previous`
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
    double now_ms = 0;
    double frame_ms = 0; // the time the latest draw stood for (VerityFrameMs)
    double refresh_age_ms = -1;
    std::uint64_t pass = 0; // the multimedia tick count at the latest animation pass
    std::uint64_t aged_pass = ~std::uint64_t{0};
    Snapshot snapshot;
    compat::borland::RandomState extra_random;
    ScrollPasses scroll;
    VerityRefreshCadence cadence;
};

// An npc of the game's list: 0.0.28 keeps them by value, 0.3.29K by pointer.
#if defined(VERITY_GAME_0329K)
Npc& NpcOf(Npc* npc)
{
    return *npc;
}
#else
Npc& NpcOf(Npc& npc)
{
    return npc;
}
#endif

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
    state.now_ms = now;
    if (!state.modern) {
        // Classic draws no in-between frame; alpha is the original's place in the pass, as it always was.
        const double into_tick = std::clamp((now - verity::legacy::LastMultimediaTickMs()) / kTickMs, 0.0, 1.0);
        state.alpha = std::clamp((since_pass + into_tick) / kTicksPerStep, 0.0, 1.0);
        return;
    }
    double page[3] = {0, 0, 0};
    state.refresh_age_ms = -1;
    if (VerityPageRefresh(now, page))
        state.refresh_age_ms = std::max(0.0, now - state.cadence.At(page[1], page[0], page[2]));
    // A coarse clock's refresh time stands up to two of its steps back (VerityRefreshCadence).
    state.frame_ms = VerityFrameMs(now, state.refresh_age_ms, state.frame_ms, kOldestRefreshMs + 2 * page[2]);
    state.alpha = VerityAlphaAt(state.frame_ms, verity::legacy::LastMultimediaTickMs(), since_pass);
}

void (*draw_probe)(const VerityDrawProbeFrame&) = nullptr;

void AfterIdle()
{
    DrawRate& state = State();
    if (draw_probe) {
        // The probe reads what was drawn through the same hooks; the next draw's choices stay as they were.
        const bool moved = state.moved;
        draw_probe(VerityDrawProbeFrame{state.now_ms, state.alpha, state.frame_ms, state.refresh_age_ms, state.modern,
                                        state.extra});
        state.moved = moved;
    }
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

void VeritySetDrawProbe(void (*probe)(const VerityDrawProbeFrame& frame))
{
    draw_probe = probe;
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
    // One quantized progress for every axis and every layer: alpha to the nearest quarter of the pass (a half up, so a
    // draw that stands before the latest pass, alpha below 0, lands where the same time drawn after it does). Each
    // in-between place is then a whole number of the step's least moves on its way, across exactly twice down. Each
    // axis rounded by itself from alpha (1.3.1-dev), the 8 px across moved in 1 px steps and the 4 down in steps of
    // their own, so across ran up to 1 px ahead of or behind twice down: the map shook side to side while the walk went
    // straight.
    const double part = std::floor(alpha * kSlantSteps + 0.5) / kSlantSteps;
    return from + static_cast<int>(std::lround((to - from) * part));
}

double VerityFrameMs(double now_ms, double refresh_age_ms, double last_frame_ms, double oldest_ms)
{
    const double frame = refresh_age_ms >= 0 && refresh_age_ms <= oldest_ms ? now_ms - refresh_age_ms : now_ms;
    return std::max(frame, last_frame_ms);
}

double VerityRefreshCadence::At(double count, double at_ms, double clock_step_ms)
{
    if (clock_step_ms < kCoarseClockMs) {
        seen_.clear();
        return at_ms;
    }
    // The least-squares line through the refreshes seen, (number, time): its time for refresh n, and its refresh.
    struct Line {
        double refresh_ms = 0;
        double at(double n) const { return mean_t + (n - mean_n) * refresh_ms; }
        double mean_n = 0;
        double mean_t = 0;
        bool even = false; // enough refreshes, a cadence a display has
    };
    const auto fit = [this]() {
        Line line;
        if (seen_.size() < 3 || seen_.back().count - seen_.front().count < kLeastSpan)
            return line;
        for (const Seen& s : seen_) {
            line.mean_n += s.count;
            line.mean_t += s.at_ms;
        }
        line.mean_n /= static_cast<double>(seen_.size());
        line.mean_t /= static_cast<double>(seen_.size());
        double nn = 0;
        double nt = 0;
        for (const Seen& s : seen_) {
            nn += (s.count - line.mean_n) * (s.count - line.mean_n);
            nt += (s.count - line.mean_n) * (s.at_ms - line.mean_t);
        }
        line.refresh_ms = nn > 0 ? nt / nn : 0;
        line.even = line.refresh_ms >= kFastestRefreshMs && line.refresh_ms <= kSlowestRefreshMs;
        return line;
    };
    if (seen_.empty() || count != seen_.back().count) {
        const Line before = fit();
        if (before.even) {
            // A clamped time lies within half a step of the line, either way. The callbacks are counted, not the
            // display's refreshes: a busy page (Firefox's refresh driver late, a long task) runs one for two refreshes
            // now and then, and its time then lies ahead of the line, but on a clamped clock that cannot be told from
            // a late refresh within the step, and counting it in moved the frames by a refresh at a guess (the walk
            // 1 px back and forth). The line takes such refreshes into its cadence instead. A time further off than
            // two steps and four refreshes (the page busy for a while) refits it to the latest kLatestKept refreshes,
            // and a long stop (a hidden page) starts it again.
            const double off = std::abs(at_ms - before.at(count));
            if (off >= kLongestStopMs)
                seen_.clear();
            else if (off >= 2 * clock_step_ms + 4 * before.refresh_ms && seen_.size() > kLatestKept)
                seen_.erase(seen_.begin(), seen_.end() - static_cast<std::ptrdiff_t>(kLatestKept));
        }
        seen_.push_back({count, at_ms});
        if (seen_.size() > kSamples)
            seen_.erase(seen_.begin());
    }
    const Line line = fit();
    if (!line.even)
        return at_ms - clock_step_ms;
    // The clamped times lie up to a step before the refreshes': the line too, by half a step on the whole. One step
    // back from it stands before the coarse program clock (the same clock, clamped alike), which the game's logic has
    // reached: its passes are made by then.
    return line.at(count) - clock_step_ms;
}

double VerityAlphaAt(double frame_ms, double last_tick_ms, int ticks_since_pass)
{
    const double pass_ms = last_tick_ms - ticks_since_pass * kTickMs;
    return std::clamp((frame_ms - pass_ms) / (kTicksPerStep * kTickMs), -1.0, 1.0);
}

int VerityWalkFrame::Times(int factor) const
{
    if (!walking_ || !VerityInterpolating())
        return factor * value_;
    DrawRate& state = State();
    state.moved = true;
    return VerityWalkAt(factor, value_, continued_, state.alpha);
}

int VerityWalkAt(int factor, int walk_frame, bool continued, double alpha)
{
    // Before the latest pass: a step that began at it from standing (walk_frame 0, not straight on from another) was
    // at its start then.
    const bool from_standing = walk_frame <= 0 && !continued;
    return VerityStepBetween(factor * (walk_frame - 1), factor * walk_frame, alpha < 0 && from_standing ? 0.0 : alpha);
}

void VerityScrollPassed(int x, int y)
{
    ScrollPasses& scroll = State().scroll;
    const int now[2] = {x, y};
    for (int axis = 0; axis < 2; ++axis) {
        scroll.before[axis] = scroll.known ? scroll.previous[axis] : now[axis];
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
    const ScrollPasses& scroll = State().scroll;
    const int from = scroll.previous[axis];
    // Before the latest pass: back along the latest move while the scroll was moving at the pass before too (as the
    // walker it follows, VerityWalkFrame::Times); otherwise it stood at the pass before.
    const int earlier = from - scroll.before[axis];
    const bool went_on = earlier != 0 && std::abs(earlier) <= kLargestScrollStep;
    return VerityStepBetween(from, offset, alpha < 0 && !went_on ? 0.0 : alpha);
}

int VerityDrawnScroll(int offset, int axis)
{
    DrawRate& state = State();
    if (!state.drawing || !state.modern || !ScrollMoving(offset, axis))
        return offset;
    state.moved = true;
    return VerityScrollAt(offset, axis, state.alpha);
}

namespace {

// MapController::Animate's scroll offset at rest on the tile (x, y), the view centred on it (axis 0 = x, 1 = y).
int RestOffset(int x, int y, int axis)
{
    return axis == 0 ? 32 * y - 32 * x : -16 * x - 16 * y;
}

// A map drawn `across` px a tile across and half that down (the view's 32 and 16): how far it is drawn from its place
// at rest, for the view's drawn distance (away_x, away_y) from rest. Down, its share rounded half away from zero;
// across, twice that: a step moves the view twice as far across as down, and the view keeps exactly to that slant
// (VerityStepBetween), so the map does too, moving across and down together, never one alone (1.3.1-dev rounded
// across by itself and down as half of it, rounded up in size: across moved alone between two moves together, 1 px off
// the walk's line every other move; rounded each by itself before that, down moved alone). The rounding is odd (a
// distance and its mirror round alike), so the own player's walk offset, the mirror of the view's, cancels it to the
// pixel. An offset that is not on a step's slant (the axes more than 2 px apart from 2:1): each axis rounded by itself.
int SlantShare(int away_x, int away_y, int across, int axis)
{
    if (std::abs(std::abs(away_x) - 2 * std::abs(away_y)) > 2)
        return static_cast<int>(std::lround((axis == 0 ? away_x : away_y) * across / 32.0));
    const int down = static_cast<int>(std::lround(away_y * across / 32.0));
    if (axis == 1)
        return down;
    return away_x < 0 ? -2 * std::abs(down) : 2 * std::abs(down);
}

// Whether a drawn distance from rest is a step on its way (within a tile on both axes, and a pass's move further, which
// a draw before the latest pass goes back, VerityAlphaAt), not a warp or a new map.
bool WithinATile(int away_x, int away_y)
{
    return std::abs(away_x) <= 32 + 8 && std::abs(away_y) <= 16 + 4;
}

} // namespace

int VerityOverlayAt(int pixels, int drawn_x, int drawn_y, int center_x, int center_y, int axis)
{
    // DrawFullMinimap draws a map tile 14 px across and 7 down from the next, against the view's 32 and 16.
    const int away_x = drawn_x - RestOffset(center_x, center_y, 0);
    const int away_y = drawn_y - RestOffset(center_x, center_y, 1);
    if (!WithinATile(away_x, away_y))
        return pixels;
    return SlantShare(away_x, away_y, 14, axis);
}

int VerityDrawnOverlay(int pixels, int axis)
{
    const DrawRate& state = State();
    if (!state.drawing || !state.modern || !MainForm || !MainForm->map)
        return pixels;
    MapController* map = MainForm->map;
    return VerityOverlayAt(pixels, map->GetScrollOffsetX(), map->GetScrollOffsetY(), map->GetCenterX(),
                           map->GetCenterY(), axis);
}

int VerityRadarSlideAt(int drawn_x, int drawn_y, int self_x, int self_y, int axis)
{
    // DrawMinimap lays a tile 4 px across and 2 down from the next, around the player's tile.
    const int away_x = drawn_x - RestOffset(self_x, self_y, 0);
    const int away_y = drawn_y - RestOffset(self_x, self_y, 1);
    if (!WithinATile(away_x, away_y))
        return 0;
    return SlantShare(away_x, away_y, 4, axis);
}

int VerityRadarSlide(int self_x, int self_y, int axis)
{
    const DrawRate& state = State();
    if (!state.drawing || !state.modern || !MainForm)
        return 0;
    return VerityRadarSlideAt(MainForm->map->GetScrollOffsetX(), MainForm->map->GetScrollOffsetY(), self_x, self_y,
                              axis);
}

int VerityMinimapWalkAt(int walk_x, int walk_y, int across, int axis)
{
    return SlantShare(walk_x, walk_y, across, axis);
}

int VerityMinimapWalk(bool walking, int walk_direction, const VerityWalkFrame& walk_frame, int across, int axis)
{
    if (!walking || !VerityInterpolating())
        return 0;
    // The walk offset as Player::GetAnimatedPosition and Npc::GetAnimatedPosition draw it: back toward the tile left,
    // less each frame (8 and 4 times walk_frame, interpolated: VerityWalkFrame::Times).
    const bool back_x = walk_direction == FacingDirection_Left || walk_direction == FacingDirection_Down;
    const bool back_y = walk_direction == FacingDirection_Left || walk_direction == FacingDirection_Up;
    if (!back_x && walk_direction != FacingDirection_Up && walk_direction != FacingDirection_Right)
        return 0;
    const int x = 8 * walk_frame;
    const int y = 4 * walk_frame;
    const int walk_x = back_x ? 24 - x : x - 24;
    const int walk_y = back_y ? 12 - y : y - 12;
    return VerityMinimapWalkAt(walk_x, walk_y, across, axis);
}

bool VerityDrawExtra()
{
    DrawRate& state = State();
    if (!state.modern || !state.moved_before || !MainForm || MainForm->animation->GetScreenMode() != ScreenMode_Game ||
        MainForm->map->warp_pending || MainForm->map->loading_map ||
        MainForm->animation->interface_controller->timed_text_visible)
        return false;
    // A frame of this refresh already waits for the screen (input or a socket message woke the program mid-refresh):
    // it stands for the same refresh (VerityFrameMs), so drawing again would show nothing new, unless a pass came in
    // between, which would show the walk ahead of its time. The walk still moved: the next draw is an extra frame.
    if (VerityPageFramePending()) {
        state.moved = state.moved_before;
        return false;
    }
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
