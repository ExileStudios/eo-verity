// <AppEvnts.hpp>: TApplicationEvents. Its OnException receives every exception a handler lets out, as the VCL's
// Application.HandleException delivered it (Forms.hpp; ADAPTATIONS.md A-APP).
#pragma once

#include <vcl.h>

#include <functional>
#include <vector>

namespace Appevnts {

using TExceptionEvent = std::function<void(TObject* sender, Sysutils::Exception* e)>;

class TApplicationEvents : public TComponent {
public:
    explicit TApplicationEvents(TComponent* owner = nullptr);
    ~TApplicationEvents() override;
    TExceptionEvent OnException; // NOLINT(misc-non-private-member-variables-in-classes)

    // Port internals: every live instance, in creation order.
    static const std::vector<TApplicationEvents*>& all();
};

} // namespace Appevnts

using namespace Appevnts; // NOLINT(google-global-names-in-headers): the VCL did the same
