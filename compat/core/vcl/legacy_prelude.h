// Force-included into every legacy (ported C++Builder 5) unit, on every compiler.
//
// 1. <vcl.h> and every standard header the legacy units use are included first, so the macros below can only
//    touch the units' own text, never a standard header.
// 2. rand() and srand() become the Borland RTL's (BorlandRandom.h): the C library's generator differs on every
//    platform, the RTL's is the one the original ran (SEMANTICS.md S-RAND).
// 3. On POSIX, fopen/remove/access go through compat::ResolvePath, as the units pass Windows paths
//    (".\\logs\\boot.log") and rely on case-insensitive names (SEMANTICS.md S-PATH).
// 4. With VERITY_LEGACY_STDIO (the server's units), fprintf and fclose take a null stream as BCB5's RTL did
//    (compat/Stdio.h, ADAPTATIONS.md A-STDIO): the units never check what fopen returns.
#pragma once

#include <vcl.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <iostream>
#include <list>
#include <map>
#include <queue>
#include <stack>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include <compat/BorlandRandom.h>
#include <compat/Paths.h>
#include <compat/Stdio.h>

#define rand() compat::borland::Rand()
#define srand(seed) compat::borland::Srand(seed)

#if !defined(_WIN32)
// <filesystem> declares a two-argument remove(), which the remove(path) macro below would break in any file of the
// same build (the server's tests among them) that includes it after this prelude. The one-argument members
// std::list::remove and std::forward_list::remove would break the same way: libc++ (macOS) includes <forward_list>
// from headers libstdc++ keeps it out of.
#include <filesystem>
#include <forward_list>
#include <list>
#include <unistd.h>
#define fopen(path, mode) compat::PathFopen(path, mode)
#define remove(path) compat::PathRemove(path)
#define access(path, mode) compat::PathAccess(path, mode)
#endif

#if defined(VERITY_LEGACY_STDIO)
#define fprintf compat::LegacyFprintf
#define fclose compat::LegacyFclose
#endif
