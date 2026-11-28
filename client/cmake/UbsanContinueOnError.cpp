// The three "continue on error" hooks the MSVC toolset's i386 UBSan runtime (clang_rt.ubsan_standalone-i386.lib)
// calls but does not define: they live in its ASan runtime, which the UBSan-only native build does not link
// (tools/client/ClientBuild.cpp explains why). Linked only into sanitizer builds' executables.
//
// The build stops at the first finding (-fno-sanitize-recover=all), so the runtime never continues; its report goes
// to stderr without a stack trace (the runtime's own symbolizer is in the ASan DLL).
#include <cstdio>

namespace __sanitizer {
struct StackTrace;
} // namespace __sanitizer

namespace __coe_win {

bool ContinueOnError()
{
    return false;
}

void PrintStack(const __sanitizer::StackTrace*) {}

void RawWrite(const char* text)
{
    std::fputs(text, stderr);
}

} // namespace __coe_win
