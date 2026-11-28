#include <compat/BorlandRandom.h>
#include <compat/TestHooks.h>

#include <atomic>
#include <ctime>
#include <utility>

namespace compat::borland {

namespace {

constexpr std::uint32_t kRandMultiplier = 0x015A4E35U;
constexpr std::uint64_t kLrandMultiplier = (std::uint64_t{0x15AU} << 32U) | 0x4E35U;
constexpr std::uint32_t kIncrement = 1U;
constexpr unsigned kRandShift = 16U;
constexpr std::uint32_t kRandMask = 0x7FFFU;
constexpr std::uint32_t kLrandMask = 0x7FFFFFFFU;
constexpr unsigned kHalfBits = 32U;

thread_local RandomState t_default;
thread_local RandomState* t_current = nullptr;

} // namespace

int RandomState::Rand()
{
    lo_ = kRandMultiplier * lo_ + kIncrement;
    return static_cast<int>((lo_ >> kRandShift) & kRandMask);
}

long RandomState::Lrand()
{
#if defined(VERITY_TEST_HOOKS)
    compat::test::CountDraw();
#endif
    std::uint64_t s = (std::uint64_t{hi_} << kHalfBits) | lo_;
    s = s * kLrandMultiplier + kIncrement;
    lo_ = static_cast<std::uint32_t>(s);
    hi_ = static_cast<std::uint32_t>(s >> kHalfBits);
    return static_cast<long>(hi_ & kLrandMask);
}

void RandomState::Srand(unsigned seed)
{
    lo_ = seed;
    hi_ = 0U;
    Rand();
#if defined(VERITY_TEST_HOOKS)
    compat::test::CountSeed(seed);
#endif
}

void RandomState::Randomize()
{
#if defined(VERITY_TEST_HOOKS)
    if (const auto seed = compat::test::NextSeed()) {
        Srand(*seed);
        return;
    }
#endif
    Srand(static_cast<unsigned>(std::time(nullptr)));
}

// long % int in the RTL: both 32-bit signed; _lrand() is never negative.
int RandomState::Random(int num)
{
    if (num == 0) {
        return 0;
    }
    const auto r = static_cast<std::int32_t>(Lrand());
    return static_cast<int>(r % static_cast<std::int32_t>(num));
}

RandomState& ThreadState()
{
    return t_current != nullptr ? *t_current : t_default;
}

void SetThreadState(RandomState* state)
{
    t_current = state;
}

} // namespace compat::borland

#if defined(VERITY_TEST_HOOKS)
namespace compat::test {

namespace {
std::function<std::optional<std::uint32_t>()>& seedSource()
{
    static std::function<std::optional<std::uint32_t>()> source;
    return source;
}
} // namespace

void SetSeedSource(std::function<std::optional<std::uint32_t>()> source)
{
    seedSource() = std::move(source);
}

std::optional<std::uint32_t> NextSeed()
{
    return seedSource() ? seedSource()() : std::nullopt;
}

namespace {
std::atomic<std::uint64_t> g_draws{0};
std::atomic<std::uint32_t> g_seed{0};
} // namespace

std::uint64_t DrawsSinceSeed()
{
    return g_draws.load();
}

std::uint32_t LastSeed()
{
    return g_seed.load();
}

void CountDraw()
{
    ++g_draws;
}

void CountSeed(std::uint32_t seed)
{
    g_draws = 0;
    g_seed = seed;
}

} // namespace compat::test
#endif
