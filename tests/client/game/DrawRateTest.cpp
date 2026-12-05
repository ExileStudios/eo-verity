// The drawing rate's Classic path (docs/client/ADAPTATIONS.md A014): every hook gives the original's value, so the game
// draws, moves and ages its caches exactly as the original. Modern's in-between positions (VerityStepBetween) are
// checked here; Modern itself runs only in the browser (e2e).
#include <vcl.h>

#include "DrawRate.h"
#include "Sys_npc.h"
#include "Sys_player.h"

#include <verity/host/Host.h>
#include <verity/legacy/Loop.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <type_traits>
#include <vector>

namespace {

// The hooks read the program clock, as in the game.
class StillHost final : public verity::host::Host {
public:
    std::uint64_t NowMs() override { return 1000; }
    void Sleep(std::uint32_t) override {}
    std::vector<verity::host::Event> PollEvents() override { return {}; }
    void Present(const verity::gfx::PixelBuffer&, const verity::gfx::Rect&) override {}
    std::string ClipboardText() override { return ""; }
    void ShowMessage(const std::string&, const std::string&) override {}
};

struct HostScope {
    StillHost host;
    HostScope() { verity::host::SetCurrent(&host); }
    ~HostScope() { verity::host::SetCurrent(nullptr); }
    HostScope(const HostScope&) = delete;
    HostScope& operator=(const HostScope&) = delete;
};

} // namespace

TEST_CASE("A014: walk_frame is an int to the game")
{
    VerityWalkFrame frame;
    CHECK(static_cast<int>(frame) == 0);
    frame = -1;
    ++frame;
    CHECK(frame == 0);
    frame++;
    frame++;
    CHECK(frame == 2);
    CHECK(frame + 3 == 5);
    CHECK(8 * frame == 16);
    CHECK(frame >= 2);
    frame = 0;
    CHECK(-8 * frame == 0);
}

TEST_CASE("A014: Classic draws the walk offsets and the scroll offset of the logic")
{
    // The type of Player::walk_frame and Npc::walk_frame (their constructors need the game's forms).
    static_assert(std::is_same_v<decltype(Player::walk_frame), VerityWalkFrame>);
    static_assert(std::is_same_v<decltype(Npc::walk_frame), VerityWalkFrame>);
    VerityWalkFrame player_frame;
    player_frame = -1;
    ++player_frame;
    ++player_frame;
    ++player_frame;
    VerityWalkFrame npc_frame;
    npc_frame = 3;
    HostScope scope;
    verity::legacy::RunBeforeIdleHook();
    CHECK(8 * player_frame == 16);
    CHECK(4 * npc_frame == 12);
    CHECK(VerityDrawnScroll(24, 0) == 24);
    CHECK(VerityDrawnScroll(-8, 1) == -8);
    CHECK(VerityDrawnScroll(30, 0) == 30);
    verity::legacy::RunAfterIdleHook();
}

TEST_CASE("A014: Classic draws 0.3.29K's full-map overlay and radar where the original does")
{
    // A step right under way (MapController::Animate: x 32 then 24 from rest, shift 6; y 16 then 12, shift 3), which
    // Modern would draw between: Classic draws the pass's 2 * shift, and the radar with no slide.
    VerityScrollPassed(32, 16);
    VerityScrollPassed(24, 12);
    HostScope scope;
    verity::legacy::RunBeforeIdleHook();
    CHECK(VerityDrawnOverlay(12, 0) == 12);
    CHECK(VerityDrawnOverlay(6, 1) == 6);
    CHECK(VerityRadarSlide(1, 0, 0) == 0);
    CHECK(VerityRadarSlide(1, 0, 1) == 0);
    // A walker's mark on either minimap: on its tile, as the original draws it.
    VerityWalkFrame walk_frame;
    walk_frame = -1;
    ++walk_frame;
    for (int direction = FacingDirection_Down; direction <= FacingDirection_Right; ++direction) {
        for (int axis = 0; axis < 2; ++axis) {
            CHECK(VerityMinimapWalk(true, direction, walk_frame, 14, axis) == 0);
            CHECK(VerityMinimapWalk(true, direction, walk_frame, 4, axis) == 0);
        }
    }
    verity::legacy::RunAfterIdleHook();
    {
        const VerityDrawPass pass;
        CHECK(VerityDrawnOverlay(12, 0) == 12);
        CHECK(VerityRadarSlide(1, 0, 1) == 0);
    }
    CHECK(VerityDrawnOverlay(-4, 0) == -4);
}

TEST_CASE("A014: Classic never draws an extra frame and ages the caches on every draw")
{
    HostScope scope;
    for (int draw = 0; draw < 3; ++draw) {
        verity::legacy::RunBeforeIdleHook();
        CHECK_FALSE(VerityDrawExtra());
        CHECK(VerityAgeThisFrame());
        CHECK_FALSE(VerityInterpolating());
        verity::legacy::RunAfterIdleHook();
    }
}

TEST_CASE("A014: a VerityDrawPass draws as OnIdle's hooks do (0.3.29K draws from Timer1Timer)")
{
    HostScope scope;
    for (int draw = 0; draw < 3; ++draw) {
        const VerityDrawPass pass;
        CHECK_FALSE(VerityDrawExtra());
        CHECK(VerityAgeThisFrame());
        CHECK_FALSE(VerityInterpolating());
        CHECK(VerityDrawnScroll(24, 0) == 24);
    }
    CHECK_FALSE(VerityInterpolating());
}

TEST_CASE("A014: Modern moves a walker and the map it follows evenly and alike in all four directions")
{
    // Gfx_sprites draws the walker k * walk_frame added (+1) or taken away (-1) on each axis, x then y (k = 8, 4), and
    // Mapprotection scrolls the map k a pass the other way, so the own player stays where it is on the screen.
    struct Direction {
        const char* name;
        int sign[2];
    };
    const Direction directions[] = {{"down", {-1, +1}}, {"left", {-1, -1}}, {"up", {+1, -1}}, {"right", {+1, +1}}};
    const int pixels_a_pass[2] = {8, 4};
    // The program clock and the 12 ms ticks are whole milliseconds: alpha is a whole ms of the 120 between passes.
    for (int ms = 0; ms <= 120; ++ms) {
        const double alpha = ms / 120.0;
        for (int axis = 0; axis < 2; ++axis) {
            const int k = pixels_a_pass[axis];
            const int moved = VerityStepBetween(0, k, alpha);
            for (const Direction& direction : directions) {
                const int sign = direction.sign[axis];
                for (int walk_frame = 0; walk_frame <= 3; ++walk_frame) {
                    CAPTURE(direction.name);
                    CAPTURE(axis);
                    CAPTURE(ms);
                    CAPTURE(walk_frame);
                    const int walk = VerityStepBetween(k * (walk_frame - 1), k * walk_frame, alpha);
                    const int scroll_from = 500 - sign * k * walk_frame;
                    const int scroll = VerityStepBetween(scroll_from, scroll_from - sign * k, alpha);
                    // The own player: still on the screen.
                    CHECK(scroll + sign * walk == 500 - sign * k);
                    // The map and the walker: the same distance at the same time, whichever way they go.
                    CHECK(scroll - scroll_from == -sign * moved);
                    CHECK(walk - k * (walk_frame - 1) == moved);
                }
            }
        }
    }
    // Over a pass the move goes 0 to k in quarters (the step's least move, 2 px across and 1 down), never back, and
    // meets the next pass's value.
    for (int k : pixels_a_pass) {
        int last = 0;
        for (int ms = 0; ms <= 120; ++ms) {
            const int now = VerityStepBetween(0, k, ms / 120.0);
            CHECK(now >= last);
            CHECK(now - last <= k / 4);
            CHECK(now % (k / 4) == 0);
            CHECK(VerityStepBetween(0, -k, ms / 120.0) == -now);
            last = now;
        }
        CHECK(last == k);
    }
}

TEST_CASE("A014: Modern keeps the map and every walker on the step's slant: across twice down on every frame")
{
    // A step moves the view 32 px across and 16 down (8 and 4 a pass), and the walkers' offsets the same, so a straight
    // walk's every place has across exactly twice down. Rounded each by itself from alpha (1.3.1-dev), across ran a
    // pixel ahead of or behind twice down in half the frames, either way: walking straight, the map shook side to
    // side (the e2e trace's `sideways`). Every alpha a draw can stand for (-1 to 1, to the hundredth of a ms), the
    // scroll in all four directions, a walker's offset, and a draw before the latest pass that goes back along the
    // move.
    struct Direction {
        const char* name;
        int sign[2];
    };
    const Direction directions[] = {{"down", {-1, +1}}, {"left", {-1, -1}}, {"up", {+1, -1}}, {"right", {+1, +1}}};
    int walker_off = 0;
    int scroll_off = 0;
    int draws = 0;
    for (int step = -12000; step <= 12000; ++step) {
        const double alpha = step / 12000.0;
        for (int walk_frame = 0; walk_frame <= 3; ++walk_frame) {
            const int across = VerityWalkAt(8, walk_frame, true, alpha) - 8 * (walk_frame - 1);
            const int down = VerityWalkAt(4, walk_frame, true, alpha) - 4 * (walk_frame - 1);
            walker_off += across != 2 * down ? 1 : 0;
        }
        for (const Direction& direction : directions) {
            // MapController::Animate left the scroll 8 and 4 px on at each of the last three passes.
            const int from_x = 320;
            const int from_y = 200;
            VerityScrollPassed(from_x + 8 * direction.sign[0], from_y + 4 * direction.sign[1]);
            VerityScrollPassed(from_x, from_y);
            VerityScrollPassed(from_x - 8 * direction.sign[0], from_y - 4 * direction.sign[1]);
            const int x = VerityScrollAt(from_x - 8 * direction.sign[0], 0, alpha) - from_x;
            const int y = VerityScrollAt(from_y - 4 * direction.sign[1], 1, alpha) - from_y;
            scroll_off += direction.sign[0] * x != 2 * direction.sign[1] * y ? 1 : 0;
            ++draws;
        }
    }
    CHECK(draws == 4 * 24001);
    CHECK(walker_off == 0);
    CHECK(scroll_off == 0);
}

TEST_CASE("A014: Modern keeps the own player still across passes drawn without a frame")
{
    // A three-step walk (12 passes) with MapController::Animate recording the scroll at every pass and the page
    // drawing every 16 ms but for one gap of 125 to 250 ms, which also starts before the walk (the walk starts in it).
    // The walker, as Gfx_sprites draws it: k + k * walk_frame interpolated, on top of 4k for each step done; standing
    // after the walk (walk_frame 0, not walking). The scroll moves k a pass the other way while the walk lasts.
    constexpr int kPassMs = 120;
    constexpr int kWalkStartMs = 600;
    constexpr int kWalkPasses = 12;
    struct Direction {
        const char* name;
        int sign[2];
    };
    const Direction directions[] = {{"down", {-1, +1}}, {"left", {-1, -1}}, {"up", {+1, -1}}, {"right", {+1, +1}}};
    const int pixels_a_pass[2] = {8, 4};
    const auto scroll_after = [&](int pass, int axis, int sign) {
        const int moved = std::min(std::max(pass + 1, 0), kWalkPasses);
        return -sign * pixels_a_pass[axis] * moved;
    };
    for (const Direction& direction : directions) {
        for (int gap_ms = 125; gap_ms <= 250; gap_ms += 25) {
            for (int gap_start = kWalkStartMs - 100; gap_start <= kWalkStartMs + 1300; gap_start += 70) {
                CAPTURE(direction.name);
                CAPTURE(gap_ms);
                CAPTURE(gap_start);
                // Standing before the walk: two passes leave the same offsets.
                for (int pass = -2; pass < 0; ++pass)
                    VerityScrollPassed(scroll_after(pass, 0, direction.sign[0]),
                                       scroll_after(pass, 1, direction.sign[1]));
                int passed = -1; // the latest pass Animate ran
                for (int ms = kWalkStartMs; ms <= kWalkStartMs + (kWalkPasses + 3) * kPassMs; ++ms) {
                    const int pass = (ms - kWalkStartMs) / kPassMs;
                    while (passed < pass) {
                        ++passed;
                        VerityScrollPassed(scroll_after(passed, 0, direction.sign[0]),
                                           scroll_after(passed, 1, direction.sign[1]));
                    }
                    const bool drawn = ms % 16 == 0 && (ms < gap_start || ms >= gap_start + gap_ms);
                    if (!drawn)
                        continue;
                    CAPTURE(ms);
                    const double alpha = static_cast<double>((ms - kWalkStartMs) % kPassMs) / kPassMs;
                    for (int axis = 0; axis < 2; ++axis) {
                        const int k = pixels_a_pass[axis];
                        const int sign = direction.sign[axis];
                        int walker = k * kWalkPasses;
                        if (pass < kWalkPasses) {
                            const int walk_frame = pass % 4;
                            walker =
                                4 * k * (pass / 4) + k + VerityStepBetween(k * (walk_frame - 1), k * walk_frame, alpha);
                        }
                        const int scroll = VerityScrollAt(scroll_after(pass, axis, sign), axis, alpha);
                        CHECK(sign * walker + scroll == 0);
                    }
                }
            }
        }
    }
}

TEST_CASE("A014: an in-between move is a whole number of quarters of the pass, so a move and its mirror go alike")
{
    // 4 px at 15 ms of a pass (alpha 0.125) is half a pixel: rounding the position half up drew the walker 1 px down
    // and the map 0 px up for that frame. alpha goes to the nearest quarter first, the same for every move, and the
    // move is scaled by it: the walker and the map move the same whole quarter, either way.
    CHECK(VerityStepBetween(0, 4, 0.125) == 1);
    CHECK(VerityStepBetween(0, -4, 0.125) == -1);
    CHECK(VerityStepBetween(500, 496, 0.125) == 499);
    CHECK(VerityStepBetween(-12, -8, 0.125) == -11);
    CHECK(VerityStepBetween(0, 4, 0.375) == 2);
    CHECK(VerityStepBetween(0, -4, 0.375) == -2);
    // Across moves with down: 2 px at a time, never 1 (1.3.1-dev drew 1 px across here and 0 down).
    CHECK(VerityStepBetween(0, 8, 0.0625) == 0);
    CHECK(VerityStepBetween(0, -8, 0.0625) == 0);
    CHECK(VerityStepBetween(0, 8, 0.125) == 2);
    CHECK(VerityStepBetween(0, -8, 0.125) == -2);
    CHECK(VerityStepBetween(0, 8, 0.2) == 2);
    CHECK(VerityStepBetween(0, 8, 0.4) == 4);
    // Below a half quarter: the pass's own value; the ends: the two passes' values.
    CHECK(VerityStepBetween(0, 4, 0.12) == 0);
    CHECK(VerityStepBetween(0, -4, 0.12) == 0);
    CHECK(VerityStepBetween(30, 22, 0.0) == 30);
    CHECK(VerityStepBetween(30, 22, 1.0) == 22);
    // Before the latest pass (alpha below 0), the quarters go on back along the move: a time drawn either side of a
    // pass lands on the same place (15 ms after the pass before: a quarter on from it, from either pass).
    CHECK(VerityStepBetween(8, 16, 0.125 - 1.0) == VerityStepBetween(0, 8, 0.125));
    CHECK(VerityStepBetween(4, 8, 0.375 - 1.0) == VerityStepBetween(0, 4, 0.375));
    CHECK(VerityStepBetween(-8, -16, -0.875) == -2);
}

TEST_CASE("A014: the scroll is drawn between the last two passes' offsets only while it moves one step")
{
    // MapController::Animate left x 100 then 92 (8 px left a pass) and y 50 then 54.
    VerityScrollPassed(100, 50);
    VerityScrollPassed(92, 54);
    CHECK(VerityScrollAt(92, 0, 0.0) == 100);
    CHECK(VerityScrollAt(92, 0, 0.5) == 96);
    CHECK(VerityScrollAt(92, 0, 1.0) == 92);
    CHECK(VerityScrollAt(54, 1, 0.25) == 51);
    // The logic has moved the offset since the last pass (a new step began): drawn as the logic has it.
    CHECK(VerityScrollAt(84, 0, 0.5) == 84);
    // Not moving on an axis: as is.
    VerityScrollPassed(92, 54);
    CHECK(VerityScrollAt(54, 1, 0.5) == 54);
    CHECK(VerityScrollAt(92, 0, 0.5) == 92);
    // The largest step a pass makes (16 px) is still drawn between; anything further is a jump (a warp, a new map),
    // drawn at once.
    VerityScrollPassed(0, 0);
    VerityScrollPassed(16, -16);
    CHECK(VerityScrollAt(16, 0, 0.5) == 8);
    CHECK(VerityScrollAt(-16, 1, 0.5) == -8);
    VerityScrollPassed(33, 400);
    CHECK(VerityScrollAt(33, 0, 0.5) == 33);
    CHECK(VerityScrollAt(400, 1, 0.5) == 400);
    // Outside a draw, and in Classic, the game reads its own offset.
    CHECK(VerityDrawnScroll(33, 0) == 33);
}

namespace {

// One step of 0.3.29K's MapController::Animate onto the tile (cx, cy): the scroll offsets and shifts the four passes
// of the step leave (step 1 to 4), and the pass before it, at rest on the tile the step left. `sign` is the
// direction's sign of each axis in Animate's expressions: left (-, -), up (+, -), right (+, +), down (-, +).
struct ScrollStep {
    const char* name;
    int sign[2];
    int dx;
    int dy;
};
const ScrollStep kScrollSteps[] = {
    {"left", {-1, -1}, -1, 0}, {"up", {+1, -1}, 0, -1}, {"right", {+1, +1}, +1, 0}, {"down", {-1, +1}, 0, +1}};

int RestOffset(int cx, int cy, int axis)
{
    return axis == 0 ? 0 - 32 * cx + 32 * cy : 0 - 16 * cx - 16 * cy;
}

// Animate's offset at `step` (1-4) of a step onto (cx, cy); step 0 is the pass before it, at rest on the tile before.
int StepOffset(const ScrollStep& way, int cx, int cy, int axis, int step)
{
    const int tile = axis == 0 ? 32 : 16;
    const int k = axis == 0 ? 8 : 4;
    return RestOffset(cx, cy, axis) + way.sign[axis] * (tile - k * step);
}

} // namespace

namespace {

// A walk's view over 60 Hz display refreshes, drawn as the browser's loop draws 0.3.29K (platform/src/legacy/Forms.cpp,
// SdlHost.cpp WaitForWake): the program wakes 2 ms after each refresh, and draws only when its window timer (Timer1,
// 10 ms: 11 clock periods of 1000/1024 ms) is due; when it was not, it wakes again when the timer is due, before the
// next refresh; and input (a held key's repeat) or a socket message wakes it `late_ms` into one refresh of
// `wake_every`, where the timer fires again if due. The game's own frame (animation_tick_due) draws at the first timer
// after each pass. A refresh shows the frame presented last. The scroll moves 8 px a 120 ms pass, its ticks run up to
// each draw, and the program clock is whole ms (NowMs). `fixed` draws as 1.3.1 item 16 does: each draw stands for its
// refresh (VerityFrameMs), and an extra frame is not drawn while one of this refresh waits for the screen
// (VerityDrawExtra); otherwise each draw stands for its own time, as before. Returns the worst distance (px) of a
// refresh's step from the 1.1 px its 16.7 ms ask, the refreshes that showed a place already shown for the walk's least
// move (30 ms: 2 px across, VerityStepBetween) or longer, and those that showed a step back.
struct Pacing {
    double worst_px = 0;
    int stalls = 0;
    int back = 0;
};

Pacing PaceWalk(int pattern, double late_ms, bool fixed, int wake_every = 3)
{
    constexpr double kRefreshMs = 1000.0 / 60;
    constexpr double kPassMs = 120;
    const double timer_ms = 11 * 1000.0 / 1024;
    // The game tree's tick: alpha one tick after a pass is tick / 120.
    const double tick_ms = kPassMs * VerityAlphaAt(1000, 1000, 1);
    double timer_due = 1000 + pattern * 3.3;
    double last_frame = 0;
    int game_frame_for = -2; // the pass whose game frame was drawn
    bool have_presented = false;
    bool have_shown = false;
    int presented = 0;
    int shown = 0;
    Pacing pacing;
    // A wake at `when` in the refresh that began at `refresh`; returns whether a frame now waits for the screen.
    const auto wake = [&](double when, double refresh, bool pending) {
        if (timer_due > when)
            return pending;
        timer_due += timer_ms * std::floor((when - timer_due) / timer_ms + 1);
        const double now = std::floor(when);
        const int game_pass = static_cast<int>(std::floor((now - tick_ms) / kPassMs));
        const bool game_frame = game_pass != game_frame_for;
        if (fixed && pending && !game_frame)
            return pending;
        if (game_frame)
            game_frame_for = game_pass;
        const double frame = fixed ? VerityFrameMs(now, when - refresh, last_frame) : now;
        last_frame = frame;
        const double last_tick = std::floor(now / tick_ms) * tick_ms;
        const double pass = std::floor(now / kPassMs) * kPassMs;
        const int since_pass = static_cast<int>(std::lround((last_tick - pass) / tick_ms));
        const int passes = static_cast<int>(std::lround(pass / kPassMs));
        presented = VerityStepBetween(-8 * (passes - 1), -8 * passes, VerityAlphaAt(frame, last_tick, since_pass));
        have_presented = true;
        return true;
    };
    double shown_for_ms = 0; // how long the place shown has been on the screen
    for (int refresh = 0; refresh < 120; ++refresh) {
        const double at = 1000.25 + refresh * kRefreshMs;
        if (have_presented) {
            if (have_shown && refresh > 1) {
                const double ideal = -8 * kRefreshMs / kPassMs;
                pacing.worst_px = std::max(pacing.worst_px, std::abs((presented - shown) - ideal));
                shown_for_ms = presented == shown ? shown_for_ms + kRefreshMs : 0;
                pacing.stalls += shown_for_ms > kPassMs / 4 ? 1 : 0;
                pacing.back += presented > shown ? 1 : 0;
            }
            shown = presented;
            have_shown = true;
        }
        bool pending = wake(at + 2, at, false);
        if (!pending && timer_due < at + kRefreshMs)
            pending = wake(timer_due, at, pending);
        if ((refresh + pattern) % wake_every == 0)
            pending = wake(at + late_ms, at, pending);
    }
    return pacing;
}

} // namespace

TEST_CASE("A014: Modern draws each frame at the page's latest display refresh, however late in it the draw comes")
{
    // Every refresh shows the walk 1.1 px on (8 px a 120 ms pass), give or take the walk's least move (2 px across
    // every 30 ms, VerityStepBetween): no place held past a least move, none back. Before 1.3.1 item 16 each frame
    // stood for the time of its own draw: a draw that input woke late in a refresh used the window timer, the next
    // refresh's wake found it not yet due, and the frame drawn when it was stood for a time well into that refresh: one
    // refresh showed two steps' worth, the next one none.
    int stalls_before = 0;
    for (int pattern = 0; pattern < 3; ++pattern) {
        for (double late_ms = 3; late_ms <= 16; late_ms += 0.7) {
            CAPTURE(pattern);
            CAPTURE(late_ms);
            const Pacing after = PaceWalk(pattern, late_ms, true);
            CHECK(after.worst_px < 2.0);
            CHECK(after.stalls == 0);
            CHECK(after.back == 0);
            stalls_before += PaceWalk(pattern, late_ms, false).stalls;
        }
    }
    CHECK(stalls_before > 30);
    // Without input the loop already drew once a refresh, at the same place in it; still even.
    const Pacing quiet = PaceWalk(0, 0, true, 1000000);
    CHECK(quiet.worst_px < 2.0);
    CHECK(quiet.stalls == 0);
}

TEST_CASE("A014: Modern's frame time never steps back, and a missing or old refresh is the draw's own time")
{
    CHECK(VerityFrameMs(1010, 8, 0) == 1002);
    CHECK(VerityFrameMs(1020, 18, 1002) == 1002);  // a later draw in the same refresh: the same time
    CHECK(VerityFrameMs(1001, 0, 1002) == 1002);   // never back
    CHECK(VerityFrameMs(1500, -1, 1002) == 1500);  // no refresh shown
    CHECK(VerityFrameMs(1500, 250, 1002) == 1500); // a hidden page's last refresh
    // alpha: real time since the latest pass, whatever count of ticks has run; up to 1, and below 0 (to -1) for a time
    // before the latest pass.
    const double tick_ms = 120 * VerityAlphaAt(1000, 1000, 1);
    CHECK((tick_ms == doctest::Approx(6.0) || tick_ms == doctest::Approx(12.0)));
    CHECK(VerityAlphaAt(1060, 1060, 0) == doctest::Approx(0.0));
    CHECK(VerityAlphaAt(1000, 1060, 0) == doctest::Approx(-0.5));
    CHECK(VerityAlphaAt(800, 1060, 0) == doctest::Approx(-1.0));
    CHECK(VerityAlphaAt(1090, 1060, 0) == doctest::Approx(0.25));
    CHECK(VerityAlphaAt(1090, 1060 + tick_ms, 1) == doctest::Approx(0.25));
    CHECK(VerityAlphaAt(1500, 1060, 0) == doctest::Approx(1.0));
}

TEST_CASE("A014: on a coarse clock, Modern's refreshes keep their even cadence, at 30, 60, 120 and 144 Hz")
{
    // Firefox with privacy.resistFingerprinting clamps performance.now() and the animation frames' times to steps of
    // 16.67 ms (a larger reduceTimerPrecision: 100 ms). Taken as they come, the refreshes' times stood still and then
    // jumped a step: frames 0 ms apart and then 33 ms, the walk 0 px a frame and then 2. VerityRefreshCadence gives
    // each refresh its place on the even cadence, one step back.
    const double hz_list[] = {30, 60, 120, 144};
    const double step_list[] = {1000.0 / 60, 100};
    for (const double hz : hz_list) {
        for (const double step : step_list) {
            CAPTURE(hz);
            CAPTURE(step);
            const double refresh = 1000 / hz;
            VerityRefreshCadence cadence;
            double last = 0;
            int raw_stood = 0;
            double raw_last = -1;
            for (int n = 0; n < 600; ++n) {
                const double truth = 5003.7 + n * refresh;
                const double clamped = std::floor(truth / step) * step;
                if (n > 0 && clamped == raw_last)
                    ++raw_stood;
                raw_last = clamped;
                const double at = cadence.At(n, clamped, step);
                CAPTURE(n);
                if (n >= 2 * static_cast<int>(VerityRefreshCadence::kSamples)) {
                    // Even: each refresh a refresh after the one before, to half a ms (0.03 px of the walk); on
                    // a 100 ms clamp, the line refitted as refreshes come and go, to 2.5 ms (0.17 px).
                    CHECK(std::abs(at - last - refresh) < (step > 20 ? 2.5 : 0.5));
                    // Behind its true time by at least half the clamp, so the program clock (clamped alike) has
                    // reached it, and by no more than two steps.
                    CHECK(at <= truth - step / 2);
                    CHECK(at >= truth - 2 * step);
                }
                last = at;
            }
            // Taken as they come, the times stood still for some refreshes when a refresh is shorter than the step.
            if (refresh < step)
                CHECK(raw_stood > 0);
        }
    }
    // A fine clock: each refresh's own time.
    VerityRefreshCadence fine;
    CHECK(fine.At(1, 1016.7, 0.005) == 1016.7);
    CHECK(fine.At(2, 1033.2, 0) == 1033.2);
    // A hidden page (2 s without a refresh): the cadence starts again, from that refresh one step back.
    VerityRefreshCadence hidden;
    const double step = 1000.0 / 60;
    for (int n = 0; n < 200; ++n)
        hidden.At(n, std::floor((3000 + n * step) / step) * step, step);
    const double back = std::floor((3000 + 200 * step + 2000) / step) * step;
    CHECK(hidden.At(200, back, step) == doctest::Approx(back - step));
}

TEST_CASE("A014: on a coarse clock, callbacks that miss refreshes neither restart nor shake Modern's cadence")
{
    // A busy page (Firefox's refresh driver late, a long task) runs one animation frame for two refreshes now and then:
    // the count of frames falls behind the clamped time. Restarting the cadence whenever that time ran more than a step
    // and a refresh off it set the draws back up to a step at once (in the e2e trace of Firefox with
    // resistFingerprinting, the walk 3 px back in a frame). The cadence keeps even over the frames counted, missed
    // refreshes and all: each frame the same time after the one before.
    struct Case {
        double hz;
        double step;
    };
    const Case cases[] = {{30, 1000.0 / 60}, {60, 1000.0 / 60}, {144, 1000.0 / 60}, {60, 100}, {144, 100}};
    for (const Case& c : cases) {
        CAPTURE(c.hz);
        CAPTURE(c.step);
        const double refresh = 1000 / c.hz;
        VerityRefreshCadence cadence;
        unsigned seed = 12345;
        const auto chance = [&seed]() {
            seed = seed * 1103515245u + 12345u;
            return static_cast<double>((seed >> 16) & 0x7fff) / 32768.0;
        };
        long long shown = 0; // the refresh each frame really is
        std::vector<double> apart;
        double last = 0;
        for (int frame = 0; frame < 1500; ++frame) {
            if (chance() < 0.15)
                shown += 1;
            if (chance() < 0.03)
                shown += 2;
            const double truth = 5003.7 + static_cast<double>(shown) * refresh;
            const double at = cadence.At(frame, std::floor(truth / c.step) * c.step, c.step);
            if (frame >= 300)
                apart.push_back(at - last);
            last = at;
            shown += 1;
        }
        double mean = 0;
        for (const double a : apart)
            mean += a;
        mean /= static_cast<double>(apart.size());
        // Off the even step by a third of a refresh or more (4 ms on the 100 ms clamp, where the refitted line moves
        // by that much: 0.27 px of the walk), at most one frame in a hundred: the few where a long run of misses has
        // the cadence refitted to the latest refreshes. Restarting, it was one in thirteen to one in twenty-three.
        const double even = std::max(refresh / 3, 4.0);
        std::size_t off_step = 0;
        for (const double a : apart) {
            if (std::abs(a - mean) >= even)
                ++off_step;
        }
        CHECK(off_step <= apart.size() / 100);
    }
}

TEST_CASE("A014: Modern draws a frame that stands for a time before the latest pass on the walk's way to that pass")
{
    // A draw late in its refresh (the page busy for up to 100 ms) stands for the refresh's start, while the logic has
    // run its ticks up to the draw, past the next pass. A three-step walk (12 passes from 0 ms), every frame time t and
    // every lag of the logic behind the draw: the scroll and the walker drawn from the logic's latest pass with alpha
    // below 0 are where a draw at t without the lag puts them, to the pixel; the own player stays still; and the view
    // never goes back. Held at the pass (1.3.1-dev), a frame 60 ms late showed the view 4 px ahead and the next frame
    // in the same place: a jerk and a stop (BACKLOG 1.3.1 item 16, the e2e trace's game frames).
    constexpr int kPassMs = 120;
    constexpr int kWalkPasses = 12;
    struct Direction {
        const char* name;
        int sign[2];
    };
    const Direction directions[] = {{"down", {-1, +1}}, {"left", {-1, -1}}, {"up", {+1, -1}}, {"right", {+1, +1}}};
    const int pixels_a_pass[2] = {8, 4};
    // MapController::Animate's scroll after pass p, and Gfx_sprites' walker after it at alpha: k + k * walk_frame
    // interpolated on top of 4k for each step done, standing (k * passes) after the walk, at its start before it.
    const auto scroll_after = [&](int pass, int axis, int sign) {
        return -sign * pixels_a_pass[axis] * std::min(std::max(pass + 1, 0), kWalkPasses);
    };
    const auto walker_at = [&](int pass, int axis, double alpha) {
        const int k = pixels_a_pass[axis];
        if (pass < 0)
            return 0;
        if (pass >= kWalkPasses)
            return k * kWalkPasses;
        return 4 * k * (pass / 4) + k + VerityWalkAt(k, pass % 4, pass >= 4, alpha);
    };
    const auto drawn = [&](int t, int lag, int axis, int sign, int* walker) {
        const int pass = static_cast<int>(std::floor(static_cast<double>(t + lag) / kPassMs));
        const double alpha = VerityAlphaAt(t, pass * kPassMs, 0);
        VerityScrollPassed(scroll_after(pass - 2, 0, sign), scroll_after(pass - 2, 1, sign));
        VerityScrollPassed(scroll_after(pass - 1, 0, sign), scroll_after(pass - 1, 1, sign));
        VerityScrollPassed(scroll_after(pass, 0, sign), scroll_after(pass, 1, sign));
        *walker = walker_at(pass, axis, alpha);
        return VerityScrollAt(scroll_after(pass, axis, sign), axis, alpha);
    };
    for (const Direction& direction : directions) {
        for (int axis = 0; axis < 2; ++axis) {
            const int sign = direction.sign[axis];
            for (int lag = 0; lag <= 100; lag += 5) {
                int last = 0;
                for (int t = -2 * kPassMs; t <= (kWalkPasses + 2) * kPassMs; ++t) {
                    CAPTURE(direction.name);
                    CAPTURE(axis);
                    CAPTURE(lag);
                    CAPTURE(t);
                    int walker = 0;
                    const int scroll = drawn(t, lag, axis, sign, &walker);
                    int walker_on_time = 0;
                    const int on_time = drawn(t, 0, axis, sign, &walker_on_time);
                    CHECK(sign * walker + scroll == 0);
                    // The logic ended the walk before t: it stands already (the walkers are drawn at rest, untouched).
                    if (t + lag < kWalkPasses * kPassMs)
                        CHECK(std::abs(scroll - on_time) <= 1);
                    if (t > -2 * kPassMs)
                        CHECK(sign * (scroll - last) <= 0);
                    last = scroll;
                }
            }
        }
    }
}

namespace {

// A map drawn at a share of the view's scroll (0.3.29K's full-map overlay, 14 px a tile across, or its radar, 4), over
// two chained steps of one way and every millisecond of their passes: where it draws a fixed map tile, through
// `place(cx, cy, view_x, view_y, axis)` (the centre or player tile, and the view's drawn scroll). Checks that it keeps
// to its share of the view's movement to the pixel, never goes back, moves at most a least move (2 px across, 1 down)
// a millisecond, moves its share every pass to within a least move, keeps exactly to its slant (across twice down from
// where it started, every millisecond: never across alone or down alone), and ends on its place two tiles on.
template <typename Place> void CheckSlantShare(const ScrollStep& way, int across, Place place)
{
    const double share = across / 32.0;
    int cx = 20;
    int cy = 30;
    VerityScrollPassed(RestOffset(cx, cy, 0), RestOffset(cx, cy, 1));
    VerityScrollPassed(RestOffset(cx, cy, 0), RestOffset(cx, cy, 1));
    const int start_view[2] = {RestOffset(cx, cy, 0), RestOffset(cx, cy, 1)};
    const int start[2] = {place(cx, cy, start_view[0], start_view[1], 0),
                          place(cx, cy, start_view[0], start_view[1], 1)};
    int last[2] = {start[0], start[1]};
    int off_slant = 0;
    for (int tile = 0; tile < 2; ++tile) {
        cx += way.dx;
        cy += way.dy;
        for (int step = 1; step <= 4; ++step) {
            VerityScrollPassed(StepOffset(way, cx, cy, 0, step), StepOffset(way, cx, cy, 1, step));
            int pass_start[2] = {0, 0};
            for (int ms = 0; ms <= 120; ++ms) {
                CAPTURE(tile);
                CAPTURE(step);
                CAPTURE(ms);
                const int view_x = VerityScrollAt(StepOffset(way, cx, cy, 0, step), 0, ms / 120.0);
                const int view_y = VerityScrollAt(StepOffset(way, cx, cy, 1, step), 1, ms / 120.0);
                const int view[2] = {view_x, view_y};
                int now[2] = {0, 0};
                for (int axis = 0; axis < 2; ++axis) {
                    CAPTURE(axis);
                    now[axis] = place(cx, cy, view_x, view_y, axis);
                    const int sign = way.sign[axis];
                    // Its share of the view's movement since the walk began, to the pixel.
                    CHECK(std::abs((now[axis] - start[axis]) - share * (view[axis] - start_view[axis])) <= 1.0);
                    CHECK(sign * (last[axis] - now[axis]) >= 0);
                    CHECK(sign * (last[axis] - now[axis]) <= (axis == 0 ? 2 : 1));
                    if (ms == 0)
                        pass_start[axis] = now[axis];
                }
                if (std::abs(now[0] - start[0]) != 2 * std::abs(now[1] - start[1]))
                    ++off_slant;
                last[0] = now[0];
                last[1] = now[1];
            }
            // Every pass moves it its share of the view's 8 (4) px, to within a least move (2 px across, 1 down).
            for (int axis = 0; axis < 2; ++axis)
                CHECK(std::abs(std::abs(last[axis] - pass_start[axis]) - share * (axis == 0 ? 8 : 4)) <=
                      (axis == 0 ? 2.0 : 1.0));
        }
    }
    CHECK(off_slant == 0);
    CHECK(std::abs(last[0] - start[0]) == 2 * across);
    CHECK(std::abs(last[1] - start[1]) == across);
}

} // namespace

TEST_CASE("A014: Modern moves 0.3.29K's full-map overlay with the view, evenly, in all four directions")
{
    // DrawFullMinimap draws the overlay's tiles 14 px across and 7 down from the next, against the view's 32 and 16,
    // off the centre tile's place by 2 * shift. Modern draws it at 7/16 of the view's drawn scroll every frame. The
    // original's shift moved it 2 px across (1 down) in a step's first pass and 4 (2) in the others; drawn between
    // those places (1.3.1-dev), its speed halved for the first 120 ms of every step (BACKLOG 1.3.1 item 16).
    for (const ScrollStep& way : kScrollSteps) {
        CAPTURE(way.name);
        CheckSlantShare(way, 14, [](int cx, int cy, int view_x, int view_y, int axis) {
            const int centre = axis == 0 ? -14 * cx + 14 * cy : -7 * cx - 7 * cy;
            return centre + VerityOverlayAt(0, view_x, view_y, cx, cy, axis);
        });
    }
    // Further from rest than a tile and a pass's move (a warp, a new map): the original's pixels. Within it (a draw
    // before the latest pass going back past a step's start, VerityAlphaAt): its share.
    CHECK(VerityOverlayAt(6, RestOffset(5, 5, 0) + 41, RestOffset(5, 5, 1), 5, 5, 0) == 6);
    CHECK(VerityOverlayAt(2, RestOffset(5, 5, 0), RestOffset(5, 5, 1) - 21, 5, 5, 1) == 2);
    CHECK(VerityOverlayAt(6, RestOffset(5, 5, 0) + 40, RestOffset(5, 5, 1) + 20, 5, 5, 0) == 18);
    CHECK(VerityOverlayAt(0, RestOffset(5, 5, 0) + 32, RestOffset(5, 5, 1) + 16, 5, 5, 0) == 14);
    CHECK(VerityOverlayAt(0, RestOffset(5, 5, 0) + 32, RestOffset(5, 5, 1) + 16, 5, 5, 1) == 7);
}

TEST_CASE("A014: Modern slides 0.3.29K's radar with the view, from the tile left to the tile reached")
{
    // DrawMinimap lays a tile at 4 px across and 2 down a tile from the player's own tile, which changes when a step
    // starts: Modern draws the radar's contents an eighth of the view's scroll from rest on that tile, so a tile stays
    // where it was at the step's start and glides to its new place by the step's end, as the view does. Across is
    // twice down: each rounded by itself (1.3.1-dev), the radar moved down alone between two moves across twice a step;
    // with down half of across rounded up in size, across alone between two moves together; either way off the walk's
    // slant (BACKLOG 1.3.1 item 16).
    for (const ScrollStep& way : kScrollSteps) {
        CAPTURE(way.name);
        // The map tile 0, 0: around the player at (px, py), at 4 * (0 - px) - 4 * (0 - py) across (and 2, 2 down).
        CheckSlantShare(way, 4, [](int px, int py, int view_x, int view_y, int axis) {
            const int around = axis == 0 ? -4 * px + 4 * py : -2 * px - 2 * py;
            return around + VerityRadarSlideAt(view_x, view_y, px, py, axis);
        });
    }
    // Further from rest than a tile and a pass's move (a warp, a new map): no slide.
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0) + 41, RestOffset(5, 5, 1), 5, 5, 0) == 0);
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0), RestOffset(5, 5, 1) - 21, 5, 5, 1) == 0);
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0) + 40, RestOffset(5, 5, 1) + 20, 5, 5, 0) == 6);
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0) + 32, RestOffset(5, 5, 1) + 16, 5, 5, 0) == 4);
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0) + 32, RestOffset(5, 5, 1) + 16, 5, 5, 1) == 2);
    // A step's slant: down rounded by itself, across twice that, so the two move together.
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0) + 24, RestOffset(5, 5, 1) + 12, 5, 5, 1) == 2);
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0) + 24, RestOffset(5, 5, 1) + 12, 5, 5, 0) == 4);
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0) + 20, RestOffset(5, 5, 1) + 10, 5, 5, 1) == 1);
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0) + 20, RestOffset(5, 5, 1) + 10, 5, 5, 0) == 2);
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0) - 8, RestOffset(5, 5, 1) + 4, 5, 5, 1) == 1);
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0) - 8, RestOffset(5, 5, 1) + 4, 5, 5, 0) == -2);
    CHECK(VerityRadarSlideAt(RestOffset(5, 5, 0) - 4, RestOffset(5, 5, 1) + 2, 5, 5, 0) == 0);
}

TEST_CASE("A014: Modern keeps the own player's marks on 0.3.29K's overlay still, and glides other walkers' marks")
{
    // DrawFullMinimap marks a walker on the tile it is walking to from the step's start, as the view draws its sprite
    // there with the walk offset taking it back to the tile it left. Without that offset the own player's mark jumped
    // 14 px across and 7 down at every step's start and slid back to the screen's middle with the overlay, a jerk four
    // times a second while walking. Modern adds the walk offset's 7/16 (VerityMinimapWalkAt), the mirror of the
    // overlay's share of the view's scroll: the own mark stays put, to the pixel, every frame, in all four directions.
    // Another walker's mark glides from tile to tile with its sprite.
    for (const ScrollStep& way : kScrollSteps) {
        CAPTURE(way.name);
        int cx = 20;
        int cy = 30;
        VerityScrollPassed(RestOffset(cx, cy, 0), RestOffset(cx, cy, 1));
        VerityScrollPassed(RestOffset(cx, cy, 0), RestOffset(cx, cy, 1));
        for (int tile = 0; tile < 2; ++tile) {
            cx += way.dx;
            cy += way.dy;
            for (int step = 1; step <= 4; ++step) {
                VerityScrollPassed(StepOffset(way, cx, cy, 0, step), StepOffset(way, cx, cy, 1, step));
                const int walk_frame = step - 1; // Player::Animate: -1 when the step starts, then 0 in the same pass
                for (int ms = 0; ms <= 120; ++ms) {
                    CAPTURE(tile);
                    CAPTURE(step);
                    CAPTURE(ms);
                    const double alpha = ms / 120.0;
                    const int view_x = VerityScrollAt(StepOffset(way, cx, cy, 0, step), 0, alpha);
                    const int view_y = VerityScrollAt(StepOffset(way, cx, cy, 1, step), 1, alpha);
                    // The walk offset (Player::GetAnimatedPosition): back toward the tile left, k * walk_frame drawn.
                    const int walk_x = -way.sign[0] * (32 - 8 - VerityWalkAt(8, walk_frame, false, alpha));
                    const int walk_y = -way.sign[1] * (16 - 4 - VerityWalkAt(4, walk_frame, false, alpha));
                    for (int axis = 0; axis < 2; ++axis) {
                        CAPTURE(axis);
                        // The own mark: on its tile, the centre (cx, cy), with the overlay's and the walk's shares.
                        CHECK(VerityOverlayAt(0, view_x, view_y, cx, cy, axis) +
                                  VerityMinimapWalkAt(walk_x, walk_y, 14, axis) ==
                              0);
                        // On the radar, the same at an eighth.
                        CHECK(VerityRadarSlideAt(view_x, view_y, cx, cy, axis) +
                                  VerityMinimapWalkAt(walk_x, walk_y, 4, axis) ==
                              0);
                    }
                }
            }
        }
    }
}
