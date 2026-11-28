// SEMANTICS.md S-LDBL / ADAPTATIONS.md A-LDBL: BCB5's 80-bit `long double`, for the one place the original's result
// depends on it.
//
// The original computes `double scaled = value * EO_NUMBER_BASE_INVERSE;` with the long double literal
// 0.00395256916996047430813L. BCB5 multiplies on the x87 at extended precision (the RTL's default control word 0x1332:
// 64-bit significand, round to nearest even), then stores the product as a double (a second rounding), then truncates
// to unsigned. Compilers with a 64-bit long double (MSVC, clang-cl) or SSE arithmetic round the constant and the
// product differently: 253 * (1/253 as a double) gives 0.9999999999999999 and the quotient 0 instead of 1.
//
// X87Extended holds the literal's exact extended value; `unsigned * X87Extended` reproduces the x87 product, both
// roundings included, with integer arithmetic only, so every compiler and target computes the BCB5 result.
#pragma once

#include <cmath>
#include <cstdint>
#include <type_traits>

namespace compat {

// An x87 extended-precision value: significand (64 bits, explicit leading one) times 2^exponent.
struct X87Extended {
    std::uint64_t significand;
    int exponent;
};

// 0.00395256916996047430813L rounded to 64 significant bits (equal to 1/253 so rounded): 0x81848DA8FAF0D277 * 2^-71.
inline constexpr X87Extended kEoNumberBaseInverse{0x81848DA8FAF0D277ULL, -71};

namespace x87_detail {

struct U128 {
    std::uint64_t hi;
    std::uint64_t lo;
};

constexpr U128 mul64x32(std::uint64_t a, std::uint32_t b)
{
    const std::uint64_t lowPart = (a & 0xFFFFFFFFULL) * b;
    const std::uint64_t highPart = (a >> 32U) * b;
    const std::uint64_t lo = lowPart + (highPart << 32U);
    const std::uint64_t carry = lo < lowPart ? 1U : 0U;
    return {(highPart >> 32U) + carry, lo};
}

constexpr int bitLength(std::uint64_t v)
{
    int n = 0;
    while (v != 0) {
        ++n;
        v >>= 1U;
    }
    return n;
}

// Rounds `value` (bit length `length` > keep) to `keep` significant bits, nearest even; returns the kept bits and
// adds the dropped bit count to `exponent`.
constexpr std::uint64_t roundToBits(U128 value, int length, int keep, int& exponent)
{
    const int shift = length - keep;
    if (shift <= 0) {
        return value.lo; // fits already
    }
    const auto s = static_cast<unsigned>(shift);
    std::uint64_t kept = 0;
    bool above = false;
    bool tie = false;
    if (s < 64U) {
        kept = (value.lo >> s) | (value.hi << (64U - s));
        const std::uint64_t mask = (std::uint64_t{1} << s) - 1U;
        const std::uint64_t dropped = value.lo & mask;
        const std::uint64_t half = std::uint64_t{1} << (s - 1U);
        above = dropped > half;
        tie = dropped == half;
    } else {
        const unsigned t = s - 64U;
        kept = t == 0U ? value.hi : value.hi >> t;
        const std::uint64_t mask = t == 0U ? 0U : (std::uint64_t{1} << t) - 1U;
        const std::uint64_t droppedHi = value.hi & mask;
        const std::uint64_t halfHi = t == 0U ? 0U : std::uint64_t{1} << (t - 1U);
        if (t == 0U) {
            const std::uint64_t halfLo = std::uint64_t{1} << 63U;
            above = value.lo > halfLo;
            tie = value.lo == halfLo;
        } else {
            above = droppedHi > halfHi || (droppedHi == halfHi && value.lo != 0U);
            tie = droppedHi == halfHi && value.lo == 0U;
        }
    }
    exponent += shift;
    if (above || (tie && (kept & 1U) != 0U)) {
        ++kept;
        if (bitLength(kept) > keep) { // carried out of the top: 1000...0
            kept >>= 1U;
            ++exponent;
        }
    }
    return kept;
}

} // namespace x87_detail

// The x87 product of an unsigned int and an extended value, as BCB5 stores it into a double.
inline double X87MultiplyToDouble(std::uint32_t value, X87Extended c)
{
    using namespace x87_detail;
    if (value == 0U) {
        return 0.0;
    }
    const U128 product = mul64x32(c.significand, value);
    const int length = product.hi != 0U ? 64 + bitLength(product.hi) : bitLength(product.lo);
    int exponent = c.exponent;
    // FMUL at 64-bit precision.
    const std::uint64_t extended = roundToBits(product, length, 64, exponent);
    // FSTP qword: to 53 bits.
    const std::uint64_t dbl = roundToBits(U128{0U, extended}, bitLength(extended), 53, exponent);
    return std::ldexp(static_cast<double>(dbl), exponent);
}

template <class Int, std::enable_if_t<std::is_integral_v<Int> && std::is_unsigned_v<Int>, int> = 0>
double operator*(Int value, X87Extended c)
{
    return X87MultiplyToDouble(static_cast<std::uint32_t>(value), c);
}

} // namespace compat
