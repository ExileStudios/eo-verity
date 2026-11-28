// opendir/readdir/closedir over FindFirstFileA for MSVC builds.
#include "../vcl/msvc/dirent.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstring>
#include <string>

struct DIR {
    HANDLE handle = INVALID_HANDLE_VALUE;
    WIN32_FIND_DATAA data{};
    bool first = true;
    dirent entry{};
};

DIR* opendir(const char* name)
{
    if (name == nullptr) {
        return nullptr;
    }
    std::string pattern(name);
    if (!pattern.empty() && pattern.back() != '/' && pattern.back() != '\\') {
        pattern += '\\';
    }
    pattern += '*';
    auto* dir = new DIR;
    dir->handle = FindFirstFileA(pattern.c_str(), &dir->data);
    if (dir->handle == INVALID_HANDLE_VALUE) {
        delete dir;
        return nullptr;
    }
    return dir;
}

dirent* readdir(DIR* dir)
{
    if (dir == nullptr) {
        return nullptr;
    }
    if (!dir->first && FindNextFileA(dir->handle, &dir->data) == 0) {
        return nullptr;
    }
    dir->first = false;
    strncpy_s(dir->entry.d_name, sizeof dir->entry.d_name, dir->data.cFileName, _TRUNCATE);
    return &dir->entry;
}

int closedir(DIR* dir)
{
    if (dir == nullptr) {
        return -1;
    }
    FindClose(dir->handle);
    delete dir;
    return 0;
}
