// compat/TestHooks.h: a normal build has no seed queue; randomize() always seeds from the clock.
#include <compat/BorlandRandom.h>
#include <compat/TestHooks.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <ctime>
#include <optional>

namespace {

// randomize() is srand(time(NULL)): equal to an explicit srand of the clock, within the same second.
bool RandomizeIsTheClock()
{
    for (int attempt = 0; attempt < 3; ++attempt) {
        const auto before = std::time(nullptr);
        compat::borland::RandomState randomized;
        randomized.Randomize();
        compat::borland::RandomState clock;
        clock.Srand(static_cast<unsigned>(std::time(nullptr)));
        if (std::time(nullptr) == before) {
            return randomized.Lrand() == clock.Lrand();
        }
    }
    return false;
}

TEST(TestHooks, ANormalBuildHasNoSeedQueue)
{
    if constexpr (compat::test::kHooks) {
        GTEST_SKIP() << "a -DVERITY_TEST_HOOKS=ON build";
    } else {
        EXPECT_TRUE(RandomizeIsTheClock());
    }
}

#if defined(VERITY_TEST_HOOKS)
TEST(TestHooks, RandomizeTakesTheQueuedSeedsThenTheClock)
{
    int calls = 0;
    compat::test::SetSeedSource([&calls]() -> std::optional<std::uint32_t> {
        return calls++ == 0 ? std::optional<std::uint32_t>(1795560159U) : std::nullopt;
    });
    compat::borland::RandomState seeded;
    seeded.Randomize();
    compat::borland::RandomState expected;
    expected.Srand(1795560159U);
    EXPECT_EQ(seeded.Lrand(), expected.Lrand());
    EXPECT_TRUE(RandomizeIsTheClock()); // the source has run dry
    compat::test::SetSeedSource({});
}
#endif

} // namespace
