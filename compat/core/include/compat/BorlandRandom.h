// The C++Builder 5 RTL random number generator: rand(), _lrand(), random(n), srand(), randomize().
//
// From the BCB5 RTL (RAND.C): one seed per thread (-tWM), two 32-bit halves.
// - rand() steps the low half only, lo = lo * 0x015A4E35 + 1, and returns bits 16..30.
// - _lrand() steps the whole 64-bit seed with the multiplier 0x0000015A00004E35 (the assembly multiplies the halves
//   as 0x15A << 32 plus 0x4E35) plus 1, and returns the high half's low 31 bits.
// - random(n) is _lrand() % n, and 0 for n == 0.
// - srand(s) sets lo = s, hi = 0 and draws one rand(). randomize() is srand(time(NULL)).
// - A new thread starts at lo = 1, hi = 0; the main thread is primed at start-up with srand(1).
// SEMANTICS.md S-RAND.
//
// RandomState is one seed context. The global functions use the calling thread's context, which a program can
// switch with SetThreadState (for example a client that keeps two seed contexts on one thread).
#pragma once

#include <cstdint>

namespace compat::borland {

class RandomState {
public:
    RandomState() = default;
    RandomState(std::uint32_t lo, std::uint32_t hi) : lo_(lo), hi_(hi) {}

    int Rand();
    long Lrand();
    void Srand(unsigned seed);
    void Randomize();
    int Random(int num);

    // srand(1): the state the RTL's start-up code leaves on the main thread.
    void PrimeAsMainThread() { Srand(1U); }

    std::uint32_t lo() const { return lo_; }
    std::uint32_t hi() const { return hi_; }
    void set(std::uint32_t lo, std::uint32_t hi)
    {
        lo_ = lo;
        hi_ = hi;
    }

    friend bool operator==(const RandomState&, const RandomState&) = default;

private:
    std::uint32_t lo_ = 1U;
    std::uint32_t hi_ = 0U;
};

// The calling thread's current context: by default a thread-local RandomState starting at lo = 1, hi = 0.
RandomState& ThreadState();
// Makes `state` the calling thread's current context (nullptr restores the thread's own default).
void SetThreadState(RandomState* state);

inline int Rand()
{
    return ThreadState().Rand();
}
inline long Lrand()
{
    return ThreadState().Lrand();
}
inline void Srand(unsigned seed)
{
    ThreadState().Srand(seed);
}
inline void Randomize()
{
    ThreadState().Randomize();
}
inline int Random(int num)
{
    return ThreadState().Random(num);
}

} // namespace compat::borland

// The global names the legacy code calls. glibc declares `long random(void)`; this overload takes an int. The
// standard rand()/srand() keep their C library meaning; legacy units get the Borland ones through <vcl.h>'s
// macros (see vcl/borland_rand.h).
inline int random(int num)
{
    return compat::borland::Random(num);
}
inline void randomize()
{
    compat::borland::Randomize();
}
