// SEMANTICS.md S-AV: on Windows, a hardware fault in the game code becomes the VCL exception BCB5 raised for it, so
// the same catch blocks and Application->HandleException (logs/error.log) see it and the server keeps running.
#pragma once

namespace verity::app {

// Installs the translator for the calling thread (the main thread, and every TThread through its start hook).
// Does nothing on other platforms (there each fault site is an A-AV hunk, ADAPTATIONS.md).
void InstallFaultTranslator();

// A crash logs and exits; it never opens a window (the server runs unattended, often on someone's desktop).
// Windows: SetErrorMode suppresses the system's fault and critical-error boxes; the debug CRT's assertion, error and
// warning reports (the MSVC STL's debug-iterator checks among them) go to stderr instead of a dialog; the STL's checks
// then end in abort() (_MSVC_STL_USE_ABORT_AS_DOOM_FUNCTION, the root CMakeLists.txt) and the CRT's parameter checks
// in a handler that prints what it knows and aborts; abort() shows no message box and no WER dialog. The process
// exits with code 3. Elsewhere nothing opens dialogs. Call it first in main().
void InstallCrashReporting();

} // namespace verity::app
