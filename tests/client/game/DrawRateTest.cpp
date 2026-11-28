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
    // Over a pass the move goes 0 to k, never back, and meets the next pass's value.
    for (int k : pixels_a_pass) {
        int last = 0;
        for (int ms = 0; ms <= 120; ++ms) {
            const int now = VerityStepBetween(0, k, ms / 120.0);
            CHECK(now >= last);
            CHECK(now - last <= 1);
            CHECK(VerityStepBetween(0, -k, ms / 120.0) == -now);
            last = now;
        }
        CHECK(last == k);
    }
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

TEST_CASE("A014: an in-between move is rounded half away from zero, so a move and its mirror round alike")
{
    // 4 px at 15 ms of a pass (alpha 0.125) is half a pixel: rounding the position half up drew the walker 1 px down
    // and the map 0 px up for that frame. Every half rounds away from zero, either way.
    CHECK(VerityStepBetween(0, 4, 0.125) == 1);
    CHECK(VerityStepBetween(0, -4, 0.125) == -1);
    CHECK(VerityStepBetween(500, 496, 0.125) == 499);
    CHECK(VerityStepBetween(-12, -8, 0.125) == -11);
    CHECK(VerityStepBetween(0, 4, 0.375) == 2);
    CHECK(VerityStepBetween(0, -4, 0.375) == -2);
    CHECK(VerityStepBetween(0, 8, 0.0625) == 1);
    CHECK(VerityStepBetween(0, -8, 0.0625) == -1);
    // Below a half: the pass's own value; the ends: the two passes' values.
    CHECK(VerityStepBetween(0, 4, 0.12) == 0);
    CHECK(VerityStepBetween(0, -4, 0.12) == 0);
    CHECK(VerityStepBetween(30, 22, 0.0) == 30);
    CHECK(VerityStepBetween(30, 22, 1.0) == 22);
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
