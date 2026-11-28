// <Controls.hpp> of C++Builder 5: TControl, TMouseButton, TCursor, the Mouse object and TShiftState (declared in
// Classes in the VCL), as far as the 0.0.28 client uses them.
#pragma once

#include "Graphics.hpp"
#include "sysset.h"
#include "verity_legacy_win32.h"

#include <compat/Classes.h>
#include <compat/Property.h>

namespace Classes {
enum TShiftStateElement { ssShift, ssAlt, ssCtrl, ssLeft, ssRight, ssMiddle, ssDouble };
using TShiftState = Set<TShiftStateElement, ssShift, ssDouble>;
} // namespace Classes

namespace Controls {

enum TMouseButton { mbLeft, mbRight, mbMiddle };

using TCursor = short;
inline constexpr TCursor crDefault = 0;
inline constexpr TCursor crNone = -1;
inline constexpr TCursor crArrow = -2;

using TMouseEvent =
    std::function<void(System::TObject* sender, TMouseButton button, Classes::TShiftState shift, int x, int y)>;
using TMouseMoveEvent = std::function<void(System::TObject* sender, Classes::TShiftState shift, int x, int y)>;
using TMouseWheelUpDownEvent =
    std::function<void(System::TObject* sender, Classes::TShiftState shift, Windows::TPoint& mouse_pos, bool& handled)>;
using TKeyEvent = std::function<void(System::TObject* sender, unsigned short& key, Classes::TShiftState shift)>;

class TControl : public Classes::TComponent {
public:
    explicit TControl(Classes::TComponent* owner = nullptr) : TComponent(owner) {}
};

// The global Mouse: CursorPos reads and moves the pointer, in screen coordinates. Each read of CursorPos.x or
// CursorPos.y asks for the position again, as the VCL property did.
class TMouse {
public:
    Windows::TPoint GetCursorPos() const;
    void SetCursorPos(Windows::TPoint position);

    class CursorPosProperty {
    public:
        class Coordinate {
        public:
            Coordinate(const TMouse* mouse, bool is_x) : mouse_(mouse), is_x_(is_x) {}
            operator int() const // NOLINT(google-explicit-constructor): VCL property read
            {
                const Windows::TPoint position = mouse_->GetCursorPos();
                return is_x_ ? position.x : position.y;
            }

        private:
            const TMouse* mouse_;
            bool is_x_;
        };

        explicit CursorPosProperty(TMouse* mouse) : x(mouse, true), y(mouse, false), mouse_(mouse) {}
        operator Windows::TPoint() const { return mouse_->GetCursorPos(); } // NOLINT(google-explicit-constructor)
        CursorPosProperty& operator=(const Windows::TPoint& position)
        {
            mouse_->SetCursorPos(position);
            return *this;
        }
        CursorPosProperty(const CursorPosProperty&) = delete;
        CursorPosProperty& operator=(const CursorPosProperty&) = delete;
        CursorPosProperty(CursorPosProperty&&) = delete;
        CursorPosProperty& operator=(CursorPosProperty&&) = delete;
        ~CursorPosProperty() = default;

        Coordinate x;
        Coordinate y;

    private:
        TMouse* mouse_;
    };
    CursorPosProperty CursorPos{this};
};

extern TMouse* Mouse; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): the VCL global

} // namespace Controls

using namespace Controls; // NOLINT(google-global-names-in-headers): the VCL opened its namespaces the same way
