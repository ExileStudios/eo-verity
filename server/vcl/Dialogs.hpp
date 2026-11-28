// <Dialogs.hpp>: MessageDlg writes its text to the server log instead of showing a box (ADAPTATIONS.md A-APP).
#pragma once

#include <vcl.h>

#include <functional>

namespace Dialogs {

enum TMsgDlgType { mtWarning, mtError, mtInformation, mtConfirmation, mtCustom };
enum TMsgDlgBtn { mbYes, mbNo, mbOK, mbCancel, mbAbort, mbRetry, mbIgnore, mbAll, mbNoToAll, mbYesToAll, mbHelp };

// The VCL Set<TMsgDlgBtn, ...> with its `<<` to add a button.
class TMsgDlgButtons {
public:
    TMsgDlgButtons& operator<<(TMsgDlgBtn button)
    {
        bits_ |= 1U << static_cast<unsigned>(button);
        return *this;
    }
    unsigned bits() const { return bits_; }

private:
    unsigned bits_ = 0;
};

int MessageDlg(const AnsiString& msg, TMsgDlgType type, TMsgDlgButtons buttons, int helpContext);

// Where MessageDlg text goes (the server installs its logger). Port internals.
void SetMessageDlgSink(std::function<void(TMsgDlgType type, const AnsiString& msg)> sink);

} // namespace Dialogs

using namespace Dialogs; // NOLINT(google-global-names-in-headers): the VCL did the same
