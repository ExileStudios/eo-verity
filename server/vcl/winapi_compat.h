// The Windows API calls of the original server, without windows.h in the legacy units (ADAPTATIONS.md A-WINAPI).
//
// On Windows each forwards to the real call. Elsewhere: Sleep sleeps; GetComputerNameA gives the host name;
// GetVolumeInformationA fails (there is no "c:\") and, unlike Win32, sets the serial it was given to 0 so the
// licence check reads a defined value (SEMANTICS.md S-UNINIT).
#pragma once

#include <vcl.h>

typedef int BOOL; // NOLINT(modernize-use-using): windows.h spelling

namespace verity::winapi {
void Sleep(DWORD milliseconds);
BOOL GetComputerNameA(char* buffer, DWORD* size);
BOOL GetVolumeInformationA(const char* rootPathName, char* volumeNameBuffer, DWORD volumeNameSize,
                           DWORD* volumeSerialNumber, DWORD* maximumComponentLength, DWORD* fileSystemFlags,
                           char* fileSystemNameBuffer, DWORD fileSystemNameSize);
} // namespace verity::winapi

// The global names the legacy units call. New code (which may include windows.h) defines VERITY_NO_WINAPI_GLOBALS.
#if !defined(VERITY_NO_WINAPI_GLOBALS)
inline void Sleep(DWORD milliseconds)
{
    verity::winapi::Sleep(milliseconds);
}
inline BOOL GetComputerNameA(char* buffer, DWORD* size)
{
    return verity::winapi::GetComputerNameA(buffer, size);
}
inline BOOL GetVolumeInformationA(const char* rootPathName, char* volumeNameBuffer, DWORD volumeNameSize,
                                  DWORD* volumeSerialNumber, DWORD* maximumComponentLength, DWORD* fileSystemFlags,
                                  char* fileSystemNameBuffer, DWORD fileSystemNameSize)
{
    return verity::winapi::GetVolumeInformationA(rootPathName, volumeNameBuffer, volumeNameSize, volumeSerialNumber,
                                                 maximumComponentLength, fileSystemFlags, fileSystemNameBuffer,
                                                 fileSystemNameSize);
}
#endif
