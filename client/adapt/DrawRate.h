// The drawing rate: Classic (the original's, a new game picture on every tenth 12 ms tick, about 8 a second) or
// Modern (the same game, drawn on every display refresh with the movement between two animation steps
// interpolated). Chosen on the page (Module.verityDrawRate, the gear menu in verity-settings.js); Classic by default.
// Both game trees use it: 0.0.28 draws from OnIdle (its 12 ms timer, a pass every 10 ticks), 0.3.29K from its window
// timer (Timer1Timer; its 6 ms timer, a pass every 20 ticks): 120 ms between two animation passes in both.
//
// The game's logic is untouched in both: walk_frame, the map's scroll step, every timer and packet advance only on
// the original ticks. Modern changes where things are drawn, never what the game does:
// - a walking player's or npc's position uses (walk_frame - 1 + alpha) for the original's walk_frame, where alpha is
//   how far the time is from the last animation pass to the next (0..1): the picture runs one step behind the logic,
//   along the original's own path, and meets it at every pass;
// - the map's scroll offset is drawn the same way (MapController::GetScrollOffsetX/Y while the game draws), from
//   the offsets MapController::Animate left at the last two animation passes (VerityScrollPassed), so a pass the
//   page drew no frame in (a busy phone or PC) leaves the scroll as far behind as the walkers;
// - the extra frames between two animation passes draw with their own random generator, and every flag the
//   drawing consumes is put back after them, so the game's own frames draw exactly as in Classic.
#pragma once

// Whether Modern is chosen and the game is drawing now (inside OnIdle, or a VerityDrawPass).
bool VerityInterpolating();
// alpha: the fraction of the 120 ms between two animation passes that has gone by.
double VerityStepAlpha();
// A position drawn at alpha of the way from one pass's value to the next's: `from` plus the move times alpha, rounded
// half away from zero. Only the move is rounded, and a move and its mirror round alike, so the map scrolling one way
// and the walker it follows moving the other cancel exactly and the walker stays still on the screen.
int VerityStepBetween(int from, int to, double alpha);

// The type of Player::walk_frame and Npc::walk_frame: an int to the game (assigned, incremented, compared, added to),
// except that `k * walk_frame` (the walk offsets) gives the interpolated offset while Modern draws.
class VerityWalkFrame {
public:
    VerityWalkFrame& operator=(int value)
    {
        // A step starts with walk_frame = -1 (then incremented in the same pass) and ends with walk_frame = 0.
        if (value == -1)
            walking_ = true;
        else if (value == 0)
            walking_ = false;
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
};

inline int operator*(int factor, const VerityWalkFrame& frame)
{
    return frame.Times(factor);
}

// MapController::Animate, at the end of every animation pass: the scroll offsets that pass left.
void VerityScrollPassed(int x, int y);
// MapController::GetScrollOffsetX/Y: the offset as drawn (axis 0 = x, 1 = y).
int VerityDrawnScroll(int offset, int axis);
// The offset drawn at alpha of the way from the second-to-last pass's offset to the last pass's (VerityScrollPassed);
// `offset` itself when the logic has moved it since the last pass, when it did not move, or when it jumped (a warp).
int VerityScrollAt(int offset, int axis, double alpha);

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
// OnIdle: whether this draw ages the graphics caches (Classic: always; Modern: the first draw after each animation
// pass, as many as Classic would at most), so caches age at the original's rate.
bool VerityAgeThisFrame();
