// The test fixtures' numbers: a fixed, fully specified generator, so a fixture made from a seed is the same bytes on
// every compiler and standard library, and the recorded fixtures and goldens stay valid. (The standard distributions
// cannot do this: std::uniform_int_distribution draws differently under MSVC, libstdc++ and libc++.)
//
// - Engine: MT19937 (Matsumoto and Nishimura), 32-bit output.
// - Seeding: the seed's 32-bit words, lowest first (at least one), through MT19937's init_by_array.
// - A whole number below n: with k the bit length of n (1000 has 10), take the top k bits of one output
//   (output >> (32 - k)), and draw again while the value is n or more (rejection: every value equally likely).
// - A whole number in [low, high): low plus a number below high - low.
//
// The fixtures were first made with this exact definition, which is why it is the one kept.
#pragma once

#include <array>
#include <cstdint>

namespace verity::flows {

class SeededRandom {
public:
    explicit SeededRandom(std::uint64_t seed);

    // The engine's next 32-bit output.
    std::uint32_t Next();
    // The top `bits` (1 to 32) bits of the next output.
    std::uint32_t Bits(int bits);
    // A whole number from 0 to n - 1; n must be at least 1.
    std::int64_t Below(std::int64_t n);
    // A whole number from low to high - 1; high must be above low.
    std::int64_t Between(std::int64_t low, std::int64_t high);

private:
    std::array<std::uint32_t, 624> state_{};
    std::size_t index_ = 624;
};

} // namespace verity::flows
