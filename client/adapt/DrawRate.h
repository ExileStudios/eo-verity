// The drawing rate: Classic (the original's, a new game picture on every tenth 12 ms tick, about 8 a second) or
// Modern (the same game, drawn on every display refresh with the movement between two animation steps
// interpolated). Chosen on the page (Module.verityDrawRate, the gear menu in verity-settings.js); Classic by default.
// Both game trees use it: 0.0.28 draws from OnIdle (its 12 ms timer, a pass every 10 ticks), 0.3.29K from its window
// timer (Timer1Timer; its 6 ms timer, a pass every 20 ticks): 120 ms between two animation passes in both.
//
// The game's logic is untouched in both: walk_frame, the map's scroll step, every timer and packet advance only on
// the original ticks. Modern changes where things are drawn, never what the game does:
// - a walking player's or npc's position uses (walk_frame - 1 + alpha) for the original's walk_frame, where alpha is
//   how far the time is from the last animation pass to the next (0..1), to the nearest quarter (VerityStepBetween):
//   the picture runs one step behind the logic, along the original's own straight path, and meets it at every pass;
// - the map's scroll offset is drawn the same way (MapController::GetScrollOffsetX/Y while the game draws), from
//   the offsets MapController::Animate left at the last two animation passes (VerityScrollPassed), so a pass the
//   page drew no frame in (a busy phone or PC) leaves the scroll as far behind as the walkers;
// - the extra frames between two animation passes draw with their own random generator, and every flag the
//   drawing consumes is put back after them, so the game's own frames draw exactly as in Classic.
#pragma once

#include <cstddef>
#include <vector>

// Whether Modern is chosen and the game is drawing now (inside OnIdle, or a VerityDrawPass).
bool VerityInterpolating();
// alpha: the fraction of the 120 ms between two animation passes that has gone by; Modern: below 0 (to -1) for a draw
// that stands for a time before the latest pass (VerityAlphaAt).
double VerityStepAlpha();
// Modern: the time (program clock, ms) a draw stands for. A frame drawn now reaches the screen at the page's next
// display refresh, whenever in this refresh it is drawn (right after the refresh, or later, when input or a socket
// message woke the program), so every draw stands for the start of the page's latest refresh (now - refresh_age_ms):
// the frames then reach the screen as far apart in the walk as in time, one refresh after the time they show. Without
// a refresh of the last oldest_ms (refresh_age_ms < 0: none, or a hidden page), now. Never before last_frame_ms.
double VerityFrameMs(double now_ms, double refresh_age_ms, double last_frame_ms, double oldest_ms = 100);
// Modern: the page's refreshes on its clock. A fine clock gives each refresh's time; one clamped to coarse steps
// (Firefox with privacy.resistFingerprinting: 16.67 ms; a larger privacy.resistFingerprinting.reduceTimerPrecision)
// gives the step's start, the same for refreshes in one step and a step's jump between them, and the program's own
// clock, read from the same one, moves and runs the game's ticks in those steps too: frames stood for times that stood
// still and then jumped (the walk 0 px a frame, then 2). On a coarse clock, a refresh stands for its place on the even
// cadence fitted to the latest kSamples refreshes (their count and clamped time), one step back.
class VerityRefreshCadence {
public:
    // The refresh numbered `count`, at at_ms (the page clock's reading, on the program clock), the clock's step
    // clock_step_ms (0: not known yet): the time it stands for. at_ms itself on a fine clock (a step under
    // kCoarseClockMs); on a coarse one, the fitted cadence's time for it, one step back (or at_ms one step back until
    // kLeastSpan refreshes are seen). A time far off the cadence (two steps and four refreshes: the page busy for a
    // while) refits it to the latest kLatestKept refreshes; one kLongestStopMs or more off (a hidden page, a long stop)
    // starts it again.
    double At(double count, double at_ms, double clock_step_ms);

    static constexpr double kCoarseClockMs = 8;
    static constexpr std::size_t kSamples = 120;
    static constexpr double kLeastSpan = 8;
    static constexpr double kFastestRefreshMs = 3;  // 333 Hz
    static constexpr double kSlowestRefreshMs = 70; // 14 Hz
    static constexpr double kLongestStopMs = 1000;
    static constexpr std::size_t kLatestKept = 16;

private:
    struct Seen {
        double count;
        double at_ms;
    };
    std::vector<Seen> seen_;
};
// Modern's alpha for a draw standing for frame_ms: the time since the latest animation pass (the multimedia tick due at
// last_tick_ms is ticks_since_pass ticks after it) over the 120 ms between two passes, up to 1. Real time, not a count
// of ticks or frames: ticks behind the frame's time still give its alpha, up to the next pass. Below 0 (to -1) when the
// ticks have run past a pass the frame's time has not reached: a draw late in its refresh (the page busy) stands for
// the refresh's start, and the logic, run up to the draw, has already made the next pass. The walk is then drawn on
// its way to that pass (the walkers and the scroll go back along their latest move, VerityWalkFrame, VerityScrollAt);
// held at the pass, the frame showed the walk ahead of its time and the next frame the same place (a jerk and a stop).
double VerityAlphaAt(double frame_ms, double last_tick_ms, int ticks_since_pass);
// A position drawn at alpha of the way from one pass's value to the next's: `from` plus the move times alpha taken to
// the nearest quarter of the pass (alpha below 0: back beyond `from` along the same move). A pass moves 8 px across and
// 4 down, so a quarter is the step's least move on whole pixels, 2 across and 1 down: every layer drawn through this
// (the map's scroll, every walker) keeps across exactly twice down on every frame, on the step's straight slant, and
// moves together. Only the move is scaled, and a move and its mirror scale alike, so the map scrolling one way and the
// walker it follows moving the other cancel exactly and the walker stays still on the screen.
int VerityStepBetween(int from, int to, double alpha);

// The type of Player::walk_frame and Npc::walk_frame: an int to the game (assigned, incremented, compared, added to),
// except that `k * walk_frame` (the walk offsets) gives the interpolated offset while Modern draws.
class VerityWalkFrame {
public:
    VerityWalkFrame& operator=(int value)
    {
        // A step starts with walk_frame = -1 (then incremented in the same pass) and ends with walk_frame = 0. A step
        // that starts in the pass that would have ended the one before (still walking) goes straight on from it.
        if (value == -1) {
            continued_ = walking_;
            walking_ = true;
        } else if (value == 0) {
            walking_ = false;
        }
        value_ = value;
        return *this;
    }
    VerityWalkFrame& operator++()
    {
        ++value_;
        return *this;
    }
    VerityWalkFrame operator++(int)
    {
        VerityWalkFrame before = *this;
        ++value_;
        return before;
    }
    operator int() const { return value_; }
    int Times(int factor) const;

private:
    int value_ = 0;
    bool walking_ = false;
    bool continued_ = false; // this step began in the pass the one before ended in
};

inline int operator*(int factor, const VerityWalkFrame& frame)
{
    return frame.Times(factor);
}

// A walking walker's `factor * walk_frame` as Modern draws it at alpha (VerityWalkFrame::Times): from the offset of
// the pass before to this pass's. Alpha below 0 (a draw that stands for a time before the latest pass): back along the
// same move while the walker was already walking then (a step under way, or one that went straight on from the step
// before, `continued`); a step that started at the latest pass from standing is drawn at its start.
int VerityWalkAt(int factor, int walk_frame, bool continued, double alpha);

// MapController::Animate, at the end of every animation pass: the scroll offsets that pass left.
void VerityScrollPassed(int x, int y);
// MapController::GetScrollOffsetX/Y: the offset as drawn (axis 0 = x, 1 = y).
int VerityDrawnScroll(int offset, int axis);
// The offset drawn at alpha of the way from the second-to-last pass's offset to the last pass's (VerityScrollPassed);
// `offset` itself when the logic has moved it since the last pass, when it did not move, or when it jumped (a warp).
// Alpha below 0: back along that move when the scroll was already moving at the pass before (a walk going on, as its
// walkers do), otherwise the second-to-last pass's offset (a walk that started at the last pass).
int VerityScrollAt(int offset, int axis, double alpha);
// 0.3.29K's full-map overlay (InterfaceGraphics::DrawFullMinimap, Tab): the pixels it is drawn off its centre tile's
// place (axis 0 = x, 1 = y), for the original's `2 * map->GetScrollShiftX/Y()` (`pixels`). The original moves the
// overlay once a pass, and unevenly: a step's first pass moves it 2 px across and 1 down, the other three 4 and 2 (its
// shift is a quarter of the view's 32 and 16 a tile, the overlay's tile 14 and 7). Modern draws it at its share of the
// view's drawn scroll (VerityOverlayAt) instead, so it moves with the view, every frame and evenly. Classic, and
// outside a draw: `pixels`.
int VerityDrawnOverlay(int pixels, int axis);
// 7/16 of (the drawn scroll offset (drawn_x, drawn_y) - the offset at rest on the view's centre tile): the overlay's
// tiles are 14 px across and 7 down a tile against the view's 32 and 16. Down rounded half away from zero, across twice
// that, so the overlay keeps exactly to the step's slant; `pixels` when the offset is further from that rest than a
// tile and a pass's move (a warp, a new map).
int VerityOverlayAt(int pixels, int drawn_x, int drawn_y, int center_x, int center_y, int axis);
// 0.3.29K's corner radar (InterfaceGraphics::DrawMinimap): how far its contents are drawn from their places around
// the player's tile (self_x, self_y), in pixels (axis 0 = x, 1 = y). The original lays its tiles around the player's
// tile with no scroll term, so they jump a tile when a step starts; Modern slides them with the view instead
// (VerityRadarSlideAt). Classic, and outside a draw: 0.
int VerityRadarSlide(int self_x, int self_y, int axis);
// An eighth of (the drawn scroll offset (drawn_x, drawn_y) - the offset at rest on the player's tile): the radar's
// tiles are 4 px across and 2 down a tile against the view's 32 and 16. Down rounded half away from zero, across twice
// that (as VerityOverlayAt); 0 when further from that rest than a tile and a pass's move (a warp, a new map).
int VerityRadarSlideAt(int drawn_x, int drawn_y, int self_x, int self_y, int axis);
// 0.3.29K's two minimaps mark a walker (a player, the own one included, or an npc) on the tile it walks to from the
// step's start, where the view draws its sprite with the walk offset taking it back to the tile it left. Without that
// offset the own player's mark on the full-map overlay jumped a tile (14 px across, 7 down) at every step's start and
// slid back with the overlay, a jerk four times a second, and every other walker's mark on both minimaps jumped ahead
// of the gliding map. Modern draws a walker's mark this far off its tile (axis 0 = x, 1 = y): its share of the
// walker's drawn walk offset (VerityMinimapWalkAt; `across` 14 for the overlay, 4 for the radar). Classic, outside a
// draw, and a walker standing: 0.
int VerityMinimapWalk(bool walking, int walk_direction, const VerityWalkFrame& walk_frame, int across, int axis);
// `across`/32 of the walk offset (walk_x, walk_y), rounded as the overlay's and the radar's shares of the view are
// (down half away from zero, across twice that), so the own player's offset, the mirror of the view's scroll from rest,
// cancels the overlay's share to the pixel and its mark stays put.
int VerityMinimapWalkAt(int walk_x, int walk_y, int across, int axis);
template <class Walker> int VerityOverlayWalk(const Walker& walker, int axis)
{
    return VerityMinimapWalk(walker.walking, walker.walk_direction, walker.walk_frame, 14, axis);
}
template <class Walker> int VerityRadarWalk(const Walker& walker, int axis)
{
    return VerityMinimapWalk(walker.walking, walker.walk_direction, walker.walk_frame, 4, axis);
}

// 0.3.29K's draw (TMainForm::Timer1Timer's RenderMainLoop), which is no OnIdle: the hooks the 0.0.28 client's OnIdle
// runs inside, for as long as this object lives.
class VerityDrawPass {
public:
    VerityDrawPass();
    ~VerityDrawPass();
    VerityDrawPass(const VerityDrawPass&) = delete;
    VerityDrawPass& operator=(const VerityDrawPass&) = delete;
};

// OnIdle (0.3.29K: RenderMainLoop_Game): whether to draw the game now although no animation pass is due (Modern only;
// Classic: never). An extra frame draws with its own random generator and its redraw flags put back afterwards.
bool VerityDrawExtra();
// For the page's tests only (client/test_hooks/DrawTrace.cpp, which only test builds link): a function run at the end
// of every draw, while the hooks above still return what that draw used. Play builds set none.
struct VerityDrawProbeFrame {
    double now_ms = 0;          // the program clock the draw's alpha was taken at
    double alpha = 0;           // VerityStepAlpha
    double frame_ms = 0;        // Modern: the time the draw stood for (VerityFrameMs)
    double refresh_age_ms = -1; // Modern: how long ago the page's latest refresh began, as the draw read it
    bool modern = false;
    bool extra = false; // an extra frame (VerityDrawExtra), not the game's own
};
void VeritySetDrawProbe(void (*probe)(const VerityDrawProbeFrame& frame));

// OnIdle: whether this draw ages the graphics caches (Classic: always; Modern: the first draw after each animation
// pass, as many as Classic would at most), so caches age at the original's rate.
bool VerityAgeThisFrame();
