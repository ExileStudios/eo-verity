// <Dialogs.hpp> of C++Builder 5: MessageDlg, as far as the 0.0.28 client uses it (the file-check failure box
// shown before the game starts).
#pragma once

#include "sysset.h"

#include <compat/AnsiString.h>

namespace Dialogs {

enum TMsgDlgType { mtWarning, mtError, mtInformation, mtConfirmation, mtCustom };

enum TMsgDlgBtn { mbYes, mbNo, mbOK, mbCancel, mbAbort, mbRetry, mbIgnore, mbAll, mbNoToAll, mbYesToAll, mbHelp };
using TMsgDlgButtons = Set<TMsgDlgBtn, mbYes, mbHelp>;

using TModalResult = int;
inline constexpr TModalResult mrNone = 0;
inline constexpr TModalResult mrOk = 1;
inline constexpr TModalResult mrCancel = 2;

// Shows the message and waits for a button; returns that button's modal result.
int __fastcall MessageDlg(const AnsiString& message, TMsgDlgType type, TMsgDlgButtons buttons, int help_context);

} // namespace Dialogs

using namespace Dialogs; // NOLINT(google-global-names-in-headers): the VCL opened its namespaces the same way
