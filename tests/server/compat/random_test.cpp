#include "golden.h"

#include <compat/BorlandRandom.h>

#include <gtest/gtest.h>

#include <string>
#include <thread>

using compat::borland::RandomState;
using verity::test::Golden;

TEST(BorlandRandom, MainThreadStartMatchesBcb5)
{
    RandomState state;
    state.PrimeAsMainThread();
    for (int i = 0; i < 8; ++i) {
        EXPECT_EQ(std::to_string(state.Random(1000)), Golden("random_start_" + std::to_string(i))) << i;
    }
}

TEST(BorlandRandom, RandMatchesBcb5)
{
    RandomState state;
    state.Srand(12345U);
    for (int i = 0; i < 8; ++i) {
        EXPECT_EQ(std::to_string(state.Rand()), Golden("rand_12345_" + std::to_string(i))) << i;
    }
}

TEST(BorlandRandom, LrandMatchesBcb5)
{
    RandomState state;
    state.Srand(777U);
    for (int i = 0; i < 8; ++i) {
        EXPECT_EQ(std::to_string(state.Lrand()), Golden("lrand_777_" + std::to_string(i))) << i;
    }
}

TEST(BorlandRandom, RandomMatchesBcb5)
{
    RandomState state;
    state.Srand(42U);
    for (int i = 0; i < 16; ++i) {
        EXPECT_EQ(std::to_string(state.Random(100)), Golden("random100_42_" + std::to_string(i))) << i;
    }
    state.Srand(42U);
    EXPECT_EQ(std::to_string(state.Random(0)), Golden("random0_42"));
    EXPECT_EQ(std::to_string(state.Random(7)), Golden("random7_after_random0"));
}

TEST(BorlandRandom, EachThreadHasItsOwnSeed)
{
    compat::borland::Srand(5U);
    const RandomState mine = compat::borland::ThreadState();
    RandomState other;
    std::thread t([&] { other = compat::borland::ThreadState(); });
    t.join();
    EXPECT_EQ(other, RandomState(1U, 0U));
    EXPECT_EQ(compat::borland::ThreadState(), mine);
}

TEST(BorlandRandom, ContextsCanBeSwitched)
{
    RandomState a;
    RandomState b;
    a.Srand(1U);
    b.Srand(1U);
    compat::borland::SetThreadState(&a);
    const int fromA = random(1000);
    compat::borland::SetThreadState(&b);
    const int fromB = random(1000);
    compat::borland::SetThreadState(nullptr);
    EXPECT_EQ(fromA, fromB);
}
