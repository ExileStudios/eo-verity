#include <verity/host/Host.h>

#include <cstdlib>

namespace verity::host {

namespace {
Host* g_current = nullptr; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): set once at start-up
} // namespace

Host& Current()
{
    // Every stand-in needs a host; running without one is a start-up bug, not a recoverable state.
    if (!g_current)
        std::abort();
    return *g_current;
}

void SetCurrent(Host* host)
{
    g_current = host;
}

} // namespace verity::host
