// <Forms.hpp> of C++Builder 5: TForm, TApplication and TScreen, as far as the 0.0.28 client uses them.
//
// The form is a virtual window on the platform's single view (a browser canvas, or SDL's offscreen window
// natively): its geometry follows the Win32 rules the original relied on (Height = ClientHeight plus caption and
// borders for the border style), and BoundsRect places the client area on the view (docs/client/ARCHITECTURE.md,
// "Window"). The DFM is not streamed at run time: verity-clientdev dfm2cpp (tools/client) turns TMainForm.dfm into the
// code that creates the components, sets their properties and connects their events, run by Application->CreateForm.
#pragma once

#include "Controls.hpp"
#include "Graphics.hpp"
#include "sysset.h"
#include "verity_legacy_win32.h"

#include <compat/Classes.h>
#include <compat/Property.h>
#include <compat/SysUtils.h>

#include <functional>
#include <memory>
#include <vector>

namespace Forms {

enum TCloseAction { caNone, caHide, caFree, caMinimize };

enum TPosition { poDesigned, poDefault, poDefaultPosOnly, poDefaultSizeOnly, poScreenCenter, poDesktopCenter };

enum TFormBorderStyle { bsNone, bsSingle, bsSizeable, bsDialog, bsToolWindow, bsSizeToolWin };

enum TFormStyle { fsNormal, fsMDIChild, fsMDIForm, fsStayOnTop };

enum TWindowState { wsNormal, wsMinimized, wsMaximized };

enum TBorderIcon { biSystemMenu, biMinimize, biMaximize, biHelp };
using TBorderIcons = Set<TBorderIcon, biSystemMenu, biHelp>;

using TCloseEvent = std::function<void(System::TObject* sender, TCloseAction& action)>;
using TIdleEvent = std::function<void(System::TObject* sender, bool& done)>;
using TExceptionEvent = std::function<void(System::TObject* sender, Sysutils::Exception* e)>;

class TForm;

// The design-time description of a form class: what __classid(TMainForm) gives CreateForm.
template <class T> struct TFormClass {};

class TForm : public Controls::TControl {
public:
    explicit TForm(Classes::TComponent* owner);
    ~TForm() override;

    // OldCreateOrder (the forms' .dfm): the VCL ran OnCreate at the end of TCustomForm's constructor, before the body
    // of the derived constructor. A body that reads what OnCreate did (0.3.29K's TMainForm, ADAPTATIONS.md A027) is
    // moved here, and TApplication runs it right after OnCreate (SEMANTICS.md #20). Nothing by default.
    virtual void __fastcall VerityAfterCreate() {}

    // Geometry. Writing Width or Height moves the client area with them; writing ClientWidth or ClientHeight moves
    // the outer size. Left and Top are the outer top-left on the screen.
    int GetLeft() const { return left_; }
    void SetLeft(int value);
    int GetTop() const { return top_; }
    void SetTop(int value);
    int GetWidth() const { return width_; }
    void SetWidth(int value);
    int GetHeight() const { return height_; }
    void SetHeight(int value);
    int GetClientWidth() const;
    void SetClientWidth(int value);
    int GetClientHeight() const;
    void SetClientHeight(int value);
    TRect GetBoundsRect() const;
    void SetBoundsRect(TRect value);
    TPosition GetPosition() const { return position_; }
    void SetPosition(TPosition value);
    TFormBorderStyle GetBorderStyle() const { return border_style_; }
    void SetBorderStyle(TFormBorderStyle value);
    TBorderIcons GetBorderIcons() const { return border_icons_; }
    void SetBorderIcons(TBorderIcons value) { border_icons_ = value; }
    TFormStyle GetFormStyle() const { return form_style_; }
    void SetFormStyle(TFormStyle value) { form_style_ = value; }
    AnsiString GetCaption() const { return caption_; }
    void SetCaption(AnsiString value);
    HWND GetHandle() const;

    compat::Property<TForm, int, &TForm::GetLeft, &TForm::SetLeft> Left{this};
    compat::Property<TForm, int, &TForm::GetTop, &TForm::SetTop> Top{this};
    compat::Property<TForm, int, &TForm::GetWidth, &TForm::SetWidth> Width{this};
    compat::Property<TForm, int, &TForm::GetHeight, &TForm::SetHeight> Height{this};
    compat::Property<TForm, int, &TForm::GetClientWidth, &TForm::SetClientWidth> ClientWidth{this};
    compat::Property<TForm, int, &TForm::GetClientHeight, &TForm::SetClientHeight> ClientHeight{this};
    compat::Property<TForm, TRect, &TForm::GetBoundsRect, &TForm::SetBoundsRect> BoundsRect{this};
    compat::Property<TForm, TPosition, &TForm::GetPosition, &TForm::SetPosition> Position{this};
    compat::Property<TForm, TFormBorderStyle, &TForm::GetBorderStyle, &TForm::SetBorderStyle> BorderStyle{this};
    compat::Property<TForm, TFormStyle, &TForm::GetFormStyle, &TForm::SetFormStyle> FormStyle{this};
    compat::Property<TForm, AnsiString, &TForm::GetCaption, &TForm::SetCaption> Caption{this};

    // Reads hand out a copy (the VCL property getter), so `BorderIcons >> biMaximize` changes only that copy.
    class BorderIconsProperty {
    public:
        explicit BorderIconsProperty(TForm* form) : form_(form) {}
        operator TBorderIcons() const { return form_->GetBorderIcons(); } // NOLINT(google-explicit-constructor)
        BorderIconsProperty& operator=(const TBorderIcons& icons)
        {
            form_->SetBorderIcons(icons);
            return *this;
        }
        TBorderIcons operator<<(TBorderIcon icon) const
        {
            TBorderIcons copy = form_->GetBorderIcons();
            return copy << icon;
        }
        TBorderIcons operator>>(TBorderIcon icon) const
        {
            TBorderIcons copy = form_->GetBorderIcons();
            return copy >> icon;
        }
        BorderIconsProperty(const BorderIconsProperty&) = delete;
        BorderIconsProperty& operator=(const BorderIconsProperty&) = delete;
        BorderIconsProperty(BorderIconsProperty&&) = delete;
        BorderIconsProperty& operator=(BorderIconsProperty&&) = delete;
        ~BorderIconsProperty() = default;

    private:
        TForm* form_;
    };
    BorderIconsProperty BorderIcons{this};

    class HandleProperty {
    public:
        explicit HandleProperty(const TForm* form) : form_(form) {}
        operator HWND() const { return form_->GetHandle(); } // NOLINT(google-explicit-constructor)

    private:
        const TForm* form_;
    };
    HandleProperty Handle{this};

    Graphics::TColorValue Color = Graphics::clBtnFace;
    Graphics::TFont* Font;

    Classes::TNotifyEvent OnCreate;
    Classes::TNotifyEvent OnDestroy;
    // When the main form first shows, as Application->Run shows it (the 0.3 clients set it).
    Classes::TNotifyEvent OnShow;
    TCloseEvent OnClose;
    Controls::TKeyEvent OnKeyDown;
    Controls::TMouseEvent OnMouseDown;
    Controls::TMouseEvent OnMouseUp;
    Controls::TMouseMoveEvent OnMouseMove;
    Controls::TMouseWheelUpDownEvent OnMouseWheelDown;
    Controls::TMouseWheelUpDownEvent OnMouseWheelUp;

    // Closes the form: OnClose, then (for the main form) the application ends.
    void __fastcall Close();

    // Makes the form the owner of a component its .dfm creates (destroyed with the form, after OnDestroy).
    template <class T> T* InsertComponent(std::unique_ptr<T> component)
    {
        T* raw = component.get();
        components_.push_back(std::move(component));
        return raw;
    }
    // Destroys the owned components, last created first, as TComponent.DestroyComponents did.
    void DestroyComponents();

private:
    std::vector<std::unique_ptr<Classes::TComponent>> components_;
    std::unique_ptr<Graphics::TFont> font_;
    int left_ = 0;
    int top_ = 0;
    int width_ = 0;
    int height_ = 0;
    TPosition position_ = poDesigned;
    TFormBorderStyle border_style_ = bsSizeable;
    TBorderIcons border_icons_;
    TFormStyle form_style_ = fsNormal;
    AnsiString caption_;
};

class TApplication : public Classes::TComponent {
public:
    TApplication();
    ~TApplication() override;

    bool GetActive() const;
    void SetActive(bool) {}
    AnsiString GetTitle() const { return title_; }
    void SetTitle(AnsiString value) { title_ = value; }
    AnsiString GetExeName() const;
    void SetExeName(AnsiString) {}

    compat::Property<TApplication, bool, &TApplication::GetActive, &TApplication::SetActive> Active{this};
    compat::Property<TApplication, AnsiString, &TApplication::GetTitle, &TApplication::SetTitle> Title{this};
    compat::Property<TApplication, AnsiString, &TApplication::GetExeName, &TApplication::SetExeName> ExeName{this};

    class HandleProperty {
    public:
        explicit HandleProperty(const TApplication* application) : application_(application) {}
        operator HWND() const { return application_->GetHandle(); } // NOLINT(google-explicit-constructor)

    private:
        const TApplication* application_;
    };
    HandleProperty Handle{this};
    HWND GetHandle() const;

    TIdleEvent OnIdle;
    Classes::TNotifyEvent OnMinimize;
    Classes::TNotifyEvent OnRestore;
    Classes::TNotifyEvent OnActivate;
    Classes::TNotifyEvent OnDeactivate;
    TExceptionEvent OnException;

    void __fastcall Initialize();
    // Creates the form and, for the first form, makes it the main form. The work is done by CreateFormOf(T **),
    // which USEFORM declares and dfm2cpp defines from the form's .dfm: the constructor, then the .dfm's
    // components, properties and events, then OnCreate (SEMANTICS.md #20).
    template <class T> void __fastcall CreateForm(TFormClass<T>, T** reference) { CreateFormOf(*this, reference); }
    void __fastcall Run();
    void __fastcall Terminate();
    void __fastcall ShowException(Sysutils::Exception* e);
    bool Terminated() const { return terminated_; }
    TForm* GetMainForm() const { return main_form_; }

    // Called by the generated CreateFormOf once the form's .dfm is loaded: runs OnCreate, then makes the first form
    // created the main form, as TApplication.CreateForm did.
    void FormLoaded(TForm* form);

private:
    AnsiString title_;
    TForm* main_form_ = nullptr;
    bool terminated_ = false;
};

class TScreen : public Classes::TComponent {
public:
    Controls::TCursor GetCursor() const { return cursor_; }
    void SetCursor(Controls::TCursor value);
    compat::Property<TScreen, Controls::TCursor, &TScreen::GetCursor, &TScreen::SetCursor> Cursor{this};

    // The desktop's size: the virtual 640 x 500 desktop the window sits on (docs/client/ADAPTATIONS.md, the desktop
    // and window frame). The 0.3 clients size a full-screen window to it.
    int GetWidth() const;
    int GetHeight() const;
    void SetSize(int) {}
    compat::Property<TScreen, int, &TScreen::GetWidth, &TScreen::SetSize> Width{this};
    compat::Property<TScreen, int, &TScreen::GetHeight, &TScreen::SetSize> Height{this};

private:
    Controls::TCursor cursor_ = Controls::crDefault;
};

extern TApplication* Application; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): the VCL global
extern TScreen* Screen;           // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): the VCL global

} // namespace Forms

using namespace Forms; // NOLINT(google-global-names-in-headers): the VCL opened its namespaces the same way

// __classid(T): the class reference CreateForm takes.
#define __classid(T) ::Forms::TFormClass<T>()
