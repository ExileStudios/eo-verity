// The Win32 <multimon.h> the 0.3.29K units include for the monitor calls (its xMonitorFromWindow/xGetMonitorInfo
// stubs). The page has one screen: every window is on it, and it is the primary one.
#pragma once
#include "verity_legacy_win32.h"

#define MONITOR_DEFAULTTONULL 0x00000000
#define MONITOR_DEFAULTTOPRIMARY 0x00000001
#define MONITOR_DEFAULTTONEAREST 0x00000002
#define MONITORINFOF_PRIMARY 0x00000001

typedef HANDLE HMONITOR; // NOLINT(modernize-use-using): the Win32 spelling

struct tagMONITORINFO {
    DWORD cbSize;
    RECT rcMonitor;
    RECT rcWork;
    DWORD dwFlags;
};
typedef tagMONITORINFO MONITORINFO; // NOLINT(modernize-use-using)

// The one monitor's handle: not null, and never dereferenced.
inline HMONITOR xMonitorFromWindow(HWND window, DWORD flags)
{
    (void)window;
    (void)flags;
    return reinterpret_cast<HMONITOR>(static_cast<std::uintptr_t>(1));
}

// The virtual 640 x 500 desktop (TScreen), primary.
inline BOOL xGetMonitorInfo(HMONITOR monitor, tagMONITORINFO* info)
{
    if (!monitor || !info || info->cbSize < sizeof(tagMONITORINFO))
        return 0;
    info->rcMonitor = RECT{0, 0, 640, 500};
    info->rcWork = info->rcMonitor;
    info->dwFlags = MONITORINFOF_PRIMARY;
    return 1;
}
