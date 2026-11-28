// The two-argument open() of the game units' <io.h> on POSIX (platform/legacy/io.h).
#if !defined(_WIN32)
#include <compat/Paths.h>

#include <fcntl.h>

int open(const char* path, int flags)
{
    return ::open(compat::ResolvePath(path).c_str(), flags, 0);
}
#endif
