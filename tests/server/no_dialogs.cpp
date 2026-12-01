// Linked into every server test binary: no test may ever open a window. On Windows the debug CRT shows a modal box
// for an assertion, a heap check ("HEAP CORRUPTION DETECTED") or abort(), and Windows Error Reporting one for a
// crash; a test run on a desktop must not block on them. Before main() runs, this sends every CRT report to stderr
// and ends the process on any report other than a warning (a debug heap check only reports and goes on otherwise),
// makes abort() end it quietly with exit code 3, sends a failed CRT parameter check there too, and turns off the
// system's error boxes (the settings of the server's own src/app/Seh.cpp InstallCrashReporting). Elsewhere there is
// nothing to do.
#if defined(_WIN32)

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <initializer_list>

#include <crtdbg.h>
#include <stdlib.h>
#include <windows.h>

namespace {

[[noreturn]] void invalidParameter(const wchar_t* expression, const wchar_t* function, const wchar_t* file,
                                   unsigned int line, std::uintptr_t /*reserved*/)
{
    std::fwprintf(stderr, L"[tests] fatal: invalid parameter: %ls in %ls at %ls:%u; aborting\n",
                  expression != nullptr ? expression : L"?", function != nullptr ? function : L"?",
                  file != nullptr ? file : L"?", line);
    std::fflush(stderr);
    std::abort();
}

#if defined(_DEBUG)
int report(int type, char* message, int* /*result*/)
{
    std::fprintf(stderr, "[tests] CRT %s: %s", type == _CRT_WARN ? "warning" : "error",
                 message != nullptr ? message : "?");
    std::fflush(stderr);
    if (type != _CRT_WARN) {
        std::abort();
    }
    return TRUE; // handled: no window
}
#endif

struct NoDialogs {
    NoDialogs() noexcept
    {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#if defined(_DEBUG)
        for (const int type : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
            _CrtSetReportMode(type, _CRTDBG_MODE_FILE);
            _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
        }
        _CrtSetReportHook2(_CRT_RPTHOOK_INSTALL, &report);
#endif
        _set_error_mode(_OUT_TO_STDERR);
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        _set_invalid_parameter_handler(&invalidParameter);
    }
};

// A static object of an object file named in each test executable's sources: constructed before main().
const NoDialogs installed;

} // namespace

#endif
