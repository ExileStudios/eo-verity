// <AppEvnts.hpp> of C++Builder 5: TApplicationEvents. The 0.0.28 client uses only OnException; the 0.3 clients also
// OnActivate and OnDeactivate (the page gaining or losing focus, as the application's own events).
#pragma once
#include <vcl.h> // the VCL core and Win32 names every unit had before this header

#include "Forms.hpp"

#include <compat/Classes.h>

namespace Appevnts {

class TApplicationEvents : public Classes::TComponent {
public:
    explicit TApplicationEvents(Classes::TComponent* owner = nullptr);
    ~TApplicationEvents() override;

    Forms::TExceptionEvent OnException;
    Classes::TNotifyEvent OnActivate;
    Classes::TNotifyEvent OnDeactivate;
};

} // namespace Appevnts

using namespace Appevnts; // NOLINT(google-global-names-in-headers): the VCL opened its namespaces the same way
