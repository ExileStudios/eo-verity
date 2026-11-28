// <io.h> of the Borland/Windows RTL on POSIX: access() from <unistd.h>, and filelength().
#pragma once
#include <sys/stat.h>
#include <unistd.h>

// filelength(handle): the size of an open file, or -1.
inline long filelength(int handle)
{
    struct stat st{};
    return fstat(handle, &st) == 0 ? static_cast<long>(st.st_size) : -1L;
}
