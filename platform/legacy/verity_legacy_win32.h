// The subset of the Win32 API the 0.0.28 client calls, with the original names and types.
//
// No real <windows.h> reaches the game units on any build: these declarations are the whole Windows the game
// sees, and platform/src/legacy implements them on the platform backends (docs/client/ADAPTATIONS.md lists each).
// Widths match Win32 (DWORD, LONG and UINT are 32 bits) on every target.
#pragma once

#include <compat/AnsiString.h>

#include <cstddef>
#include <cstdint>

#if !defined(_MSC_VER)
#define __stdcall
#define __cdecl
#endif
#define WINAPI __stdcall
#define CALLBACK __stdcall

#if !defined(_WIN32)
#define MAX_PATH 260
#elif !defined(MAX_PATH)
#define MAX_PATH 260
#endif

typedef std::uint8_t BYTE;  // NOLINT(modernize-use-using): the Win32 spelling
typedef std::uint16_t WORD; // NOLINT(modernize-use-using)
typedef unsigned int UINT;  // NOLINT(modernize-use-using)
typedef int BOOL;           // NOLINT(modernize-use-using)
typedef std::int32_t LONG;  // NOLINT(modernize-use-using)
#if UINTPTR_MAX == 0xFFFFFFFFU
// Win32's own 32-bit types, so a callback the original declared with unsigned long (the 0.3 clients' MMTimerProc)
// is the type a DWORD_PTR one is.
typedef unsigned long DWORD_PTR; // NOLINT(modernize-use-using)
typedef unsigned int UINT_PTR;   // NOLINT(modernize-use-using)
typedef int INT_PTR;             // NOLINT(modernize-use-using)
#else
// Win64's: integers as wide as a pointer. INT_PTR is the type Microsoft's 64-bit porting rules put where Win32 code
// kept a pointer in an int (the 0.3.29K units' 64-bit adaptations, docs/client/ADAPTATIONS.md).
typedef std::uintptr_t DWORD_PTR; // NOLINT(modernize-use-using)
typedef std::uintptr_t UINT_PTR;  // NOLINT(modernize-use-using)
typedef std::intptr_t INT_PTR;    // NOLINT(modernize-use-using)
#endif
typedef char* LPSTR;        // NOLINT(modernize-use-using)
typedef const char* LPCSTR; // NOLINT(modernize-use-using)
typedef void* LPVOID;       // NOLINT(modernize-use-using)
typedef wchar_t WCHAR;      // NOLINT(modernize-use-using)
typedef DWORD COLORREF;     // NOLINT(modernize-use-using)
typedef LONG HRESULT;       // NOLINT(modernize-use-using)

// Handles. The original was built with NO_STRICT (Endless.bpr USERDEFINES), under which windows.h makes every
// handle type a plain `void *` and the code mixes them freely (a clipboard handle kept in a `void *`, 0 assigned to
// an HDC). The platform keeps its own objects behind these handles; the ones the game keeps in an int (HMODULE, HMENU,
// HGLOBAL, HDC) are small numbers naming them in a table, not their addresses (platform/src/legacy/HandleTable.h).
typedef void* HANDLE;     // NOLINT(modernize-use-using): the Win32 spelling
typedef HANDLE HMODULE;   // NOLINT(modernize-use-using)
typedef HANDLE HINSTANCE; // NOLINT(modernize-use-using)
typedef HANDLE HDC;       // NOLINT(modernize-use-using)
typedef HANDLE HGDIOBJ;   // NOLINT(modernize-use-using)
typedef HANDLE HBITMAP;   // NOLINT(modernize-use-using)
typedef HANDLE HWND;      // NOLINT(modernize-use-using)
typedef HANDLE HGLOBAL;   // NOLINT(modernize-use-using)
typedef HANDLE HKEY;      // NOLINT(modernize-use-using)

// The original's Win32 data model is ILP32 (SEMANTICS.md #21). The game keeps handles in int, which hold on any pointer
// width as table numbers (above), and the few real addresses it keeps so are INT_PTR (0.3.29K's A036 to A039); int,
// DWORD and LONG are 32 bits on every target. `long` is 32 bits on Win32 and wasm32 and 64 on an LP64 target (macOS,
// Linux): the 0.0.28 units declare none, and each of the 0.3.29K units' is in SEMANTICS.md #21.
static_assert(sizeof(int) == 4, "int is 32 bits in the original");
static_assert(sizeof(DWORD) == 4 && sizeof(LONG) == 4 && sizeof(WORD) == 2, "Win32 type widths");

// Win32's own spelling, `typedef struct _GUID {...} GUID`: clang-cl declares struct _GUID itself (for __uuidof), and
// the 0.3 units name both.
struct _GUID { // NOLINT(bugprone-reserved-identifier): the Win32 name
    DWORD Data1;
    WORD Data2;
    WORD Data3;
    BYTE Data4[8];
};
typedef _GUID GUID; // NOLINT(modernize-use-using)
inline bool operator==(const GUID& a, const GUID& b)
{
    if (a.Data1 != b.Data1 || a.Data2 != b.Data2 || a.Data3 != b.Data3)
        return false;
    for (int i = 0; i < 8; ++i)
        if (a.Data4[i] != b.Data4[i])
            return false;
    return true;
}

struct RECT {
    LONG left;
    LONG top;
    LONG right;
    LONG bottom;
};

struct POINT {
    LONG x;
    LONG y;
};

namespace Windows {

// VCL's Windows::TRect: a RECT with constructors. The default constructor leaves the fields as they were, as the
// original's did (SEMANTICS.md #8).
struct TRect : RECT {
    TRect() = default;
    TRect(int left_, int top_, int right_, int bottom_) : RECT{left_, top_, right_, bottom_} {}
    TRect(const RECT& r) : RECT(r) {} // NOLINT(google-explicit-constructor): VCL conversion
    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
};

// VCL's Windows::TPoint: a POINT with constructors.
struct TPoint : POINT {
    TPoint() = default;
    TPoint(int x_, int y_) : POINT{x_, y_} {}
    TPoint(const POINT& p) : POINT(p) {} // NOLINT(google-explicit-constructor): VCL conversion
};

} // namespace Windows

using Windows::TPoint; // NOLINT(google-global-names-in-headers): VCL headers did the same
using Windows::TRect;  // NOLINT(google-global-names-in-headers)

// Colours (wingdi.h).
#define RGB(r, g, b) ((COLORREF)(((BYTE)(r) | ((WORD)((BYTE)(g)) << 8)) | (((DWORD)(BYTE)(b)) << 16)))
#define GetRValue(rgb) ((BYTE)(rgb))
#define GetGValue(rgb) ((BYTE)(((WORD)(rgb)) >> 8))
#define GetBValue(rgb) ((BYTE)((rgb) >> 16))

// Constants with their Win32 values.
#define SRCCOPY ((DWORD)0x00CC0020)
#define CP_ACP 0
#define MB_PRECOMPOSED 0x00000001
#define HKEY_CURRENT_USER ((HKEY)0x80000001U)
#define SW_SHOWNORMAL 1
#define SW_SHOWMAXIMIZED 3
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_SNAPSHOT 0x2C
#define TIME_PERIODIC 0x0001
#define CLSCTX_INPROC 0x3
#define ERROR_ALREADY_EXISTS 183
#define ERROR_BAD_EXE_FORMAT 193

// kernel32
HMODULE LoadLibraryA(LPCSTR file_name);
BOOL FreeLibrary(HMODULE module);
void Sleep(DWORD milliseconds);
BOOL CloseHandle(HANDLE object);
HANDLE CreateMutexA(void* attributes, BOOL initial_owner, LPCSTR name);
BOOL ReleaseMutex(HANDLE mutex);
DWORD GetLastError();
BOOL GetVolumeInformationA(LPCSTR root, LPSTR volume_name, DWORD volume_name_size, DWORD* serial_number,
                           DWORD* max_component_length, DWORD* file_system_flags, LPSTR file_system_name,
                           DWORD file_system_name_size);
BOOL GetComputerNameA(LPSTR buffer, DWORD* size);
DWORD GetCurrentDirectoryA(DWORD buffer_length, LPSTR buffer);
int MultiByteToWideChar(UINT code_page, DWORD flags, LPCSTR multi_byte, int multi_byte_length, WCHAR* wide,
                        int wide_length);
LPVOID GlobalLock(HANDLE memory);
BOOL GlobalUnlock(HANDLE memory);

// user32 / shell32
BOOL SetCursorPos(int x, int y);
short GetAsyncKeyState(int virtual_key);
HINSTANCE ShellExecuteA(HWND window, LPCSTR operation, LPCSTR file, LPCSTR parameters, LPCSTR directory, int show);

// gdi32 / msimg32
HDC CreateCompatibleDC(HDC dc);
BOOL DeleteDC(HDC dc);
HGDIOBJ SelectObject(HDC dc, HGDIOBJ object);
BOOL BitBlt(HDC dest, int x, int y, int width, int height, HDC source, int source_x, int source_y, DWORD rop);
BOOL TransparentBlt(HDC dest, int x, int y, int width, int height, HDC source, int source_x, int source_y,
                    int source_width, int source_height, UINT transparent_colour);

// winmm: the multimedia timer (docs/client/ARCHITECTURE.md, "Execution model").
typedef void(__stdcall* LPTIMECALLBACK)(UINT timer_id, UINT message, DWORD_PTR user, DWORD_PTR reserved1,
                                        DWORD_PTR reserved2); // NOLINT(modernize-use-using)
UINT timeSetEvent(UINT delay, UINT resolution, LPTIMECALLBACK callback, DWORD_PTR user, UINT event_type);
UINT timeKillEvent(UINT timer_id);

// ole32
HRESULT CoInitialize(LPVOID reserved);
void CoUninitialize();
HRESULT CoCreateInstance(const GUID& class_id, void* outer, DWORD context, const GUID& interface_id, void** object);
