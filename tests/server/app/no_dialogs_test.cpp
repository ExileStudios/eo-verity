// tests/server/no_dialogs.cpp: a debug heap check in a test binary must end the process with exit code 3 and its
// report on stderr, never a window. The death test runs the write in a child process of this binary.
#include <gtest/gtest.h>

#include <cstdlib>

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define VERITY_TEST_ASAN 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#define VERITY_TEST_ASAN 1
#endif

#if defined(_WIN32) && defined(_DEBUG) && !defined(VERITY_TEST_ASAN)

TEST(NoDialogs, AHeapUnderwriteEndsWithExitCode3AndAReportOnStderr)
{
    EXPECT_EXIT(
        {
            char* volatile block = static_cast<char*>(std::malloc(16));
            // NOLINTNEXTLINE(clang-analyzer-security.ArrayBound): the underwrite is the point of the test
            block[-1] = 0x55; // the guard byte before the block, as A-NUL's X[-1] wrote
            std::free(block);
            std::exit(0);
        },
        ::testing::ExitedWithCode(3), "HEAP CORRUPTION DETECTED");
}

#else

TEST(NoDialogs, OnlyTheWindowsDebugCrtHasHeapChecks)
{
    GTEST_SKIP() << "the debug CRT's heap checks exist only in Windows debug builds";
}

#endif
