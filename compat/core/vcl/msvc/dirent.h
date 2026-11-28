// <dirent.h> for MSVC, which has none (Borland and MinGW ship one). Entries come in the order FindNextFile gives,
// which is the order the original saw on NTFS.
#pragma once

struct dirent {
    char d_name[260]; // NOLINT(cppcoreguidelines-avoid-c-arrays): POSIX layout
};

struct DIR;

DIR* opendir(const char* name);
struct dirent* readdir(DIR* dir);
int closedir(DIR* dir);
