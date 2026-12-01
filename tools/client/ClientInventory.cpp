#include "ClientInventory.h"

#include "Arguments.h"
#include "Latin1.h"

#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdio>
#include <regex>
#include <set>

namespace verity::clientdev::inventory {

namespace fs = std::filesystem;

namespace {

// ---------------------------------------------------------------------------------------------------------------
// The classification tables. A name is in one category only.
// ---------------------------------------------------------------------------------------------------------------

using Names = std::set<std::string, std::less<>>;

const Names& BorlandExtensions()
{
    static const Names borlandExtensions = {"__fastcall", "__property", "__closure", "__published", "__classid",
                                            "__finally", "__stdcall", "PACKAGE", "WINAPI", "USEUNIT", "USEOBJ",
                                            "USERES", "USEFORM", "USELIB", "hdrstop", "smart_init", "package",
                                            // 0.3.29K: the form's message map (Sysmenu: the system menu's commands)
                                            "BEGIN_MESSAGE_MAP", "END_MESSAGE_MAP"};
    return borlandExtensions;
}

const Names& VclTypes()
{
    static const Names vclTypes = {
        // forms, application, components
        "TForm", "TMainForm", "TComponent", "TObject", "TApplicationEvents", "TTimer", "TCloseAction", "TCursor",
        "TMsgDlgButtons", "TShiftState", "TMouseButton", "TFontStyles", "TColor", "TRect", "TPoint", "TCanvas",
        "TBitmap", "TStringList", "TList", "TRegIniFile", "TClientSocket", "TCustomWinSocket", "TErrorEvent",
        "TDateTime", "TTimeStamp", "Exception", "String", "AnsiString",
        // namespaces the VCL headers declare
        "System", "Classes", "Controls", "Forms", "Graphics", "Windows", "Sysutils", "SysUtils", "Scktcomp", "ScktComp",
        "Registry", "Clipbrd", "AppEvnts", "ExtCtrls", "DBTables",
        // 0.3.29K
        "TAbstractSocket", "TCustomForm", "TWMSysCommand", "Dialogs"};
    return vclTypes;
}

const Names& VclGlobals()
{
    static const Names vclGlobals = {"Application", "Screen", "Mouse", "Clipboard"};
    return vclGlobals;
}

const Names& VclConstants()
{
    static const Names vclConstants = {"clBlack", "clWhite", "clGray", "clGreen", "bsClear", "bsSolid", "bsNone",
                                       "bsSizeable", "bsSingle", "psSolid", "psClear", "fsUnderline", "fsBold",
                                       "fsNormal", "poScreenCenter", "crDefault", "ssAlt", "biMaximize", "fmOpenRead",
                                       "mtError", "mbOK", "mrOk",
                                       // 0.3.29K
                                       "mtWarning", "mtInformation", "mbAbort", "mbIgnore", "mrAbort", "mbLeft",
                                       "poDesktopCenter", "poDesigned", "crNone"};
    return vclConstants;
}

// TForm members used without `this->` inside TMainForm's own methods
const Names& FormImplicitMembers()
{
    static const Names formImplicitMembers = {"Height",      "Width",      "ClientHeight", "ClientWidth",
                                              "BorderStyle", "Position",   "Handle",       "FormStyle",
                                              "BorderIcons", "BoundsRect", "Left",         "Top"};
    return formImplicitMembers;
}

const Names& SysutilsFunctions()
{
    static const Names sysutilsFunctions = {"UpperCase", "IntToStr", "StrToInt",  "LowerCase", "IntToHex",
                                            "FileOpen",  "FileRead", "FileSeek",  "FileClose", "Now",
                                            "Date",      "Time",     "DateToStr", "TimeToStr", "DateTimeToTimeStamp",
                                            "MessageDlg"};
    return sysutilsFunctions;
}

// Borland C runtime with Borland-specific behaviour (random/randomize/filelength/access are not ISO C)
const Names& BorlandCrt()
{
    static const Names borlandCrt = {"random", "randomize", "access", "filelength"};
    return borlandCrt;
}

const Names& IsoCrt()
{
    static const Names isoCrt = {"fopen", "fprintf", "fclose", "abs", "memset", "wcscpy", "FILE", "MAX_PATH"};
    return isoCrt;
}

const Names& OldStl()
{
    static const Names oldStl = {"list",   "stack",  "queue",   "deque",    "vector", "iterator", "reverse_iterator",
                                 "std",    "string", "fstream", "ofstream", "ios",    "binary",   "stdio",
                                 "stdlib", "io",     "mem"};
    return oldStl;
}

// The Win32 calls and the library each comes from.
const std::map<std::string, std::string, std::less<>>& Win32Functions()
{
    static const std::map<std::string, std::string, std::less<>> win32Functions = {
        {"LoadLibraryA", "kernel32"},
        {"FreeLibrary", "kernel32"},
        {"Sleep", "kernel32"},
        {"CloseHandle", "kernel32"},
        {"CreateMutexA", "kernel32"},
        {"GetLastError", "kernel32"},
        {"ReleaseMutex", "kernel32"},
        {"GetVolumeInformationA", "kernel32"},
        {"GetComputerNameA", "kernel32"},
        {"GetCurrentDirectoryA", "kernel32"},
        {"MultiByteToWideChar", "kernel32"},
        {"GlobalLock", "kernel32"},
        {"GlobalUnlock", "kernel32"},
        {"SetCursorPos", "user32"},
        {"GetAsyncKeyState", "user32"},
        {"ShellExecuteA", "shell32"},
        {"TransparentBlt", "msimg32"},
        {"BitBlt", "gdi32"},
        {"RGB", "gdi32 macro"},
        {"GetRValue", "gdi32 macro"},
        {"GetGValue", "gdi32 macro"},
        {"GetBValue", "gdi32 macro"},
        {"SelectObject", "gdi32"},
        {"CreateCompatibleDC", "gdi32"},
        {"DeleteDC", "gdi32"},
        {"timeSetEvent", "winmm"},
        {"timeKillEvent", "winmm"},
        {"CoInitialize", "ole32"},
        {"CoUninitialize", "ole32"},
        {"CoCreateInstance", "ole32"},
        // 0.3.29K
        {"LoadLibraryExA", "kernel32"},
        {"GetSystemMenu", "user32"},
        {"CreatePopupMenu", "user32"},
        {"InsertMenuA", "user32"},
        {"CheckMenuItem", "user32"},
        {"CheckMenuRadioItem", "user32"},
        {"GetDC", "user32"},
        {"ReleaseDC", "user32"},
        {"SetPixel", "gdi32"},
        {"SetStretchBltMode", "gdi32"},
        {"StretchBlt", "gdi32"},
        {"xMonitorFromWindow", "multimon.h"},
        {"xGetMonitorInfo", "multimon.h"},
    };
    return win32Functions;
}

const Names& Win32TypesConstants()
{
    static const Names win32TypesConstants = {
        "HDC", "HMODULE", "HINSTANCE", "HANDLE", "HWND", "DWORD", "DWORD_PTR", "WORD", "Word", "BYTE", "UINT", "LPCSTR",
        "LPSTR", "LPVOID", "WCHAR", "GUID", "SRCCOPY", "CP_ACP", "MB_PRECOMPOSED", "HKEY_CURRENT_USER",
        "SW_SHOWMAXIMIZED", "VK_F4", "VK_SNAPSHOT", "TIME_PERIODIC", "CLSCTX_INPROC",
        // 0.3.29K
        "_GUID", "HMENU", "MF_BYPOSITION", "MF_BYCOMMAND", "MF_CHECKED", "MF_UNCHECKED", "MF_SEPARATOR", "MF_POPUP",
        "CF_TEXT", "VK_F10", "COLORONCOLOR", "WM_SYSCOMMAND", "tagMONITORINFO", "MONITOR_DEFAULTTONEAREST",
        "MONITORINFOF_PRIMARY"};
    return win32TypesConstants;
}

const Names& DirectMusicNames()
{
    static const Names directMusicNames = {"dmusici",
                                           "IDirectMusicPerformance",
                                           "IDirectMusicSegment",
                                           "IDirectMusicLoader",
                                           "CLSID_DirectMusicPerformance",
                                           "IID_IDirectMusicPerformance",
                                           "CLSID_DirectMusicLoader",
                                           "IID_IDirectMusicLoader",
                                           "GUID_Unload",
                                           "DMUS_OBJECTDESC",
                                           "GUID_DirectMusicAllTypes",
                                           "CLSID_DirectMusicSegment",
                                           "IID_IDirectMusicSegment",
                                           "GUID_StandardMIDIFile",
                                           "GUID_Download",
                                           "GUID_PerfMasterVolume"};
    return directMusicNames;
}

const Names& TdxTypes()
{
    static const Names tdxTypes = {"TDx_Draw",
                                   "TDx_DrawClipper",
                                   "TDx_DrawSurface",
                                   "TDDSurfaceDesc",
                                   "TDDSCaps",
                                   "TDDPixelFormat",
                                   "TDDColorKey",
                                   "TDDBltFX",
                                   "TDx_Sound",
                                   "TDx_SoundBuffer",
                                   "TDSBufferDesc",
                                   "TDx_Input",
                                   "TDx_InputDevice",
                                   "TDIDevCaps",
                                   "TDIKeyboardState",
                                   "TDx_Draw_Library_Install",
                                   "TDx_Input_Library_Install",
                                   "TDx_Sound_Library_Install",
                                   "TDx_Input_Library_Defns",
                                   "TDx_Draw_Library_Icons",
                                   "TDx_Sound_Library_Icons",
                                   "TDx_Input_Library_Icons",
                                   "TDIData"};
    return tdxTypes;
}

constexpr std::string_view kDxConstantPrefixes[] = {"DDBLTFAST_", "DDBLT_",  "DDCKEY_", "DDSD_",    "DDSCAPS_",
                                                    "DDERR_",     "DDLOCK_", "DDFLIP_", "DDSCL_",   "DDWAITVB_",
                                                    "DIK_",       "DISCL_",  "DSSCL_",  "DSBPLAY_", "GUID_SysKeyboard"};

constexpr std::string_view kWin32Category = "Win32/GDI/COM calls";

const std::vector<std::string>& CategoryOrder()
{
    static const std::vector<std::string> categoryOrder = {"Borland language extensions",
                                                           "VCL types and namespaces",
                                                           "VCL globals",
                                                           "VCL constants",
                                                           "TForm members (implicit this)",
                                                           "SysUtils functions",
                                                           "Borland C runtime",
                                                           "ISO C runtime",
                                                           "Old STL and stream headers",
                                                           std::string(kWin32Category),
                                                           "Win32 types and constants",
                                                           "DirectMusic (COM)",
                                                           "TDx component types",
                                                           "DirectX constants"};
    return categoryOrder;
}

// Members the platform types expose, by type: `x->Member` and `x.Member` are counted for the type that must provide
// them, and a member of a platform type (TCanvas::Font is a TFont) lets `canvas->Font->Name` resolve.
const std::map<std::pair<std::string, std::string>, std::string>& MemberTypes()
{
    static const std::map<std::pair<std::string, std::string>, std::string> memberTypes = {
        {{"TCanvas", "Font"}, "TFont"},
        {{"TCanvas", "Brush"}, "TBrush"},
        {{"TCanvas", "Pen"}, "TPen"},
        {{"TBitmap", "Canvas"}, "TCanvas"},
        {{"TMainForm", "Canvas"}, "TCanvas"},
        {{"TDDSurfaceDesc", "SCaps"}, "TDDSCaps"},
        {{"TDDSurfaceDesc", "PixelFormat"}, "TDDPixelFormat"},
        {{"TClientSocket", "Socket"}, "TCustomWinSocket"},
        {{"TDIKeyboardState", "Keys"}, "TDIKeyboardState"},
        {{"TFont", "Style"}, "TFontStyles"},
        {{"TDDSurfaceDesc", "Internal_DDSURFACEDESC2_Ptr"}, "DDSURFACEDESC2"},
        {{"DDSURFACEDESC2", "ddpfPixelFormat"}, "DDPIXELFORMAT"},
        {{"TStringList", "Strings"}, "String"},
    };
    return memberTypes;
}

const Names& StringMembers()
{
    static const Names stringMembers = {"SubString", "Length", "Delete",  "Insert", "c_str",     "SetLength",
                                        "Pos",       "Trim",   "IsEmpty", "ToInt",  "UpperCase", "LowerCase"};
    return stringMembers;
}

const Names& CStructTypes()
{
    static const Names cStructTypes = {"TRect", "TPoint", "DDSURFACEDESC2", "DDPIXELFORMAT"};
    return cStructTypes;
}

const std::map<std::string, std::string, std::less<>>& GlobalTypes()
{
    static const std::map<std::string, std::string, std::less<>> globalTypes = {
        {"Application", "TApplication"}, {"Screen", "TScreen"}, {"Mouse", "TMouse"}, {"Clipboard", "TClipboard"}};
    return globalTypes;
}

const Names& Keywords()
{
    static const Names keywords = {
        "if",       "else",     "for",       "while",   "do",       "switch",   "case",     "default", "break",
        "continue", "return",   "goto",      "sizeof",  "new",      "delete",   "this",     "true",    "false",
        "int",      "char",     "short",     "long",    "float",    "double",   "void",     "bool",    "unsigned",
        "signed",   "const",    "static",    "extern",  "struct",   "class",    "enum",     "union",   "typedef",
        "public",   "private",  "protected", "virtual", "operator", "try",      "catch",    "throw",   "namespace",
        "using",    "template", "typename",  "inline",  "friend",   "volatile", "register", "auto",    "NULL",
        "include",  "define",   "pragma",    "ifndef",  "ifdef",    "endif",    "undef",    "elif",    "link",
        "resource", "vcl"};
    return keywords;
}

// The keywords a declaration's first word may be: a type's.
const Names& TypeKeywords()
{
    static const Names typeKeywords = {"int",    "char",  "short",    "long",    "float", "double",
                                       "void",   "bool",  "unsigned", "signed",  "const", "static",
                                       "struct", "class", "enum",     "virtual", "inline"};
    return typeKeywords;
}

bool StartsWith(std::string_view text, std::size_t at, std::string_view head)
{
    return text.substr(at, head.size()) == head;
}

bool IsAsciiLetterOrUnderscore(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

// T[A-Z]\w*, String, AnsiString, HDC, RECT, DDSURFACEDESC2, DDPIXELFORMAT or FILE: a platform type a member access
// is counted on.
bool IsExternalType(const std::string& type)
{
    if (type.size() >= 2 && type[0] == 'T' && type[1] >= 'A' && type[1] <= 'Z') {
        return WordEnd(type, 0) == type.size();
    }
    static const Names others = {"String", "AnsiString", "HDC", "RECT", "DDSURFACEDESC2", "DDPIXELFORMAT", "FILE"};
    return others.contains(type);
}

// A name with a cased letter and no capital.
bool IsLowerCase(std::string_view name)
{
    bool cased = false;
    for (const char c : name) {
        if (IsUpperChar(c)) {
            return false;
        }
        cased = cased || IsLowerChar(c);
    }
    return cased;
}

bool HasNoCapital(std::string_view name)
{
    return std::none_of(name.begin(), name.end(), IsUpperChar);
}

// Comments blanked out (a line comment's newline kept) and string and character literals as "" and ''.
std::string StripCommentsAndLiterals(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    const std::size_t n = text.size();
    while (i < n) {
        if (StartsWith(text, i, "//")) {
            i = std::min(text.find('\n', i), n);
        } else if (StartsWith(text, i, "/*")) {
            const std::size_t end = text.find("*/", i + 2);
            i = end == std::string_view::npos ? n : end + 2;
        } else if (text[i] == '"' || text[i] == '\'') {
            const char quote = text[i];
            std::size_t j = i + 1;
            while (j < n && text[j] != quote) {
                j += text[j] == '\\' ? 2U : 1U;
            }
            out += quote == '"' ? " \"\" " : " '' ";
            i = j + 1;
        } else {
            out += text[i++];
        }
    }
    return out;
}

// "#define NAME(...) body \ ..." as "#define NAME": a macro's body is code, not declarations.
std::string WithoutMacroBodies(std::string_view code)
{
    std::string out;
    out.reserve(code.size());
    std::size_t i = 0;
    const std::size_t n = code.size();
    while (i < n) {
        if (StartsWith(code, i, "#define")) {
            const std::size_t name = BlankEnd(code, i + 7);
            const std::size_t nameEnd = WordEnd(code, name);
            if (name > i + 7 && nameEnd > name) {
                std::size_t at = nameEnd;
                if (at < n && code[at] == '(') {
                    if (const std::size_t close = code.find(')', at + 1); close != std::string_view::npos) {
                        at = close + 1;
                    }
                }
                // continuation lines, then the rest of the last line
                while (true) {
                    const std::size_t lineEnd = code.find('\n', at);
                    if (lineEnd == std::string_view::npos || lineEnd == at || code[lineEnd - 1] != '\\') {
                        at = lineEnd == std::string_view::npos ? n : lineEnd;
                        break;
                    }
                    at = lineEnd + 1;
                }
                out += "#define ";
                out += code.substr(name, nameEnd - name);
                i = at;
                continue;
            }
        }
        out += code[i++];
    }
    return out;
}

// The names in an enum's body: each enumerator, before its '=' value, if any.
void EnumeratorNames(std::string_view body, Names& names)
{
    std::size_t i = 0;
    const std::size_t n = body.size();
    while (i < n) {
        if (!IsWordChar(body[i])) {
            ++i;
            continue;
        }
        const std::size_t end = WordEnd(body, i);
        const std::size_t next = BlankEnd(body, end);
        if (next == n || body[next] == ',') {
            names.emplace(body.substr(i, end - i));
            i = next == n ? n : next + 1;
        } else if (body[next] == '=') {
            names.emplace(body.substr(i, end - i));
            const std::size_t comma = body.find(',', next);
            i = comma == std::string_view::npos ? n : comma + 1;
        } else {
            i = end;
        }
    }
}

bool InClassC(char c)
{
    return IsWordChar(c) || IsBlankChar(c) || c == '*' || c == '&' || c == '<' || c == '>' || c == ':';
}

// A free function's definition at a line start: "<return type words> Name(<no ; or {>) {".
void FunctionDefinitions(std::string_view code, Names& names)
{
    const std::size_t n = code.size();
    // Where the definition starting at line start `p` ends (after its '{'), or 0 when none starts there.
    const auto definitionAt = [&](std::size_t p) -> std::size_t {
        for (std::size_t q = p + 1; q <= n && InClassC(code[q - 1]); ++q) {
            if (q >= n || !IsWordChar(code[q]) || IsWordChar(code[q - 1])) {
                continue;
            }
            const std::size_t e = WordEnd(code, q);
            const std::size_t f = BlankEnd(code, e);
            if (f >= n || code[f] != '(') {
                continue;
            }
            const std::size_t g = std::min(code.find_first_of(";{", f + 1), n);
            if (g >= n || code[g] != '{') {
                continue;
            }
            std::size_t r = g;
            while (r > f + 1 && IsBlankChar(code[r - 1])) {
                --r;
            }
            if (r > f + 1 && code[r - 1] == ')') {
                names.emplace(code.substr(q, e - q));
                return g + 1;
            }
        }
        return 0;
    };
    for (std::size_t p = 0;;) {
        const std::size_t end = definitionAt(p);
        // the next line start at or after the definition's end, or after this one
        const std::size_t newline = code.find('\n', end > 0 ? end - 1 : p);
        if (newline == std::string_view::npos) {
            return;
        }
        p = newline + 1;
    }
}

// A member function's declaration in a header: "Name(<no ; { or }>) [const];".
void MemberDeclarations(std::string_view code, Names& names)
{
    const std::size_t n = code.size();
    std::size_t p = 0;
    while (p < n) {
        if (!IsWordChar(code[p]) || !IsBoundary(code, p)) {
            ++p;
            continue;
        }
        const std::size_t e = WordEnd(code, p);
        const std::size_t f = BlankEnd(code, e);
        if (f < n && code[f] == '(') {
            const std::size_t g = std::min(code.find_first_of(";{}", f + 1), n);
            if (g < n && code[g] == ';') {
                bool found = false;
                for (std::size_t m = g; m-- > f + 1 && !found;) {
                    if (code[m] != ')') {
                        continue;
                    }
                    std::size_t at = BlankEnd(code, m + 1);
                    if (StartsWith(code, at, "const")) {
                        at = BlankEnd(code, at + 5);
                    }
                    found = at == g || BlankEnd(code, m + 1) == g;
                }
                if (found) {
                    names.emplace(code.substr(p, e - p));
                    p = g + 1;
                    continue;
                }
            }
        }
        p = e;
    }
}

// What the game source declares itself: types, enumerators, macros, members, functions, parameters, locals.
Names ProjectNames(const std::vector<std::pair<std::string, std::string>>& units)
{
    static const std::regex declaration(R"(\b(\w+)\s*[\*&]?\s*(?:const\s+)?[\*&]?\s*(\w+)\s*(?=[;,=)\[(:]))");
    Names names;
    for (const auto& [unit, code] : units) {
        const std::string bodiless = WithoutMacroBodies(code);
        const std::string_view text = code;
        for (std::size_t at = text.find("#define"); at != std::string_view::npos; at = text.find("#define", at + 1)) {
            const std::size_t name = BlankEnd(text, at + 7);
            const std::size_t nameEnd = WordEnd(text, name);
            if (name > at + 7 && nameEnd > name) {
                names.emplace(text.substr(name, nameEnd - name));
                at = nameEnd - 1;
            }
        }
        for (std::size_t at = text.find("#define"); at != std::string_view::npos; at = text.find("#define", at + 1)) {
            const std::size_t name = BlankEnd(text, at + 7);
            const std::size_t nameEnd = WordEnd(text, name);
            const std::size_t close =
                nameEnd < text.size() && text[nameEnd] == '(' ? text.find(')', nameEnd) : std::string_view::npos;
            if (name > at + 7 && nameEnd > name && close != std::string_view::npos) {
                const std::string_view params = text.substr(nameEnd + 1, close - nameEnd - 1);
                for (std::size_t from = 0;;) {
                    const std::size_t comma = params.find(',', from);
                    names.emplace(StripBlank(params.substr(from, comma == params.npos ? params.npos : comma - from)));
                    if (comma == params.npos) {
                        break;
                    }
                    from = comma + 1;
                }
                at = close;
            }
        }
        const std::string_view b = bodiless;
        const std::size_t n = b.size();
        // class, struct, enum and union names
        for (std::size_t at = 0; at < n; ++at) {
            if (!IsBoundary(b, at)) {
                continue;
            }
            for (const std::string_view keyword : {"class", "struct", "enum", "union"}) {
                if (!StartsWith(b, at, keyword)) {
                    continue;
                }
                const std::size_t blanks = BlankEnd(b, at + keyword.size());
                if (blanks == at + keyword.size()) {
                    break;
                }
                std::size_t name = blanks;
                if (StartsWith(b, name, "PACKAGE")) {
                    const std::size_t after = BlankEnd(b, name + 7);
                    if (after > name + 7 && WordEnd(b, after) > after) {
                        name = after;
                    }
                }
                const std::size_t nameEnd = WordEnd(b, name);
                if (nameEnd > name) {
                    names.emplace(b.substr(name, nameEnd - name));
                    at = nameEnd - 1;
                }
                break;
            }
        }
        // enumerators
        for (std::size_t at = 0; at < n; ++at) {
            if (!IsBoundary(b, at) || !StartsWith(b, at, "enum")) {
                continue;
            }
            const std::size_t open = BlankEnd(b, WordEnd(b, BlankEnd(b, at + 4)));
            if (open >= n || b[open] != '{') {
                continue;
            }
            const std::size_t close = b.find('}', open + 1);
            if (close == std::string_view::npos) {
                continue;
            }
            EnumeratorNames(StripBlank(b.substr(open + 1, close - open - 1)), names);
            at = close;
        }
        // Class::Member( and Class::~Member(
        for (std::size_t at = 0; at < n;) {
            if (!IsWordChar(b[at])) {
                ++at;
                continue;
            }
            const std::size_t e = WordEnd(b, at);
            if (StartsWith(b, e, "::")) {
                const std::size_t member = e + 2 < n && b[e + 2] == '~' ? e + 3 : e + 2;
                const std::size_t memberEnd = WordEnd(b, member);
                const std::size_t open = BlankEnd(b, memberEnd);
                if (memberEnd > member && open < n && b[open] == '(') {
                    names.emplace(b.substr(at, e - at));
                    names.emplace(b.substr(member, memberEnd - member));
                    at = open + 1;
                    continue;
                }
            }
            at = e;
        }
        // declarations: <type> [*&] name followed by ; , = ) [ ( or :
        for (auto it = std::sregex_iterator(bodiless.begin(), bodiless.end(), declaration);
             it != std::sregex_iterator(); ++it) {
            const std::string type = (*it)[1].str();
            const std::string name = (*it)[2].str();
            if ((Keywords().contains(type) && !TypeKeywords().contains(type)) || Keywords().contains(name)) {
                continue;
            }
            names.insert(name);
        }
        if (unit.ends_with(".h")) {
            MemberDeclarations(b, names);
        }
        FunctionDefinitions(b, names);
    }
    return names;
}

// Variable, member and parameter names declared with a platform type in `code`, and that type.
std::map<std::string, std::string> DeclaredTypes(const std::string& code)
{
    static const std::regex declaration(
        R"(\b(?:Graphics::|Classes::|Scktcomp::|Windows::|Sysutils::|System::)?)"
        R"((T[A-Z]\w*|String|AnsiString|HDC|RECT|FILE)\s*(\*?)\s*(\w+)\s*(?=[;,=)\[]))");
    std::map<std::string, std::string> types;
    for (auto it = std::sregex_iterator(code.begin(), code.end(), declaration); it != std::sregex_iterator(); ++it) {
        const std::string name = (*it)[3].str();
        if (!Keywords().contains(name)) {
            types[name] = (*it)[1].str();
        }
    }
    return types;
}

// One step of a member access: a name, an optional [index], then -> or . (blanks around each part allowed).
struct Step {
    std::size_t word;
    std::size_t wordEnd;
    std::size_t end;
};

std::optional<Step> StepAt(std::string_view code, std::size_t at)
{
    const std::size_t wordEnd = WordEnd(code, at);
    if (wordEnd == at) {
        return std::nullopt;
    }
    std::size_t i = BlankEnd(code, wordEnd);
    const auto arrow = [&](std::size_t from) -> std::optional<std::size_t> {
        from = BlankEnd(code, from);
        if (StartsWith(code, from, "->")) {
            return BlankEnd(code, from + 2);
        }
        if (StartsWith(code, from, ".")) {
            return BlankEnd(code, from + 1);
        }
        return std::nullopt;
    };
    if (i < code.size() && code[i] == '[') {
        if (const std::size_t close = code.find(']', i + 1); close != std::string_view::npos) {
            if (const auto end = arrow(close + 1)) {
                return Step{at, wordEnd, *end};
            }
        }
    }
    if (const auto end = arrow(i)) {
        return Step{at, wordEnd, *end};
    }
    return std::nullopt;
}

std::string Key(const std::string& a, const std::string& b)
{
    return a + '\x1f' + b;
}

std::pair<std::string, std::string> SplitKey(const std::string& key)
{
    const std::size_t at = key.find('\x1f');
    return {key.substr(0, at), key.substr(at + 1)};
}

std::string Join(const std::vector<std::string>& parts, std::string_view separator)
{
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        out += (i > 0 ? std::string(separator) : std::string()) + parts[i];
    }
    return out;
}

std::string PathText(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

} // namespace

std::optional<std::string> Classify(const std::string& name)
{
    const std::pair<const Names*, const char*> tables[] = {
        {&BorlandExtensions(), "Borland language extensions"},
        {&VclTypes(), "VCL types and namespaces"},
        {&VclGlobals(), "VCL globals"},
        {&VclConstants(), "VCL constants"},
        {&FormImplicitMembers(), "TForm members (implicit this)"},
        {&SysutilsFunctions(), "SysUtils functions"},
        {&BorlandCrt(), "Borland C runtime"},
        {&IsoCrt(), "ISO C runtime"},
        {&OldStl(), "Old STL and stream headers"},
    };
    for (const auto& [table, category] : tables) {
        if (table->contains(name)) {
            return category;
        }
    }
    if (Win32Functions().contains(name)) {
        return std::string(kWin32Category);
    }
    if (Win32TypesConstants().contains(name)) {
        return "Win32 types and constants";
    }
    if (DirectMusicNames().contains(name)) {
        return "DirectMusic (COM)";
    }
    if (TdxTypes().contains(name)) {
        return "TDx component types";
    }
    for (const std::string_view prefix : kDxConstantPrefixes) {
        if (name.starts_with(prefix)) {
            return "DirectX constants";
        }
    }
    return std::nullopt;
}

void Counter::add(const std::string& key, std::size_t file)
{
    auto [at, added] = counts_.try_emplace(key);
    if (added) {
        order_.push_back(key);
    }
    ++at->second.first;
    if (at->second.second.empty() || at->second.second.back() != file) {
        at->second.second.push_back(file);
    }
}

std::size_t Counter::total() const
{
    std::size_t sum = 0;
    for (const auto& [key, entry] : counts_) {
        sum += entry.first;
    }
    return sum;
}

std::vector<std::string> Counter::mostCommon() const
{
    std::vector<std::string> keys = order_;
    std::stable_sort(keys.begin(), keys.end(),
                     [this](const std::string& a, const std::string& b) { return count(a) > count(b); });
    return keys;
}

Result Scan(const fs::path& src)
{
    std::vector<std::string> files;
    for (const auto& entry : fs::directory_iterator(src)) {
        const std::string name = PathText(entry.path().filename());
        if (name.ends_with(".cpp") || name.ends_with(".h")) {
            files.push_back(name);
        }
    }
    std::sort(files.begin(), files.end());
    Result result;
    std::vector<std::pair<std::string, std::string>> units; // name, code
    std::vector<std::string> texts;
    for (const std::string& name : files) {
        std::string text = NewlinesAsLf(tools::ReadFile(src / name));
        units.emplace_back(name, StripCommentsAndLiterals(text));
        if (name.ends_with(".cpp")) {
            ++result.cppUnits;
            result.cppLines += CountLines(text, 0, text.size());
        } else {
            ++result.headers;
        }
    }
    const Names own = ProjectNames(units);
    std::map<std::string, std::string> headerTypes;
    for (const auto& [name, code] : units) {
        if (name.ends_with(".h")) {
            for (auto& [variable, type] : DeclaredTypes(code)) {
                headerTypes[variable] = type;
            }
        }
    }
    for (std::size_t unit = 0; unit < units.size(); ++unit) {
        const std::string& code = units[unit].second;
        const std::string_view text = code;
        std::map<std::string, std::string> localTypes = headerTypes;
        for (auto& [variable, type] : DeclaredTypes(code)) {
            localTypes[variable] = type;
        }
        // every name not after -> or .
        for (std::size_t at = 0; at < text.size();) {
            if (!IsWordChar(text[at])) {
                ++at;
                continue;
            }
            const std::size_t end = WordEnd(text, at);
            const std::string name(text.substr(at, end - at));
            const std::string_view before = text.substr(at >= 2 ? at - 2 : 0, at >= 2 ? 2 : at);
            const bool afterMember = before.ends_with("->") || before.ends_with('.');
            if (IsAsciiLetterOrUnderscore(text[at]) && !afterMember && !Keywords().contains(name)) {
                if (const auto category = Classify(name)) {
                    result.idents.add(Key(*category, name), unit);
                } else if (!(own.contains(name) || IsLowerCase(name) ||
                             (name.find('_') != std::string::npos && HasNoCapital(name)))) {
                    result.unclassified.add(name, unit);
                }
            }
            at = end;
        }
        // member accesses: each receiver chain, its first name's type resolving each member in turn
        for (std::size_t at = 0; at < text.size();) {
            if (!IsWordChar(text[at])) {
                ++at;
                continue;
            }
            std::vector<Step> steps;
            for (auto step = StepAt(text, at); step; step = StepAt(text, step->end)) {
                steps.push_back(*step);
            }
            std::size_t memberStart = 0;
            std::size_t memberEnd = 0;
            if (!steps.empty() && WordEnd(text, steps.back().end) > steps.back().end) {
                memberStart = steps.back().end;
                memberEnd = WordEnd(text, memberStart);
            } else if (steps.size() >= 2) {
                memberStart = steps.back().word;
                memberEnd = steps.back().wordEnd;
                steps.pop_back();
            } else {
                at = WordEnd(text, at);
                continue;
            }
            std::vector<std::string> chain;
            chain.reserve(steps.size() + 1);
            for (const Step& step : steps) {
                chain.emplace_back(text.substr(step.word, step.wordEnd - step.word));
            }
            chain.emplace_back(text.substr(memberStart, memberEnd - memberStart));
            at = memberEnd;
            std::optional<std::string> type;
            if (const auto local = localTypes.find(chain[0]); local != localTypes.end()) {
                type = local->second;
            } else if (const auto global = GlobalTypes().find(chain[0]); global != GlobalTypes().end()) {
                type = global->second;
            }
            if (chain[0] == "MainForm" || chain[0] == "this") {
                type = "TMainForm";
            }
            for (std::size_t i = 1; i < chain.size() && type; ++i) {
                const std::string& member = chain[i];
                // A game field that shares a name with a String or VCL variable elsewhere is the game's, not the
                // platform's: platform members are CamelCase, except the plain C struct fields.
                if (*type == "String" && !StringMembers().contains(member)) {
                    break;
                }
                if (!CStructTypes().contains(*type) && *type != "TMainForm" && !IsUpperChar(member[0]) &&
                    member != "c_str") {
                    break;
                }
                if ((IsExternalType(*type) && *type != "TMainForm") ||
                    (*type == "TMainForm" && !own.contains(member) && IsUpperChar(member[0]))) {
                    result.members.add(Key(*type, member), unit);
                    const auto next = MemberTypes().find({*type, member});
                    type = next == MemberTypes().end() ? std::nullopt : std::optional(next->second);
                } else if (*type == "TMainForm") {
                    const auto next = headerTypes.find(member);
                    type = next == headerTypes.end() ? std::nullopt : std::optional(next->second);
                } else {
                    break;
                }
            }
        }
    }
    return result;
}

std::string Render(const Result& result, const std::string& source)
{
    std::vector<std::string> lines = {"<!-- generated by verity-clientdev inventory; do not edit by hand -->", ""};
    lines.push_back("Source: `" + source + "` \xe2\x80\x94 " + std::to_string(result.cppUnits) + " .cpp (" +
                    std::to_string(result.cppLines) + " lines), " + std::to_string(result.headers) + " .h.");
    lines.emplace_back();
    struct Row {
        std::string name;
        std::size_t count;
    };
    std::map<std::string, std::vector<Row>> byCategory;
    for (const std::string& key : result.idents.keys()) {
        const auto [category, name] = SplitKey(key);
        byCategory[category].push_back({name, result.idents.count(key)});
    }
    lines.emplace_back("## Summary by category");
    lines.emplace_back();
    lines.emplace_back("| category | distinct names | uses |");
    lines.emplace_back("|---|---:|---:|");
    const auto sum = [](const std::vector<Row>& rows) {
        std::size_t total = 0;
        for (const Row& row : rows) {
            total += row.count;
        }
        return total;
    };
    for (const std::string& category : CategoryOrder()) {
        const std::vector<Row>& rows = byCategory[category];
        lines.push_back("| " + category + " | " + std::to_string(rows.size()) + " | " + std::to_string(sum(rows)) +
                        " |");
    }
    std::vector<std::string> typeOrder;
    std::map<std::string, std::vector<Row>> byType;
    for (const std::string& key : result.members.keys()) {
        const auto [type, member] = SplitKey(key);
        if (!byType.contains(type)) {
            typeOrder.push_back(type);
        }
        byType[type].push_back({member, result.members.count(key)});
    }
    std::size_t memberNames = 0;
    for (const auto& [type, rows] : byType) {
        memberNames += rows.size();
    }
    lines.push_back("| members of platform types (below) | " + std::to_string(memberNames) + " | " +
                    std::to_string(result.members.total()) + " |");
    lines.push_back("| unclassified | " + std::to_string(result.unclassified.keys().size()) + " | " +
                    std::to_string(result.unclassified.total()) + " |");
    lines.emplace_back();
    const auto ranked = [](std::vector<Row> rows) {
        std::sort(rows.begin(), rows.end(),
                  [](const Row& a, const Row& b) { return a.count != b.count ? a.count > b.count : a.name < b.name; });
        return rows;
    };
    for (const std::string& category : CategoryOrder()) {
        const std::vector<Row> rows = ranked(byCategory[category]);
        if (rows.empty()) {
            continue;
        }
        const bool win32 = category == kWin32Category;
        lines.push_back("## " + category);
        lines.emplace_back();
        lines.push_back(std::string("| name | uses | files |") + (win32 ? " library |" : ""));
        lines.push_back(std::string("|---|---:|---:|") + (win32 ? "---|" : ""));
        for (const Row& row : rows) {
            const std::size_t files = result.idents.files(Key(category, row.name));
            lines.push_back("| `" + Utf8(row.name) + "` | " + std::to_string(row.count) + " | " +
                            std::to_string(files) + " |" + (win32 ? " " + Win32Functions().at(row.name) + " |" : ""));
        }
        lines.emplace_back();
    }
    lines.emplace_back("## Members used on platform types");
    lines.emplace_back();
    lines.emplace_back("Each row is a property or method the stand-in class must provide with the original meaning. "
                       "`TMainForm` rows are inherited `TForm` members.");
    lines.emplace_back();
    std::stable_sort(typeOrder.begin(), typeOrder.end(),
                     [&](const std::string& a, const std::string& b) { return sum(byType[a]) > sum(byType[b]); });
    for (const std::string& type : typeOrder) {
        const std::vector<Row> rows = ranked(byType[type]);
        lines.push_back("### " + Utf8(type) + " \xe2\x80\x94 " + std::to_string(rows.size()) + " members, " +
                        std::to_string(sum(rows)) + " uses");
        lines.emplace_back();
        std::vector<std::string> parts;
        parts.reserve(rows.size());
        for (const Row& row : rows) {
            parts.push_back("`" + Utf8(row.name) + "` " + std::to_string(row.count));
        }
        lines.push_back(Join(parts, ", "));
        lines.emplace_back();
    }
    if (!result.unclassified.empty()) {
        lines.emplace_back("## Unclassified");
        lines.emplace_back();
        std::vector<std::string> parts;
        for (const std::string& name : result.unclassified.mostCommon()) {
            parts.push_back("`" + Utf8(name) + "` " + std::to_string(result.unclassified.count(name)));
        }
        lines.push_back(Join(parts, ", "));
        lines.emplace_back();
    }
    return Join(lines, "\n");
}

int Command(const std::vector<std::string>& args)
{
    const Arguments parsed(args, {{"--out", true}, {"--unclassified"}}, 1);
    if (parsed.positional().empty()) {
        throw UsageError("the archive's GameClient/src folder is required");
    }
    const fs::path src(parsed.positional()[0]);
    const Result result = Scan(src);
    if (parsed.has("--unclassified")) {
        std::string text;
        for (const std::string& name : result.unclassified.mostCommon()) {
            text += Utf8(name) + " " + std::to_string(result.unclassified.count(name)) + "\n";
        }
        std::fwrite(text.data(), 1, text.size(), stdout);
        return result.unclassified.empty() ? 0 : 1;
    }
    // The archive's own path for the source line: 0.0.x/0.0.28/GameClient/src or 0.3.x/GameClient/src.
    bool is03 = false;
    for (const fs::path& part : fs::absolute(src).lexically_normal()) {
        is03 = is03 || part == "0.3.x";
    }
    const std::string text =
        Render(result, std::string("endless-online-archive/") + (is03 ? "0.3.x" : "0.0.x/0.0.28") + "/GameClient/src") +
        "\n";
    if (const auto out = parsed.value("--out")) {
        tools::WriteFile(*out, text);
    } else {
        std::fwrite(text.data(), 1, text.size(), stdout);
    }
    return result.unclassified.empty() ? 0 : 1;
}

} // namespace verity::clientdev::inventory
