// Registry and Clipbrd stand-ins.
//
// The registry is a text file beside the client's data (kRegistryFile), one value per line:
// `<root>\<key path>\t<value name>\t<integer>`, or `...\t$<text>` for a string value (the 0.3 clients keep text in
// the registry; a backslash, tab or line break in it is written \\, \t or \n). On the web the folder is in browser
// storage, so the values persist as the registry did.
#include <vcl.h>

#include <Clipbrd.hpp>
#include <Registry.hpp>

#include <verity/host/Host.h>

#include <compat/Paths.h>

#include <fstream>
#include <map>
#include <sstream>
#include <string>

namespace verity::legacy {
HANDLE MakeTextGlobal(const std::string& text);
void FreeTextGlobal(HANDLE memory);
} // namespace verity::legacy

namespace {

// HKEY_CURRENT_USER for the client's keys: a text file beside the data natively, and in the page's persistent
// folder on the web (IndexedDB, client/web/verity-loader.js), so settings outlive a reload as they outlived a restart.
#if defined(__EMSCRIPTEN__)
constexpr const char* kRegistryFile = "/persist/registry.txt";
#else
constexpr const char* kRegistryFile = "./verity-registry.txt";
#endif

class RegistryStore {
public:
    static RegistryStore& Instance()
    {
        static RegistryStore store;
        return store;
    }

    bool Read(const std::string& path, const std::string& name, int& value)
    {
        Load();
        const auto found = values_.find(Key(path, name));
        if (found == values_.end())
            return false;
        value = found->second;
        return true;
    }

    void Write(const std::string& path, const std::string& name, int value)
    {
        Load();
        values_[Key(path, name)] = value;
        Save();
    }

    bool Read(const std::string& path, const std::string& name, std::string& value)
    {
        Load();
        const auto found = strings_.find(Key(path, name));
        if (found == strings_.end())
            return false;
        value = found->second;
        return true;
    }

    void Write(const std::string& path, const std::string& name, const std::string& value)
    {
        Load();
        strings_[Key(path, name)] = value;
        Save();
    }

private:
    static std::string Key(const std::string& path, const std::string& name)
    {
        // Registry names are case-insensitive.
        std::string key = path + '\t' + name;
        for (char& c : key)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        return key;
    }

    void Load()
    {
        if (loaded_)
            return;
        loaded_ = true;
        std::ifstream file(compat::ResolvePath(kRegistryFile));
        std::string line;
        while (std::getline(file, line)) {
            const auto value_tab = line.rfind('\t');
            if (value_tab == std::string::npos)
                continue;
            if (line[value_tab + 1] == '$')
                strings_[line.substr(0, value_tab)] = Unescape(line.substr(value_tab + 2));
            else
                values_[line.substr(0, value_tab)] = std::atoi(line.c_str() + value_tab + 1);
        }
    }

    void Save()
    {
        std::ofstream file(compat::ResolvePath(kRegistryFile), std::ios::trunc);
        for (const auto& [key, value] : values_)
            file << key << '\t' << value << '\n';
        for (const auto& [key, value] : strings_)
            file << key << "\t$" << Escape(value) << '\n';
    }

    static std::string Escape(const std::string& text)
    {
        std::string out;
        for (const char c : text) {
            if (c == '\\')
                out += "\\\\";
            else if (c == '\t')
                out += "\\t";
            else if (c == '\n')
                out += "\\n";
            else
                out += c;
        }
        return out;
    }

    static std::string Unescape(const std::string& text)
    {
        std::string out;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] != '\\' || i + 1 == text.size()) {
                out += text[i];
                continue;
            }
            const char next = text[++i];
            out += next == 't' ? '\t' : next == 'n' ? '\n' : next;
        }
        return out;
    }

    bool loaded_ = false;
    std::map<std::string, int> values_;
    std::map<std::string, std::string> strings_;
};

std::string RootName(HKEY root)
{
    return root == HKEY_CURRENT_USER ? "HKEY_CURRENT_USER"
                                     : "HKEY_" + std::to_string(reinterpret_cast<std::uintptr_t>(root));
}

} // namespace

namespace Registry {

TRegIniFile::TRegIniFile(const AnsiString& file_name)
{
    // TRegIniFile.Create: OpenKey(FileName, True) under the default root, HKEY_CURRENT_USER.
    current_path_ = file_name;
    key_open_ = true;
}

TRegIniFile::~TRegIniFile() = default;

void TRegIniFile::SetRootKey(HKEY value)
{
    // TRegistry.SetRootKey: a different root closes the open key.
    if (value == root_key_)
        return;
    root_key_ = value;
    key_open_ = false;
    current_path_ = "";
}

AnsiString TRegIniFile::SectionPath(const AnsiString& section) const
{
    AnsiString base = RootName(root_key_).c_str();
    if (key_open_ && current_path_.Length() > 0)
        base = base + "\\" + current_path_;
    if (section.Length() > 0)
        base = base + "\\" + section;
    return base;
}

int __fastcall TRegIniFile::ReadInteger(const AnsiString& section, const AnsiString& ident, int default_value)
{
    int value = default_value;
    if (!RegistryStore::Instance().Read(SectionPath(section).c_str(), ident.c_str(), value))
        return default_value;
    return value;
}

void __fastcall TRegIniFile::WriteInteger(const AnsiString& section, const AnsiString& ident, int value)
{
    RegistryStore::Instance().Write(SectionPath(section).c_str(), ident.c_str(), value);
}

AnsiString __fastcall TRegIniFile::ReadString(const AnsiString& section, const AnsiString& ident,
                                              const AnsiString& default_value)
{
    std::string value;
    if (!RegistryStore::Instance().Read(SectionPath(section).c_str(), ident.c_str(), value))
        return default_value;
    return value.c_str();
}

void __fastcall TRegIniFile::WriteString(const AnsiString& section, const AnsiString& ident, const AnsiString& value)
{
    RegistryStore::Instance().Write(SectionPath(section).c_str(), ident.c_str(), std::string(value.c_str()));
}

} // namespace Registry

namespace Clipbrd {

namespace {
HANDLE g_text = nullptr; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): the clipboard's data
} // namespace

// The browser's clipboard has no open/close protocol and no other program competes for it here, so opening always
// succeeds and closing has nothing to release.
void __fastcall TClipboard::Open() {}

void __fastcall TClipboard::Close() {}

HANDLE __fastcall TClipboard::GetAsHandle(WORD format)
{
    constexpr WORD kTextFormat = 1; // CF_TEXT
    if (format != kTextFormat)
        return nullptr;
    const std::string text = verity::host::Current().ClipboardText();
    if (text.empty())
        return nullptr;
    if (g_text)
        verity::legacy::FreeTextGlobal(g_text);
    g_text = verity::legacy::MakeTextGlobal(text);
    return g_text;
}

TClipboard* __fastcall Clipboard()
{
    static TClipboard clipboard;
    return &clipboard;
}

} // namespace Clipbrd
