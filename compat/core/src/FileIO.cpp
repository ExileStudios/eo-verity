// FileOpen / FileSeek / FileRead / FileWrite / FileClose: integer handles over std::FILE, -1 on failure like the
// Win32 INVALID_HANDLE_VALUE the VCL returned.
#include <compat/Paths.h>
#include <compat/SysUtils.h>
#include <compat/TestHooks.h>

#include <cstdio>
#include <filesystem>
#include <map>
#include <mutex>

namespace Sysutils {

namespace {

constexpr int kFirstHandle = 3;
constexpr unsigned int kAccessMask = 3U;

struct HandleTable {
    std::mutex mutex;
    std::map<int, std::FILE*> files;
    int next = kFirstHandle;
};

HandleTable& table()
{
    static HandleTable t;
    return t;
}

int store(std::FILE* f)
{
    if (f == nullptr) {
        return -1;
    }
    auto& t = table();
    const std::lock_guard<std::mutex> lock(t.mutex);
    const int h = t.next++;
    t.files[h] = f;
    return h;
}

std::FILE* lookup(int handle)
{
    auto& t = table();
    const std::lock_guard<std::mutex> lock(t.mutex);
    const auto it = t.files.find(handle);
    return it == t.files.end() ? nullptr : it->second;
}

} // namespace

int FileOpen(const AnsiString& fileName, unsigned int mode)
{
#if defined(VERITY_TEST_HOOKS)
    compat::test::FileOpening(fileName.c_str());
#endif
    const unsigned int access = mode & kAccessMask;
    const char* m = access == fmOpenRead ? "rb" : "r+b";
    return store(compat::PathFopen(fileName.c_str(), m));
}

int FileCreate(const AnsiString& fileName)
{
    return store(compat::PathFopen(fileName.c_str(), "w+b"));
}

int FileSeek(int handle, int offset, int origin)
{
    std::FILE* f = lookup(handle);
    if (f == nullptr) {
        return -1;
    }
    const int whence = origin == 0 ? SEEK_SET : (origin == 1 ? SEEK_CUR : SEEK_END);
    if (std::fseek(f, offset, whence) != 0) {
        return -1;
    }
    return static_cast<int>(std::ftell(f));
}

int FileRead(int handle, void* buffer, unsigned int count)
{
    std::FILE* f = lookup(handle);
    if (f == nullptr) {
        return -1;
    }
    return static_cast<int>(std::fread(buffer, 1, count, f));
}

int FileWrite(int handle, const void* buffer, unsigned int count)
{
    std::FILE* f = lookup(handle);
    if (f == nullptr) {
        return -1;
    }
    return static_cast<int>(std::fwrite(buffer, 1, count, f));
}

void FileClose(int handle)
{
    auto& t = table();
    std::FILE* f = nullptr;
    {
        const std::lock_guard<std::mutex> lock(t.mutex);
        const auto it = t.files.find(handle);
        if (it == t.files.end()) {
            return;
        }
        f = it->second;
        t.files.erase(it);
    }
    std::fclose(f);
}

bool FileExists(const AnsiString& fileName)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(compat::ResolvePath(fileName.str()), ec);
}

} // namespace Sysutils
