// <io.h> as the game units use it (Fileprotection.cpp: access, open, filelength, close on the data files).
//
// Windows has the real header. Elsewhere compat/core's <io.h> gives access() and filelength(); this adds the
// two-argument open(path, flags) the units call, with the path resolved as compat's fopen/access are (Windows
// separators, case-insensitive names: SEMANTICS.md S-PATH). It is a C++ function beside the C library's variadic
// open(), which this header does not declare (<fcntl.h> is not included), so a unit's open() call names it alone.
#pragma once

#include_next <io.h>

#if !defined(_WIN32)
// Opens `path` (after compat::ResolvePath) with the C library's open(); defined in platform/src/legacy/Io.cpp.
int open(const char* path, int flags);
#endif
