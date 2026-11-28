// SEMANTICS.md S-LDBL, ADAPTATIONS.md A-LDBL: the original EncodeNumber takes the quotient by 253 as
//     double scaled = value * EO_NUMBER_BASE_INVERSE;   (0.00395256916996047430813L in the original Constants.h)
//     unsigned quotient = scaled;
// BCB5 multiplies in the x87's 80-bit format; with a 64-bit long double (MSVC, clang-cl) the same text gives 252 for
// 253 * 253 / 253 and 0 for 253. The port defines EO_NUMBER_BASE_INVERSE as compat::kEoNumberBaseInverse, whose
// product reproduces the x87 result exactly. These tests run that expression and require BCB5's measured values.
#include "golden.h"

#include <compat/X87.h>
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <string>

using verity::test::Golden;

namespace {

#define EO_NUMBER_BASE_INVERSE compat::kEoNumberBaseInverse // as in the ported Constants.h (A-LDBL)

unsigned quotientAsOriginal(unsigned int value)
{
    const double scaled = value * EO_NUMBER_BASE_INVERSE;
    const auto quotient = static_cast<unsigned int>(scaled);
    return quotient;
}

constexpr unsigned kBase = 253U;
constexpr std::uint64_t kThreeByteLimit = 64009ULL * 253ULL; // the range the golden run swept

} // namespace

TEST(EncodeNumber, QuotientEqualsDivisionUpToFourBytes)
{
    unsigned mismatches = 0;
    std::uint64_t firstBad = 0;
    for (std::uint64_t v = 0; v < kThreeByteLimit; ++v) {
        const auto value = static_cast<unsigned>(v);
        if (quotientAsOriginal(value) != value / kBase) {
            if (mismatches == 0) {
                firstBad = v;
            }
            ++mismatches;
        }
    }
    EXPECT_EQ(std::to_string(mismatches), Golden("encode_quotient_mismatches_to_16194277")) << "first " << firstBad;
}

TEST(EncodeNumber, QuotientSamplesMatchBcb5)
{
    const std::array<unsigned, 9> samples = {253U,        506U,        64009U,      16194277U,  4097152009U,
                                             4294967295U, 2147483647U, 1000000000U, 4097152080U};
    for (const unsigned v : samples) {
        EXPECT_EQ(std::to_string(quotientAsOriginal(v)), Golden("encode_quotient_" + std::to_string(v))) << v;
    }
}

// The whole 32-bit range; minutes in a Debug build. Run with --gtest_also_run_disabled_tests.
TEST(EncodeNumber, DISABLED_QuotientEqualsDivisionOverAllUnsigned)
{
    unsigned mismatches = 0;
    for (std::uint64_t v = 0; v <= 0xFFFFFFFFULL; ++v) {
        const auto value = static_cast<unsigned>(v);
        if (quotientAsOriginal(value) != value / kBase) {
            ++mismatches;
        }
    }
    EXPECT_EQ(mismatches, 0U);
}
