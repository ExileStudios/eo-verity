// <Registry.hpp> of C++Builder 5: TRegIniFile, the registry access the 0.0.28 client keeps its slot layout with.
//
// The registry is the platform's persistent key store (browser storage on the web, a file natively), with the
// Delphi 5 Registry.pas rules kept: the constructor opens (creating) its key under RootKey; changing RootKey to a
// different root closes the open key; a section of "" means the open key itself; integers are REG_DWORD values
// and ReadInteger returns the default for a missing value. Roots compare by their 32 bits, as on the 32-bit Windows
// the clients were built for, so a root written as a negative int ((void *)-2147483647) is HKEY_CURRENT_USER.
#pragma once
#include <vcl.h> // the VCL core and Win32 names every unit had before this header

#include "verity_legacy_win32.h"

#include <compat/AnsiString.h>
#include <compat/Classes.h>
#include <compat/Property.h>

namespace Registry {

class TRegIniFile : public System::TObject {
public:
    explicit TRegIniFile(const AnsiString& file_name);
    ~TRegIniFile() override;

    HKEY GetRootKey() const { return root_key_; }
    void SetRootKey(HKEY value);
    compat::Property<TRegIniFile, HKEY, &TRegIniFile::GetRootKey, &TRegIniFile::SetRootKey> RootKey{this};

    int __fastcall ReadInteger(const AnsiString& section, const AnsiString& ident, int default_value);
    void __fastcall WriteInteger(const AnsiString& section, const AnsiString& ident, int value);
    // The 0.3 clients' text values (chat slots).
    AnsiString __fastcall ReadString(const AnsiString& section, const AnsiString& ident,
                                     const AnsiString& default_value);
    void __fastcall WriteString(const AnsiString& section, const AnsiString& ident, const AnsiString& value);

private:
    // The full path of a section's key: under the open key when there is one, else under the root.
    AnsiString SectionPath(const AnsiString& section) const;

    HKEY root_key_ = HKEY_CURRENT_USER;
    AnsiString current_path_;
    bool key_open_ = false;
};

} // namespace Registry

using namespace Registry; // NOLINT(google-global-names-in-headers): the VCL opened its namespaces the same way
