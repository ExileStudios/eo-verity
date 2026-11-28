// The 0.3.29K window menu as the page reads and drives it (platform/src/legacy-0.3/Legacy03.cpp): K's own way of
// building it (TMainForm's constructor and UpdateSystemMenu), the JSON the page gets, the revision that tells it to
// read again, and a WM_SYSCOMMAND reaching a form's message map through the base class, as Windows' did.
#include <vcl.h>

#include <Forms.hpp>

#include <doctest/doctest.h>

#include <string>

namespace {

// A form with K's message map (Tmainform.h): it records the commands it gets.
struct MenuForm : public TForm {
    int last_command = 0;
    explicit MenuForm(TComponent* owner) : TForm(owner) {}
    void __fastcall WMSysCommand(TWMSysCommand& message) { last_command = message.CmdType; }
    BEGIN_MESSAGE_MAP
    VCL_MESSAGE_HANDLER(WM_SYSCOMMAND, TWMSysCommand, WMSysCommand)
    END_MESSAGE_MAP(TForm)
};

} // namespace

TEST_CASE("K's window menu: the page's JSON follows the tables, and each change bumps the revision")
{
    HMENU size = CreatePopupMenu();
    InsertMenuA(size, 0, MF_BYPOSITION, 170, "Scale: 1x");
    InsertMenuA(size, 1, MF_BYPOSITION, 171, "Scale: 2x");
    HMENU game = CreatePopupMenu();
    InsertMenuA(game, 0, MF_BYPOSITION, 184, "Drop bars \"Damage\"");
    InsertMenuA(game, 1, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
    InsertMenuA(game, 2, MF_BYPOSITION, 192, "Refresh (F12)");
    HMENU system = GetSystemMenu(nullptr, 0);
    InsertMenuA(system, 5, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
    // K inserts each submenu at 6, so the last one inserted comes first.
    InsertMenuA(system, 6, MF_POPUP | MF_BYPOSITION, reinterpret_cast<UINT_PTR>(size), "Size");
    InsertMenuA(system, 6, MF_POPUP | MF_BYPOSITION, reinterpret_cast<UINT_PTR>(game), "Game");

    const unsigned before = verity::legacy::MenuRevision();
    CheckMenuRadioItem(size, 170, 171, 171, MF_BYCOMMAND);
    CheckMenuItem(game, 184, MF_BYCOMMAND | MF_CHECKED);
    CHECK(verity::legacy::MenuRevision() == before + 2);

    // Windows' own items, K's separator at 5, its submenus at 6 (the last inserted first), then Close.
    const std::string command = ",\"checked\":false,\"radio\":false}";
    CHECK(verity::legacy::SystemMenuJson() ==
          "[{\"id\":61728,\"text\":\"&Restore\"" + command + ",{\"id\":61456,\"text\":\"&Move\"" + command +
              ",{\"id\":61440,\"text\":\"&Size\"" + command + ",{\"id\":61472,\"text\":\"Mi&nimize\"" + command +
              ",{\"id\":61488,\"text\":\"Ma&ximize\"" + command +
              ",{\"separator\":true},"
              "{\"text\":\"Game\",\"items\":["
              "{\"id\":184,\"text\":\"Drop bars \\\"Damage\\\"\",\"checked\":true,\"radio\":false},"
              "{\"separator\":true},"
              "{\"id\":192,\"text\":\"Refresh (F12)\"" +
              command +
              "]},"
              "{\"text\":\"Size\",\"items\":["
              "{\"id\":170,\"text\":\"Scale: 1x\",\"checked\":false,\"radio\":true},"
              "{\"id\":171,\"text\":\"Scale: 2x\",\"checked\":true,\"radio\":true}]},"
              "{\"separator\":true},"
              "{\"id\":61536,\"text\":\"&Close\\u0009Alt+F4\"" +
              command + "]");
}

TEST_CASE("K's window menu: WM_SYSCOMMAND sent to a form as TForm reaches the form's own message map")
{
    MenuForm form(nullptr);
    TForm& as_form = form;
    TWMSysCommand message{};
    message.Msg = WM_SYSCOMMAND;
    message.CmdType = 183;
    as_form.Dispatch(&message);
    CHECK(form.last_command == 183);

    // A message the map does not handle goes down to TObject's, which ignores it.
    TMessage other{};
    other.Msg = 0x0010; // WM_CLOSE
    as_form.Dispatch(&other);
    CHECK(form.last_command == 183);
}
