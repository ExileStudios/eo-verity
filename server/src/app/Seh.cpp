#include "app/Seh.h"

#include <compat/SysUtils.h>

#if defined(_WIN32)
#include <windows.h>
#endif

#if defined(_MSC_VER)
#include <crtdbg.h>
#include <eh.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>
#endif

namespace verity::app {

#if defined(_MSC_VER)

namespace {

std::string moduleOf(const void* address)
{
    HMODULE module = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(address), &module) == 0) {
        return {};
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(module, path, MAX_PATH);
    const std::string full = path;
    const std::size_t slash = full.find_last_of("\\/");
    return slash == std::string::npos ? full : full.substr(slash + 1);
}

// SysUtils' messages: SModuleAccessViolation / SAccessViolation, SDivByZero, SIntOverflow, SZeroDivide, SInvalidOp,
// SOverflow, SExternalException.
[[noreturn]] void translate(unsigned int code, EXCEPTION_POINTERS* info)
{
    const EXCEPTION_RECORD* record = info->ExceptionRecord;
    char text[256] = {};
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: {
        const ULONG_PTR kind = record->NumberParameters >= 2 ? record->ExceptionInformation[0] : 0;
        const auto target = record->NumberParameters >= 2 ? record->ExceptionInformation[1] : 0;
        const char* access = kind == 1 ? "Write" : "Read";
        const std::string module = moduleOf(record->ExceptionAddress);
        // NOLINTNEXTLINE(performance-no-int-to-ptr): the faulting address arrives as a ULONG_PTR; %p prints it
        void* const address = reinterpret_cast<void*>(target);
        if (!module.empty()) {
            std::snprintf(text, sizeof text, "Access violation at address %p in module '%s'. %s of address %p",
                          record->ExceptionAddress, module.c_str(), access, address);
        } else {
            std::snprintf(text, sizeof text, "Access violation at address %p. %s of address %p",
                          record->ExceptionAddress, access, address);
        }
        throw Sysutils::EAccessViolation(text);
    }
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
        throw Sysutils::Exception("Division by zero");
    case EXCEPTION_INT_OVERFLOW:
        throw Sysutils::Exception("Integer overflow");
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:
        throw Sysutils::Exception("Floating point division by zero");
    case EXCEPTION_FLT_INVALID_OPERATION:
        throw Sysutils::Exception("Invalid floating point operation");
    case EXCEPTION_FLT_OVERFLOW:
        throw Sysutils::Exception("Floating point overflow");
    default:
        std::snprintf(text, sizeof text, "External exception %X", code);
        throw Sysutils::Exception(text);
    }
}

// Where the CRT's parameter checks (and the debug STL's, after its report) end: no dialog, a line on stderr, abort.
[[noreturn]] void invalidParameter(const wchar_t* expression, const wchar_t* function, const wchar_t* file,
                                   unsigned int line, uintptr_t /*reserved*/)
{
    // (release CRTs pass nulls: the debug report before it, on stderr too, has the text)
    std::fwprintf(stderr, L"[verity-server] fatal: invalid parameter: %ls in %ls at %ls:%u; aborting\n",
                  expression != nullptr ? expression : L"?", function != nullptr ? function : L"?",
                  file != nullptr ? file : L"?", line);
    std::fflush(stderr);
    std::abort();
}

} // namespace

void InstallFaultTranslator()
{
    _set_se_translator(&translate);
}

void InstallCrashReporting()
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#if defined(_DEBUG) // the release CRT has no reports (the macros expand to nothing)
    for (const int type : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
        _CrtSetReportMode(type, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
    }
#endif
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _set_invalid_parameter_handler(&invalidParameter);
}

#else

void InstallFaultTranslator() {}

void InstallCrashReporting()
{
#if defined(_WIN32)
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
}

#endif

} // namespace verity::app
