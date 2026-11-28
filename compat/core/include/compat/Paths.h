// Path handling for code written for Windows: backslash separators and case-insensitive names.
//
// On Windows a path is used as given. Elsewhere, '\' becomes '/', and a path that does not exist as written is
// matched component by component without regard to case (the data folders of a Windows install are often mixed
// case). SEMANTICS.md S-PATH.
#pragma once

#include <cstdio>
#include <string>

namespace compat {

// The path to hand to the operating system for `path` as the original code wrote it.
std::string ResolvePath(const std::string& path);

// fopen / remove / access with ResolvePath applied (the POSIX build of the game code calls these).
std::FILE* PathFopen(const char* path, const char* mode);
int PathRemove(const char* path);
int PathAccess(const char* path, int mode);

} // namespace compat
