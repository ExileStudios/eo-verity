// What the 0.3.29K units use of Win32 and the VCL beyond the 0.0.28 client's, force-included in every 0.3 unit
// after compat's legacy prelude (client/CMakeLists.txt). The 0.0.28 units never see it.
//
// Most of it is the window's system menu: K adds Size, Widget, Minimap and Game submenus to the title-bar menu and
// handles their WM_SYSCOMMAND in TMainForm. The menus here are tables the page can read and act on
// (verity::legacy::SystemMenu, platform/src/legacy-0.3/Legacy03.cpp); nothing draws them.
#pragma once

#include <vcl.h> // the VCL core and the Win32 types the stand-in below builds on

#include "verity_legacy_win32.h"

#include <ctime>
#include <string>
#include <type_traits>
#include <vector>

// <stdlib.h>'s min and max, which BCB5 defined as templates for C++ units.
template <class T> inline const T& min(const T& a, const T& b)
{
    return b < a ? b : a;
}
template <class T> inline const T& max(const T& a, const T& b)
{
    return a < b ? b : a;
}

// --- menus ------------------------------------------------------------------------------------------------------
// A plain handle, as NO_STRICT made every handle type (verity_legacy_win32.h). K passes a submenu to InsertMenuA as
// `(unsigned int)scale_menu`, so an HMENU is a small number naming a menu in the platform's table, never an address
// (SEMANTICS.md #21).
typedef HANDLE HMENU; // NOLINT(modernize-use-using): the Win32 spelling

#define MF_BYCOMMAND 0x00000000
#define MF_UNCHECKED 0x00000000
#define MF_STRING 0x00000000
#define MF_CHECKED 0x00000008
#define MF_POPUP 0x00000010
#define MF_BYPOSITION 0x00000400
#define MF_SEPARATOR 0x00000800

HMENU CreatePopupMenu();
// The window's own menu (one per program here: the game has one window).
HMENU GetSystemMenu(HWND window, BOOL revert);
// `item` is the command id, or the submenu (an HMENU as an integer) with MF_POPUP.
BOOL InsertMenuA(HMENU menu, UINT position, UINT flags, UINT_PTR item, LPCSTR text);
DWORD CheckMenuItem(HMENU menu, UINT item, UINT check);
BOOL CheckMenuRadioItem(HMENU menu, UINT first, UINT last, UINT check, UINT flags);

namespace verity::legacy {

struct MenuItem {
    UINT id = 0;      // the command id, 0 for a separator or a submenu
    std::string text; // empty for a separator
    bool checked = false;
    bool radio = false; // checked as one of a group (CheckMenuRadioItem)
    HMENU submenu = nullptr;
};

// The items of a menu, in order (the system menu: GetSystemMenu's).
const std::vector<MenuItem>& MenuItems(HMENU menu);

// Bumped by every change to any menu (an item inserted, checked or unchecked), so a reader knows to read again.
unsigned MenuRevision();

// The system menu as the page shows it: JSON, a list of items, each {"id", "text", "checked", "radio"} for a command,
// {"text", "items": [...]} for a submenu, or {"separator": true}.
std::string SystemMenuJson();

// The main form gets WM_SYSCOMMAND with this command id, as Windows sent it when the player picked a window-menu item.
void SendSystemCommand(UINT command);

} // namespace verity::legacy

// --- messages ---------------------------------------------------------------------------------------------------
#define WM_SYSCOMMAND 0x0112

struct TMessage {
    unsigned int Msg;
    int WParam;
    int LParam;
    int Result;
};
using PMessage = TMessage*;

struct TWMSysCommand {
    unsigned int Msg;
    int CmdType; // the menu item's command id
    short XPos;
    short YPos;
    int Result;
};

// C++Builder's message map (sysmac.h): a form's Dispatch with a case per handled message, then its base class's.
#define BEGIN_MESSAGE_MAP                                                                                              \
    virtual void __fastcall Dispatch(void* Message)                                                                    \
    {                                                                                                                  \
        switch (static_cast<PMessage>(Message)->Msg) {
#define VCL_MESSAGE_HANDLER(msg, type, method)                                                                         \
    case msg:                                                                                                          \
        method(*static_cast<type*>(Message));                                                                          \
        break;
#define END_MESSAGE_MAP(base)                                                                                          \
    default:                                                                                                           \
        base::Dispatch(Message);                                                                                       \
        break;                                                                                                         \
        }                                                                                                              \
        }

// --- the rest ---------------------------------------------------------------------------------------------------
#ifndef CF_TEXT
#define CF_TEXT 1
#endif

// TClientSocket's VCL ancestor, whose Close the units call through a cast.
namespace Scktcomp {
class TClientSocket;
}
using TAbstractSocket = Scktcomp::TClientSocket;

// The units open their graphics libraries as resource-only data files (flags 35); the platform's LoadLibraryA does
// nothing else.
inline HMODULE LoadLibraryExA(LPCSTR file_name, HANDLE file, DWORD flags)
{
    (void)file;
    (void)flags;
    return LoadLibraryA(file_name);
}

#if !defined(_WIN32)
// K declares the serial, the name length and the volume flags as `unsigned long`, which is Win32's DWORD. On wasm32
// DWORD is std::uint32_t, the same 32 bits under another type, so these take the units' pointers and pass them on. On
// an LP64 target `unsigned long` is 64 bits: it gets the DWORD zero-extended, and `String(serial)` prints the same
// digits.
inline BOOL GetVolumeInformationA(LPCSTR root, LPSTR volume_name, DWORD volume_name_size, unsigned long* serial_number,
                                  unsigned long* max_component_length, unsigned long* file_system_flags,
                                  LPSTR file_system_name, DWORD file_system_name_size)
{
    DWORD serial = 0;
    DWORD length = 0;
    DWORD flags = 0;
    const BOOL result =
        GetVolumeInformationA(root, volume_name, volume_name_size, serial_number ? &serial : nullptr,
                              max_component_length ? &length : nullptr, file_system_flags ? &flags : nullptr,
                              file_system_name, file_system_name_size);
    if (serial_number)
        *serial_number = serial;
    if (max_component_length)
        *max_component_length = length;
    if (file_system_flags)
        *file_system_flags = flags;
    return result;
}

inline BOOL GetComputerNameA(LPSTR buffer, unsigned long* size)
{
    DWORD length = size ? static_cast<DWORD>(*size) : 0;
    const BOOL result = GetComputerNameA(buffer, size ? &length : nullptr);
    if (size)
        *size = length;
    return result;
}
#endif

COLORREF SetPixel(HDC dc, int x, int y, COLORREF color);

// The window's own DC, which K draws on only when its window is off the primary monitor (never, multimon.h): the
// page shows the primary surface, so there is no window DC, and a copy to none does nothing.
#define COLORONCOLOR 3
inline HDC GetDC(HWND window)
{
    (void)window;
    return nullptr;
}
inline int ReleaseDC(HWND window, HDC dc)
{
    (void)window;
    return dc ? 1 : 0;
}
inline int SetStretchBltMode(HDC dc, int mode)
{
    (void)mode;
    return dc ? COLORONCOLOR : 0;
}
BOOL StretchBlt(HDC dest, int x, int y, int width, int height, HDC source, int source_x, int source_y, int source_width,
                int source_height, DWORD rop);

// TForm's VCL ancestor, through which the units close the form.
namespace Forms {
class TForm;
}
using TCustomForm = Forms::TForm;

// BCB5's time_t is a long: the units keep times in longs and pass their address to time().
// (A template, so that on a target whose time_t is a long this is no second time(long *).)
template <class Long, std::enable_if_t<std::is_same_v<Long, long> && !std::is_same_v<Long, time_t>, int> = 0>
inline long time(Long* seconds)
{
    const long now = static_cast<long>(time(static_cast<time_t*>(nullptr)));
    if (seconds)
        *seconds = now;
    return now;
}

// BCB5's clock() counts milliseconds since the program started (CLOCKS_PER_SEC 1000), and K times its waits with it
// as milliseconds: the account form's 120 s reply wait, the boss bar's 5 s and the popup's 1.5 s. Emscripten's and
// glibc's clock() count microseconds (CLOCKS_PER_SEC 1000000), which made those waits last a thousandth as long, so
// here it is the program clock's milliseconds (ADAPTATIONS.md, "BCB5's clock()"). <ctime> is in above, so no later
// declaration of clock meets the macro. BCB5's clock_t is a 32-bit long: the count wraps after 2^31 ms (24.8 days),
// and K's `clock() - start`, with its start kept in an int, wraps with it. So the result is a LONG on every target,
// not the C library's clock_t, which is 64 bits on LP64 (macOS, Linux x86-64): there the difference would not wrap,
// and every wait started after the 2^31st ms (its start truncated to a negative int) would end at once.
LONG VerityLegacyClock();
#define clock() VerityLegacyClock()
#undef CLOCKS_PER_SEC
#define CLOCKS_PER_SEC 1000
