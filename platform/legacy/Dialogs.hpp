// <Dialogs.hpp> of C++Builder 5: MessageDlg, as the clients use it: 0.0.28's file-check failure box (OK) and 0.3.29K's
// (Abort, Ignore), shown before the game starts.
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
inline constexpr TModalResult mrAbort = 3;
inline constexpr TModalResult mrRetry = 4;
inline constexpr TModalResult mrIgnore = 5;
inline constexpr TModalResult mrYes = 6;
inline constexpr TModalResult mrNo = 7;
inline constexpr TModalResult mrAll = 8;
inline constexpr TModalResult mrNoToAll = 9;
inline constexpr TModalResult mrYesToAll = 10;

// Shows the message with the set's buttons, in the VCL's order (Yes, No, OK, Cancel, Abort, Retry, Ignore, All, No to
// All, Yes to All), and waits for one; returns that button's modal result. Enter presses the VCL's default button (OK,
// else Yes, else Retry), Esc its cancel button (Cancel, else No, else OK) when the box has it. Help is not shown: the
// clients have no help file. Natively, where no box is shown, the default button answers, else the first.
int __fastcall MessageDlg(const AnsiString& message, TMsgDlgType type, TMsgDlgButtons buttons, int help_context);

} // namespace Dialogs

using namespace Dialogs; // NOLINT(google-global-names-in-headers): the VCL opened its namespaces the same way
