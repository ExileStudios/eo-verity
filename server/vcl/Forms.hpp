// <Forms.hpp>: TForm and TApplication for a console server (ADAPTATIONS.md A-FORM, A-APP).
//
// TForm keeps the fields the original reads and writes (Caption, Visible); there is no window. Application
// ->Terminate() stops the event loop; Application->ExeName is the path of a GameServer.exe inside the server's
// root folder, written with '\' separators, so the original code that cuts the folder off it at the last '\' finds
// the root folder on every platform. HandleException is the VCL's: called from inside a catch block, it hands the
// exception to every TApplicationEvents::OnException, or logs it when there is none.
#pragma once

#include <vcl.h>

#include <functional>

namespace Forms {

enum TCloseAction { caNone, caHide, caFree, caMinimize };

class TForm : public TComponent {
public:
    explicit TForm(TComponent* owner = nullptr) : TComponent(owner) {}
    AnsiString Caption;   // NOLINT(misc-non-private-member-variables-in-classes)
    bool Visible = false; // NOLINT(misc-non-private-member-variables-in-classes): a console has no window
};

class TApplication : public TComponent {
public:
    void Terminate();
    void HandleException(TObject* sender);
    bool Terminated = false; // NOLINT(misc-non-private-member-variables-in-classes)
    AnsiString ExeName;      // NOLINT(misc-non-private-member-variables-in-classes)

    // Port internals: what Terminate() does (the server stops its event loop), and where an exception goes when no
    // TApplicationEvents handles it (the VCL showed a message box).
    std::function<void()> onTerminate;                          // NOLINT(misc-non-private-member-variables-in-classes)
    std::function<void(const AnsiString& message)> onUnhandled; // NOLINT(misc-non-private-member-variables-in-classes)
};

extern TApplication* Application;

} // namespace Forms

using namespace Forms; // NOLINT(google-global-names-in-headers): the VCL did the same
