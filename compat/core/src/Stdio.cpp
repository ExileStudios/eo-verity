#include <compat/Stdio.h>

#include <compat/SysUtils.h>

#include <cstdarg>
#include <cstdio>

namespace compat {

int LegacyFprintf(std::FILE* stream, const char* format, ...)
{
    if (stream == nullptr) {
        throw Sysutils::EAccessViolation(System::AnsiString("Access violation: fprintf to a null stream"));
    }
    va_list args{};
    va_start(args, format);
    const int written = std::vfprintf(stream, format, args);
    va_end(args);
    return written;
}

int LegacyFclose(std::FILE* stream)
{
    if (stream == nullptr) {
        return EOF;
    }
    return std::fclose(stream);
}

} // namespace compat
