// The client's part of <vcl.h>: compat/core's <vcl.h> includes this file last. C++Builder 5's <vcl.h> brought in
// Windows, Graphics, Controls, Forms and Dialogs for every unit; these are the client's stand-ins for them, plus
// the System types and Borland project macros the client's units use.
#pragma once

#include "sysset.h"
#include "verity_legacy_win32.h"

namespace System {
using Byte = unsigned char;    // Pascal Byte
using Word = unsigned short;   // Pascal Word
using Integer = int;           // Pascal Integer
using Cardinal = unsigned int; // Pascal Cardinal
using LongInt = int;           // Pascal LongInt
using SmallInt = short;        // Pascal SmallInt
using ShortInt = signed char;  // Pascal ShortInt
} // namespace System

#include <string>
#if defined(_WIN32)
#include <io.h>
#endif

// BCB5's standard library put string in the global namespace for the units (Ctrl_social.cpp writes `string`), and
// its <vcl.h> made the RTL's access() visible without <io.h> on Windows (POSIX gets it from compat's prelude).
using std::string; // NOLINT(google-global-names-in-headers)

#include "Controls.hpp"
#include "Dialogs.hpp"
#include "Forms.hpp"
#include "Graphics.hpp"

// Project-file macros (C++Builder's sysmac.h): they listed the units, objects and resources of the project for
// the IDE and the linker. The build lists them in CMake instead, so they expand to nothing.
#define USEUNIT(file_name)
#define USEOBJ(file_name)
#define USERES(file_name)
#define USELIB(file_name)
// USEFORM declared the form class and its global pointer, which is how the project file can name TMainForm without
// including its header; here it also declares the form's CreateFormOf, which verity-clientdev dfm2cpp generates. The
// client's form is declared `struct TMainForm`, and the class key must match it (it is part of the MSVC-ABI symbol
// names).
#define USEFORM(file_name, form_name)                                                                                  \
    struct T##form_name;                                                                                               \
    extern T##form_name* form_name;                                                                                    \
    void CreateFormOf(Forms::TApplication& application, T##form_name** reference);
#define USEFORMNS(file_name, unit_name, form_name)

// WinMain is the program's entry: the platform's main() calls it (platform/src/legacy/Entry.cpp).
int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous_instance, LPSTR command_line, int show_command);
