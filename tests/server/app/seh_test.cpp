// SEMANTICS.md S-AV (a): on Windows a read of a bad address in code built with /EHa reaches catch (...) as the VCL's
// EAccessViolation, with SysUtils' message, as it did in the BCB5 build.
#include "app/Seh.h"

#include <compat/SysUtils.h>

#include <gtest/gtest.h>

#include <cstdlib>
#include <string>
#include <vector>

#if defined(_MSC_VER)
#include <crtdbg.h>
#endif

#if defined(__SANITIZE_ADDRESS__)
#define VERITY_TEST_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define VERITY_TEST_ASAN 1
#endif
#endif

#if defined(_MSC_VER) && !defined(VERITY_TEST_ASAN)
namespace {

int* volatile gNowhere = nullptr; // volatile: the pointer cannot be folded away
volatile int gSink = 0;           // the value read is used, as a game unit's is (a release build drops an unused read)

// The read is the test: UBSan's null check (the ubsan preset) would stop it before the hardware fault it is about.
#if defined(__clang__)
__attribute__((no_sanitize("null")))
#endif
int readThroughNull()
{
    int* pointer = gNowhere;
    return *pointer;
}

} // namespace
#endif

TEST(FaultTranslator, ReadOfNullBecomesEAccessViolation)
{
#if !defined(_MSC_VER)
    GTEST_SKIP() << "Windows only; elsewhere each site is an A-AV hunk";
#elif defined(VERITY_TEST_ASAN)
    GTEST_SKIP() << "ASan owns hardware faults in this build";
#else
    verity::app::InstallFaultTranslator();
    std::string message;
    bool caughtByAll = false;
    try {
        try {
            gSink = readThroughNull();
        } catch (...) { // the units' form
            caughtByAll = true;
            throw;
        }
    } catch (const Sysutils::EAccessViolation& e) {
        message = e.what();
    }
    EXPECT_TRUE(caughtByAll);
    EXPECT_EQ(message.rfind("Access violation at address ", 0), 0U) << message;
    EXPECT_NE(message.find(". Read of address 0000000000000000"), std::string::npos) << message;
#endif
}

// A crash logs and exits; it never opens a window (the LAN play session hung on a debug CRT assertion box).
TEST(CrashReporting, DebugReportsGoToStderrNotADialog)
{
#if !defined(_MSC_VER) || !defined(_DEBUG)
    GTEST_SKIP() << "the debug CRT's report modes exist in MSVC debug builds only";
#else
    verity::app::InstallCrashReporting();
    for (const int type : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
        EXPECT_EQ(_CrtSetReportMode(type, _CRTDBG_REPORT_MODE), _CRTDBG_MODE_FILE) << type; // not _CRTDBG_MODE_WNDW
    }
#endif
}

#if defined(_MSC_VER) && defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL == 2
namespace {

[[noreturn]] void incrementAnErasedIterator()
{
    verity::app::InstallCrashReporting();
    std::vector<int> slots{1, 2, 3};
    auto it = slots.begin();
    slots.erase(it);
    ++it;         // the TakeChestItem pattern (A-ITERERASE): a checked-iterator failure
    std::exit(0); // not reached
}

} // namespace
#endif

TEST(CrashReporting, AnInvalidatedIteratorLogsAndAborts)
{
#if !defined(_MSC_VER) || !defined(_ITERATOR_DEBUG_LEVEL) || _ITERATOR_DEBUG_LEVEL != 2
    GTEST_SKIP() << "checked iterators exist in MSVC debug builds only";
#else
    // the child prints the CRT's report on stderr, then the STL's doom function (abort(), root CMakeLists.txt) exits
    // with code 3; a dialog would hang the test, and a trap would reach catch (...) as an exception
    EXPECT_EXIT(incrementAnErasedIterator(), ::testing::ExitedWithCode(3), "invalidated vector iterator");
#endif
}
