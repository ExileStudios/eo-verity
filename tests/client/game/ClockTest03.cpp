// BCB5's clock() in the 0.3.29K units (docs/client/ADAPTATIONS.md, "BCB5's clock()"): its ticks are milliseconds of
// the program clock on every target, natively and in wasm, where the C library's count microseconds.
#include <vcl.h>

#include <verity/host/Host.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace {

class SteppedHost final : public verity::host::Host {
public:
    std::uint64_t now_ms = 0;
    std::uint64_t NowMs() override { return now_ms; }
    void Sleep(std::uint32_t) override {}
    std::vector<verity::host::Event> PollEvents() override { return {}; }
    void Present(const verity::gfx::PixelBuffer&, const verity::gfx::Rect&) override {}
    std::string ClipboardText() override { return ""; }
    void ShowMessage(const std::string&, const std::string&) override {}
};

struct HostScope {
    SteppedHost host;
    HostScope() { verity::host::SetCurrent(&host); }
    ~HostScope() { verity::host::SetCurrent(nullptr); }
    HostScope(const HostScope&) = delete;
    HostScope& operator=(const HostScope&) = delete;
};

} // namespace

TEST_CASE("K's clock() counts the program clock's milliseconds, as BCB5's")
{
    static_assert(CLOCKS_PER_SEC == 1000);
    HostScope scope;
    scope.host.now_ms = 4321;
    CHECK(clock() == 4321);

    // The account form's wait, as Animationprotector.cpp keeps it: an int start and the difference in ms.
    const int reply_wait_start = clock();
    scope.host.now_ms += 119999;
    CHECK(clock() - reply_wait_start == 119999);
    CHECK_FALSE(clock() - reply_wait_start > 120000);
    scope.host.now_ms += 2;
    CHECK(clock() - reply_wait_start > 120000);

    // The popup's 1.5 s (Ctrl_popupelement.cpp).
    const int shown_at = clock();
    scope.host.now_ms += 1500;
    CHECK_FALSE(clock() - shown_at > 1500);
    scope.host.now_ms += 1;
    CHECK(clock() - shown_at > 1500);
}
