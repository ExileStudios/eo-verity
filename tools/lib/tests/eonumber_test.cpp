#include "verity/tools/EoNumber.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

namespace {

using verity::tools::DecodeEoNumber;
using verity::tools::EncodeEoNumber;
using verity::tools::EoNumberMax;

std::string bytes(std::initializer_list<int> list)
{
    std::string out;
    for (const int b : list) {
        out += static_cast<char>(b);
    }
    return out;
}

TEST(EoNumber, EncodeNumberWritesBase253LowestFirstPaddedWith254)
{
    EXPECT_EQ(EncodeEoNumber(0, 1), bytes({1}));
    EXPECT_EQ(EncodeEoNumber(0, 2), bytes({1, 254}));
    EXPECT_EQ(EncodeEoNumber(5, 2), bytes({6, 254}));
    EXPECT_EQ(EncodeEoNumber(252, 2), bytes({253, 254}));
    EXPECT_EQ(EncodeEoNumber(253, 2), bytes({1, 2}));
    EXPECT_EQ(EncodeEoNumber(1200, 2), bytes({1200 % 253 + 1, 1200 / 253 + 1}));
    EXPECT_EQ(EncodeEoNumber(EoNumberMax(4), 4), bytes({253, 253, 253, 253}));
}

TEST(EoNumber, AValueTheWidthDoesNotHoldIsRefused)
{
    EXPECT_EQ(EoNumberMax(1), 252U);
    EXPECT_EQ(EoNumberMax(2), 64008U);
    EXPECT_THROW(EncodeEoNumber(253, 1), std::out_of_range);
    EXPECT_THROW(EncodeEoNumber(1, 0), std::out_of_range);
    EXPECT_THROW(EncodeEoNumber(1, 5), std::out_of_range);
}

TEST(EoNumber, DecodeNumberStopsAt254OrZero)
{
    for (const std::uint64_t v : {0ULL, 1ULL, 252ULL, 253ULL, 64008ULL, 16194276ULL}) {
        EXPECT_EQ(DecodeEoNumber(EncodeEoNumber(v, 4)), v);
    }
    EXPECT_EQ(DecodeEoNumber(bytes({6, 254, 9})), 5U);
    EXPECT_EQ(DecodeEoNumber(bytes({6, 0, 9})), 5U);
    EXPECT_EQ(DecodeEoNumber(""), 0U);
}

} // namespace
