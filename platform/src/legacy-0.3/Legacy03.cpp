// The 0.3.29K units' additions to the Win32 stand-in (platform/legacy-0.3/verity_legacy_03.h): the menus as tables,
// SetPixel and clock().
//
// The window menu on the page: K builds its Size, Widget, Minimap and Game submenus into the title bar's system menu
// and acts on them in TMainForm::WMSysCommand. In the browser there is no title bar: after each change to a menu the
// table goes to the page as JSON (Module.veritySystemMenu), and the commands the player picks there
// (Module.veritySystemCommands) come back once a loop pass as the WM_SYSCOMMAND Windows sent, to the main form's
// message map (verity::legacy::AddMessageHook). client/web/verity-settings.js draws the menu.
#include <vcl.h>

#include <Forms.hpp>
#include <Graphics.hpp>

#include <verity/host/Host.h>
#include <verity/legacy/Loop.h>

#include "../legacy/HandleTable.h"

#if defined(__EMSCRIPTEN__)
#include <emscripten/em_js.h>
#endif

#include <memory>

namespace {

struct VerityMenu {
    std::vector<verity::legacy::MenuItem> items;
};

unsigned& Revision()
{
    static unsigned revision = 0;
    return revision;
}

// Every menu the program made, each HMENU a number here (HandleTable.h); they live as long as the program does, as a
// window's menus did.
verity::legacy::HandleTable<VerityMenu>& Menus()
{
    static auto* menus = new verity::legacy::HandleTable<VerityMenu>(); // never destroyed, as the menus
    return *menus;
}

VerityMenu* Menu(HMENU menu)
{
    return Menus().Find(verity::legacy::HandleNumber(menu));
}

verity::legacy::MenuItem* FindItem(HMENU handle, UINT item, UINT flags)
{
    VerityMenu* menu = Menu(handle);
    if (!menu)
        return nullptr;
    if (flags & MF_BYPOSITION)
        return item < menu->items.size() ? &menu->items[item] : nullptr;
    for (auto& entry : menu->items) {
        if (entry.id == item && !entry.submenu)
            return &entry;
        if (entry.submenu)
            if (auto* found = FindItem(entry.submenu, item, flags))
                return found;
    }
    return nullptr;
}

} // namespace

HMENU CreatePopupMenu()
{
    return verity::legacy::ToHandle<HMENU>(Menus().Add(std::make_unique<VerityMenu>()));
}

HMENU GetSystemMenu(HWND, BOOL)
{
    // Windows' own items first (a sizeable window's, as XP showed them), so K's InsertMenuA positions land where they
    // did: its separator at 5 and its submenus at 6, before Close, the last one inserted first.
    static const HMENU system_menu = [] {
        auto menu = std::make_unique<VerityMenu>();
        const std::pair<UINT, const char*> standard[] = {
            {0xF120, "&Restore"},  {0xF010, "&Move"}, {0xF000, "&Size"},         {0xF020, "Mi&nimize"},
            {0xF030, "Ma&ximize"}, {0, nullptr},      {0xF060, "&Close\tAlt+F4"}};
        for (const auto& [id, text] : standard) {
            verity::legacy::MenuItem item;
            item.id = id;
            if (text)
                item.text = text;
            menu->items.push_back(item);
        }
        return verity::legacy::ToHandle<HMENU>(Menus().Add(std::move(menu)));
    }();
    return system_menu;
}

BOOL InsertMenuA(HMENU handle, UINT position, UINT flags, UINT_PTR item, LPCSTR text)
{
    VerityMenu* menu = Menu(handle);
    if (!menu)
        return 0;
    verity::legacy::MenuItem entry;
    if (flags & MF_POPUP)
        entry.submenu = verity::legacy::ToHandle<HMENU>(item);
    else if (!(flags & MF_SEPARATOR))
        entry.id = static_cast<UINT>(item);
    if (!(flags & MF_SEPARATOR) && text)
        entry.text = text;
    entry.checked = (flags & MF_CHECKED) != 0;
    // By position, a position past the end appends; by command, the item goes before the one with that id.
    std::size_t at = menu->items.size();
    if (flags & MF_BYPOSITION) {
        at = std::min<std::size_t>(position, at);
    } else {
        for (std::size_t i = 0; i < menu->items.size(); ++i)
            if (menu->items[i].id == position && !menu->items[i].submenu) {
                at = i;
                break;
            }
    }
    menu->items.insert(menu->items.begin() + static_cast<std::ptrdiff_t>(at), std::move(entry));
    ++Revision();
    return 1;
}

DWORD CheckMenuItem(HMENU menu, UINT item, UINT check)
{
    auto* entry = FindItem(menu, item, check & MF_BYPOSITION);
    if (!entry)
        return static_cast<DWORD>(-1);
    const DWORD was = entry->checked ? MF_CHECKED : MF_UNCHECKED;
    entry->checked = (check & MF_CHECKED) != 0;
    ++Revision();
    return was;
}

BOOL CheckMenuRadioItem(HMENU handle, UINT first, UINT last, UINT check, UINT flags)
{
    VerityMenu* menu = Menu(handle);
    if (!menu)
        return 0;
    ++Revision();
    bool found = false;
    if (flags & MF_BYPOSITION) {
        for (UINT i = first; i <= last && i < menu->items.size(); ++i) {
            menu->items[i].checked = i == check;
            menu->items[i].radio = true;
            found = found || i == check;
        }
        return found ? 1 : 0;
    }
    for (UINT id = first; id <= last; ++id)
        if (auto* entry = FindItem(handle, id, MF_BYCOMMAND)) {
            entry->checked = id == check;
            entry->radio = true;
            found = found || id == check;
        }
    return found ? 1 : 0;
}

namespace verity::legacy {

const std::vector<MenuItem>& MenuItems(HMENU handle)
{
    static const std::vector<MenuItem> none;
    const VerityMenu* menu = Menu(handle);
    return menu ? menu->items : none;
}

unsigned MenuRevision()
{
    return Revision();
}

namespace {

void AppendText(std::string& json, const std::string& text)
{
    json += '"';
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            json += '\\';
            json += c;
        } else if (byte < 0x20) {
            constexpr char kHex[] = "0123456789abcdef";
            json += "\\u00";
            json += kHex[byte >> 4];
            json += kHex[byte & 0x0f];
        } else {
            json += c; // the menus' texts are ASCII (K's own literals)
        }
    }
    json += '"';
}

void AppendMenu(std::string& json, HMENU menu)
{
    json += '[';
    bool first = true;
    for (const MenuItem& item : MenuItems(menu)) {
        if (!first)
            json += ',';
        first = false;
        if (item.submenu) {
            json += "{\"text\":";
            AppendText(json, item.text);
            json += ",\"items\":";
            AppendMenu(json, item.submenu);
            json += '}';
        } else if (item.id == 0 && item.text.empty()) {
            json += "{\"separator\":true}";
        } else {
            json += "{\"id\":" + std::to_string(item.id) + ",\"text\":";
            AppendText(json, item.text);
            json += std::string(",\"checked\":") + (item.checked ? "true" : "false");
            json += std::string(",\"radio\":") + (item.radio ? "true" : "false") + '}';
        }
    }
    json += ']';
}

} // namespace

std::string SystemMenuJson()
{
    std::string json;
    AppendMenu(json, GetSystemMenu(nullptr, 0));
    return json;
}

void SendSystemCommand(UINT command)
{
    TForm* form = Application ? Application->GetMainForm() : nullptr;
    if (!form)
        return;
    TWMSysCommand message{};
    message.Msg = WM_SYSCOMMAND;
    message.CmdType = static_cast<int>(command);
    form->Dispatch(&message);
}

} // namespace verity::legacy

#if defined(__EMSCRIPTEN__)
// clang-format off
EM_JS(void, PageShowSystemMenu, (const char* json), {
    Module.veritySystemMenu = UTF8ToString(json);
});
EM_JS(int, PageTakeSystemCommand, (), {
    const queue = Module.veritySystemCommands;
    return queue && queue.length ? queue.shift() | 0 : 0;
});
// clang-format on

namespace {

// Once a loop pass: the menu to the page when it changed, then each command the page queued.
const bool kPageMenu = [] {
    verity::legacy::AddMessageHook([] {
        static unsigned shown = ~0U;
        if (shown != verity::legacy::MenuRevision() && !verity::legacy::MenuItems(GetSystemMenu(nullptr, 0)).empty()) {
            shown = verity::legacy::MenuRevision();
            PageShowSystemMenu(verity::legacy::SystemMenuJson().c_str());
        }
        for (int command = PageTakeSystemCommand(); command > 0; command = PageTakeSystemCommand())
            verity::legacy::SendSystemCommand(static_cast<UINT>(command));
    });
    return true;
}();

} // namespace
#endif

COLORREF SetPixel(HDC dc, int x, int y, COLORREF color)
{
    Graphics::TCanvas canvas;
    canvas.Handle = dc;
    canvas.SetPixel(x, y, static_cast<Graphics::TColor>(color & 0x00FFFFFFU));
    const auto set = static_cast<COLORREF>(canvas.GetPixel(x, y));
    canvas.Handle = nullptr;
    return set;
}

BOOL StretchBlt(HDC dest, int x, int y, int width, int height, HDC source, int source_x, int source_y, int source_width,
                int source_height, DWORD rop)
{
    // Only an unscaled copy between two DCs; GetDC gives no window DC, so K's one call does nothing.
    if (!dest || !source || width != source_width || height != source_height)
        return 0;
    return BitBlt(dest, x, y, width, height, source, source_x, source_y, rop);
}

LONG VerityLegacyClock()
{
    // The host's clock starts with the program, as BCB5's clock() did; its low 32 bits, as BCB5's 32-bit clock_t.
    return static_cast<LONG>(static_cast<std::uint32_t>(verity::host::Current().NowMs()));
}
