// <vcl.h> for the original C++Builder 5 sources: the compat stand-ins for the VCL core, the Borland keywords as
// no-ops, and the namespaces the VCL opened for its users. Only legacy (ported) units include this; new code uses
// the <compat/...> headers directly.
#pragma once

#include <compat/AnsiString.h>
#include <compat/BorlandRandom.h>
#include <compat/Classes.h>
#include <compat/SysUtils.h>
#include <compat/Thread.h>
#include <compat/X87.h>

#include <cstdint>

// Borland calling-convention and RTTI keywords: no effect on behaviour (ADAPTATIONS.md A-FASTCALL). MinGW's <_mingw.h>
// (already in through <cstdint>) defines __fastcall as the i686 calling convention; it gets the same no-op here.
#if defined(__fastcall)
#undef __fastcall
#endif
#define __fastcall
#define __published public
#define PACKAGE
#define _RTLENTRY

// Windows types the VCL brought in through windows.h. Same widths as Win32.
#if defined(_WIN32)
typedef unsigned long DWORD; // NOLINT(modernize-use-using): matches windows.h exactly
#else
typedef std::uint32_t DWORD; // NOLINT(modernize-use-using)
#endif

using namespace System;   // NOLINT(google-global-names-in-headers): the VCL did the same
using namespace Sysutils; // NOLINT(google-global-names-in-headers)
using namespace Classes;  // NOLINT(google-global-names-in-headers)

// The rest of what C++Builder's <vcl.h> pulled in (Forms, Dialogs, the Windows API) depends on the program: each
// consumer puts its own <vcl_extra.h> on the legacy include path.
#if __has_include(<vcl_extra.h>)
#include <vcl_extra.h>
#endif
