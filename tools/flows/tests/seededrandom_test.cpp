// SeededRandom's outputs, pinned: the fixtures made from a seed depend on every one of them.
#include "SeededRandom.h"

#include <gtest/gtest.h>

#include <stdexcept>

namespace {

using verity::flows::SeededRandom;

TEST(SeededRandom, TheEngineFromASeedGivesThePinnedOutputs)
{
    SeededRandom r(1300);
    EXPECT_EQ(r.Next(), 1549078489U);
    EXPECT_EQ(r.Next(), 1215969064U);
    EXPECT_EQ(r.Next(), 1684915202U);
    SeededRandom zero(0);
    EXPECT_EQ(zero.Next(), 3626764237U);
    EXPECT_EQ(zero.Next(), 1654615998U);
}

TEST(SeededRandom, ASeedPast32BitsIsSeededWordByWord)
{
    SeededRandom r(4294967296ULL + 5);
    EXPECT_EQ(r.Next(), 675479763U);
    EXPECT_EQ(r.Next(), 2085189291U);
}

TEST(SeededRandom, RangesAreDrawnByRejectionFromTheTopBits)
{
    SeededRandom r(1300);
    EXPECT_EQ(r.Below(1000), 369);
    EXPECT_EQ(r.Below(2), 1);
    EXPECT_EQ(r.Below(4), 3);
    EXPECT_EQ(r.Between(1, 21), 1);
    EXPECT_EQ(r.Between(-200, 200), 142);
    EXPECT_EQ(r.Below(100000), 74303);
    EXPECT_EQ(r.Below(300), 2);
}

TEST(SeededRandom, AnEmptyRangeIsAnError)
{
    SeededRandom r(1);
    EXPECT_EQ(r.Below(1), 0);
    EXPECT_THROW((void)r.Below(0), std::out_of_range);
    EXPECT_THROW((void)r.Between(5, 5), std::out_of_range);
    EXPECT_THROW((void)r.Bits(0), std::out_of_range);
}

} // namespace
