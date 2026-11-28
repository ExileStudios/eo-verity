#include "SeededRandom.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

namespace verity::flows {

namespace {

constexpr std::size_t kN = 624;
constexpr std::size_t kM = 397;

} // namespace

SeededRandom::SeededRandom(std::uint64_t seed)
{
    std::vector<std::uint32_t> key;
    do {
        key.push_back(static_cast<std::uint32_t>(seed & 0xFFFFFFFFU));
        seed >>= 32U;
    } while (seed != 0);

    // init_genrand(19650218), then init_by_array(key)
    state_[0] = 19650218U;
    for (std::size_t i = 1; i < kN; ++i) {
        state_[i] = 1812433253U * (state_[i - 1] ^ (state_[i - 1] >> 30U)) + static_cast<std::uint32_t>(i);
    }
    std::size_t i = 1;
    std::size_t j = 0;
    for (std::size_t k = std::max(kN, key.size()); k > 0; --k) {
        state_[i] = (state_[i] ^ ((state_[i - 1] ^ (state_[i - 1] >> 30U)) * 1664525U)) + key[j] +
                    static_cast<std::uint32_t>(j);
        ++i;
        ++j;
        if (i >= kN) {
            state_[0] = state_[kN - 1];
            i = 1;
        }
        if (j >= key.size()) {
            j = 0;
        }
    }
    for (std::size_t k = kN - 1; k > 0; --k) {
        state_[i] =
            (state_[i] ^ ((state_[i - 1] ^ (state_[i - 1] >> 30U)) * 1566083941U)) - static_cast<std::uint32_t>(i);
        ++i;
        if (i >= kN) {
            state_[0] = state_[kN - 1];
            i = 1;
        }
    }
    state_[0] = 0x80000000U; // the most significant bit is set: the state is never all zero
    index_ = kN;
}

std::uint32_t SeededRandom::Next()
{
    if (index_ >= kN) {
        for (std::size_t k = 0; k < kN; ++k) {
            const std::uint32_t y = (state_[k] & 0x80000000U) | (state_[(k + 1) % kN] & 0x7FFFFFFFU);
            state_[k] = state_[(k + kM) % kN] ^ (y >> 1U) ^ ((y & 1U) != 0 ? 0x9908B0DFU : 0U);
        }
        index_ = 0;
    }
    std::uint32_t y = state_[index_++];
    y ^= y >> 11U;
    y ^= (y << 7U) & 0x9D2C5680U;
    y ^= (y << 15U) & 0xEFC60000U;
    y ^= y >> 18U;
    return y;
}

std::uint32_t SeededRandom::Bits(int bits)
{
    if (bits < 1 || bits > 32) {
        throw std::out_of_range("1 to 32 bits, not " + std::to_string(bits));
    }
    return Next() >> static_cast<unsigned>(32 - bits);
}

std::int64_t SeededRandom::Below(std::int64_t n)
{
    if (n < 1 || n > 0xFFFFFFFFLL) {
        throw std::out_of_range("a range of 1 to 2^32 - 1 numbers, not " + std::to_string(n));
    }
    int bits = 0;
    for (std::int64_t rest = n; rest > 0; rest >>= 1) {
        ++bits;
    }
    for (;;) {
        const std::int64_t value = Bits(bits);
        if (value < n) {
            return value;
        }
    }
}

std::int64_t SeededRandom::Between(std::int64_t low, std::int64_t high)
{
    if (high <= low) {
        throw std::out_of_range("an empty range");
    }
    return low + Below(high - low);
}

} // namespace verity::flows
