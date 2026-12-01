// SEMANTICS.md S-SOCKID: player ids stay inside the two-byte EO range, skip 0, and are reused late.
#include "net/IdAllocator.h"

#include <gtest/gtest.h>

#include <set>

using verity::net::IdAllocator;

namespace {

// The digits EncodeNumber(id, 2) writes; a third digit means the id does not fit the packet field.
int eoDigits(unsigned value)
{
    int digits = 1;
    while (value / 253U >= 1U) {
        value /= 253U;
        ++digits;
    }
    return digits;
}

} // namespace

TEST(IdAllocator, RangeIsTheTwoByteEoRange)
{
    EXPECT_EQ(IdAllocator::kFirstId, 1);
    EXPECT_EQ(IdAllocator::kLastId, 64008);
    EXPECT_EQ(eoDigits(static_cast<unsigned>(IdAllocator::kLastId)), 2);
    EXPECT_EQ(eoDigits(static_cast<unsigned>(IdAllocator::kLastId) + 1U), 3);
}

TEST(IdAllocator, IssuesEveryIdOnceUpToTheLimitThenFails)
{
    IdAllocator ids;
    std::set<int> seen;
    for (int i = 0; i < IdAllocator::kLastId; ++i) {
        const auto id = ids.acquire();
        if (!id.has_value()) {
            FAIL() << "no id at " << i;
        }
        ASSERT_GE(*id, 1);
        ASSERT_LE(*id, IdAllocator::kLastId);
        ASSERT_TRUE(seen.insert(*id).second) << *id;
    }
    EXPECT_EQ(ids.inUse(), ids.capacity());
    EXPECT_FALSE(ids.acquire().has_value());
    ids.release(40000);
    EXPECT_EQ(ids.acquire(), 40000);
    EXPECT_FALSE(ids.acquire().has_value());
}

TEST(IdAllocator, ReleasedIdComesBackOnlyAfterTheOthers)
{
    IdAllocator ids(1, 5);
    EXPECT_EQ(ids.acquire(), 1);
    EXPECT_EQ(ids.acquire(), 2);
    ids.release(1);
    EXPECT_EQ(ids.acquire(), 3);
    EXPECT_EQ(ids.acquire(), 4);
    EXPECT_EQ(ids.acquire(), 5);
    EXPECT_EQ(ids.acquire(), 1); // wrapped: 1 is reused only now
    EXPECT_FALSE(ids.acquire().has_value());
}

TEST(IdAllocator, ReleaseOfUnknownIdIsIgnored)
{
    IdAllocator ids(1, 3);
    ids.release(0);
    ids.release(-1);
    ids.release(2);
    EXPECT_EQ(ids.inUse(), 0U);
    EXPECT_EQ(ids.acquire(), 1);
}
