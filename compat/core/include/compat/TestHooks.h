// Test-only hooks for lockstep replays of the original server's traces (verity-flow replay, tools/flows/ReplayFlow.h).
//
// They exist only in a build configured with -DVERITY_TEST_HOOKS=ON (the *-hooks presets): never in a normal build,
// never reachable from a setting or a packet. kHooks says which kind of build this is.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>

namespace compat::test {

#if defined(VERITY_TEST_HOOKS)
inline constexpr bool kHooks = true;

// randomize() takes its seed from the source while it gives one (the seeds the original drew from its clock, in
// order), and from the clock otherwise.
void SetSeedSource(std::function<std::optional<std::uint32_t>()> source);
std::optional<std::uint32_t> NextSeed();

// The _lrand() draws (random(n)) on every thread since the last srand(), and that srand()'s seed.
std::uint64_t DrawsSinceSeed();
std::uint32_t LastSeed();
void CountDraw();
void CountSeed(std::uint32_t seed);

// FileOpen tells the observer each file name before it opens it (the replay sets the trace's clock per map file).
void SetFileOpenObserver(std::function<void(const char*)> observer);
void FileOpening(const char* fileName);
#else
inline constexpr bool kHooks = false;
#endif

} // namespace compat::test
