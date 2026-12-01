#include <winapi_compat.h>

#include <chrono>
#include <cstring>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace verity::winapi {

void Sleep(DWORD milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

BOOL GetComputerNameA(char* buffer, DWORD* size)
{
#if defined(_WIN32)
    ::DWORD n = *size;
    const BOOL ok = ::GetComputerNameA(buffer, &n) != 0 ? 1 : 0;
    *size = n;
    return ok;
#else
    // Win32 semantics: fails when the name (plus its NUL) does not fit; *size is the length without the NUL.
    char name[256] = {};
    if (gethostname(name, sizeof name - 1) != 0) {
        return 0;
    }
    const std::size_t length = std::strlen(name);
    if (length + 1 > *size) {
        *size = static_cast<DWORD>(length + 1);
        return 0;
    }
    std::memcpy(buffer, name, length + 1);
    *size = static_cast<DWORD>(length);
    return 1;
#endif
}

BOOL GetVolumeInformationA(const char* rootPathName, char* volumeNameBuffer, DWORD volumeNameSize,
                           DWORD* volumeSerialNumber, DWORD* maximumComponentLength, DWORD* fileSystemFlags,
                           char* fileSystemNameBuffer, DWORD fileSystemNameSize)
{
#if defined(_WIN32)
    ::DWORD serial = 0;
    ::DWORD maxComponent = 0;
    ::DWORD flags = 0;
    const BOOL ok = ::GetVolumeInformationA(rootPathName, volumeNameBuffer, volumeNameSize, &serial, &maxComponent,
                                            &flags, fileSystemNameBuffer, fileSystemNameSize) != 0
                        ? 1
                        : 0;
    if (ok != 0) {
        *volumeSerialNumber = serial;
        *maximumComponentLength = maxComponent;
        *fileSystemFlags = flags;
    }
    return ok;
#else
    (void)rootPathName;
    (void)volumeNameBuffer;
    (void)volumeNameSize;
    (void)maximumComponentLength;
    (void)fileSystemFlags;
    (void)fileSystemNameBuffer;
    (void)fileSystemNameSize;
    *volumeSerialNumber = 0; // defined instead of the caller's uninitialized local (licence check only)
    return 0;
#endif
}

} // namespace verity::winapi
