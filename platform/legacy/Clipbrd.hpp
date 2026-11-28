// <Clipbrd.hpp> of C++Builder 5: the Clipboard object, as far as the 0.0.28 client uses it (pasting CF_TEXT into
// the chat line with Ctrl+V). The platform's clipboard text is offered as a global memory handle of CF_TEXT bytes,
// as Windows did; in the browser it is the text of the last paste event the page received.
#pragma once
#include <vcl.h> // the VCL core and Win32 names every unit had before this header

#include "verity_legacy_win32.h"

#include <compat/Classes.h>

namespace Clipbrd {

class TClipboard : public Classes::TPersistent {
public:
    void __fastcall Open();
    void __fastcall Close();
    // The data of one clipboard format (CF_TEXT = 1) as a handle for GlobalLock, or null.
    HANDLE __fastcall GetAsHandle(WORD format);
};

TClipboard* __fastcall Clipboard();

} // namespace Clipbrd

using namespace Clipbrd; // NOLINT(google-global-names-in-headers): the VCL opened its namespaces the same way
