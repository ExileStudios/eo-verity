// The subset of the VCL Classes unit the original code uses: TObject, TList, TStringList, TNotifyEvent.
//
// VCL properties (`list->Count`, `list->Items[i]`, `list->Strings[i]`, `list->Text`) are small proxy members so
// that the original source compiles unchanged; each proxy forwards to the owning object.
#pragma once

#include <compat/AnsiString.h>
#include <compat/SysUtils.h>

#include <functional>
#include <vector>

namespace System {

class TObject {
public:
    TObject() = default;
    TObject(const TObject&) = delete;
    TObject& operator=(const TObject&) = delete;
    TObject(TObject&&) = delete;
    TObject& operator=(TObject&&) = delete;
    virtual ~TObject() = default;

    // TObject.Dispatch with no message handlers of its own: a message no class handles ends here. A form's
    // message map (BEGIN_MESSAGE_MAP, the 0.3 clients) passes the messages it does not handle down to it. Virtual, as
    // the VCL's is: a message sent to a form reaches its own map (the window menu's WM_SYSCOMMAND, Legacy03.cpp).
    virtual void Dispatch(void* message) { (void)message; }
};

} // namespace System

namespace Classes {

using System::AnsiString;
using System::TObject;

using TNotifyEvent = std::function<void(TObject* sender)>;

class EListError : public Sysutils::Exception {
public:
    using Exception::Exception;
};

class EStringListError : public Sysutils::Exception {
public:
    using Exception::Exception;
};

class EFOpenError : public Sysutils::Exception {
public:
    using Exception::Exception;
};

class EFCreateError : public Sysutils::Exception {
public:
    using Exception::Exception;
};

class TPersistent : public TObject {};

class TComponent : public TPersistent {
public:
    explicit TComponent(TComponent* owner = nullptr) : Owner(owner) {}
    TComponent* Owner; // NOLINT(misc-non-private-member-variables-in-classes): VCL field
};

// A read-only integer property backed by a member function of the owner.
template <class Owner, int (Owner::*Get)() const> class IntProperty {
public:
    explicit IntProperty(const Owner* owner) : owner_(owner) {}
    operator int() const { return (owner_->*Get)(); } // NOLINT(google-explicit-constructor)

private:
    const Owner* owner_;
};

class TList : public TObject {
public:
    TList() : Count(this), Items(this) {}
    int Add(void* item);
    void Insert(int index, void* item);
    void Delete(int index);
    int Remove(void* item);
    int IndexOf(void* item) const;
    void Clear();
    void* First() const;
    void* Last() const;

    int GetCount() const { return static_cast<int>(items_.size()); }
    void*& Get(int index);

    class ItemsProperty {
    public:
        explicit ItemsProperty(TList* owner) : owner_(owner) {}
        void*& operator[](int index) const { return owner_->Get(index); }

    private:
        TList* owner_;
    };

    IntProperty<TList, &TList::GetCount> Count; // NOLINT(misc-non-private-member-variables-in-classes)
    ItemsProperty Items;                        // NOLINT(misc-non-private-member-variables-in-classes)

private:
    std::vector<void*> items_;
};

class TStringList : public TPersistent {
public:
    TStringList() : Count(this), Strings(this), Text(this) {}
    int Add(const AnsiString& s);
    void Insert(int index, const AnsiString& s);
    void Delete(int index);
    void Clear();
    int IndexOf(const AnsiString& s) const; // case-insensitive, as TStringList.CompareStrings in Delphi 5
    // Delphi 5 TStringList.Sort: its QuickSort (not stable) with AnsiCompareText.
    void Sort();
    void Exchange(int index1, int index2);
    void LoadFromFile(const AnsiString& fileName); // throws EFOpenError
    void SaveToFile(const AnsiString& fileName);   // throws EFCreateError

    int GetCount() const { return static_cast<int>(lines_.size()); }
    AnsiString& Get(int index);
    AnsiString GetText() const;
    void SetText(const AnsiString& text);

    class StringsProperty {
    public:
        explicit StringsProperty(TStringList* owner) : owner_(owner) {}
        AnsiString& operator[](int index) const { return owner_->Get(index); }

    private:
        TStringList* owner_;
    };

    // `list->Text`: reads give the lines joined with CR LF, writes split a text into lines.
    class TextProperty {
    public:
        explicit TextProperty(TStringList* owner) : owner_(owner) {}
        operator AnsiString() const { return owner_->GetText(); } // NOLINT(google-explicit-constructor)
        TextProperty& operator=(const AnsiString& text)
        {
            owner_->SetText(text);
            return *this;
        }
        TextProperty(const TextProperty&) = delete;
        TextProperty& operator=(const TextProperty&) = delete;
        TextProperty(TextProperty&&) = delete;
        TextProperty& operator=(TextProperty&&) = delete;
        ~TextProperty() = default;
        int Length() const { return owner_->GetText().Length(); }
        AnsiString SubString(int index, int count) const { return owner_->GetText().SubString(index, count); }

    private:
        TStringList* owner_;
    };

    IntProperty<TStringList, &TStringList::GetCount> Count; // NOLINT(misc-non-private-member-variables-in-classes)
    StringsProperty Strings;                                // NOLINT(misc-non-private-member-variables-in-classes)
    TextProperty Text;                                      // NOLINT(misc-non-private-member-variables-in-classes)

private:
    std::vector<AnsiString> lines_;
};

using TStrings = TStringList;

} // namespace Classes
