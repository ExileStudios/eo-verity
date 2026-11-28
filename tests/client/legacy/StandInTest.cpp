// The Win32 and VCL stand-ins whose results the player can tell apart from Windows (docs/client/ADAPTATIONS.md,
// platform stand-ins): the drive serial, the computer name, opening a web page, moving the pointer and the registry.
#include <vcl.h>

#include <Controls.hpp>
#include <Graphics.hpp>
#include <Registry.hpp>

#include <compat/Paths.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

TEST_CASE("GetVolumeInformation gives the fixed serial on every machine")
{
    DWORD serial = 0;
    DWORD max_component_length = 0;
    DWORD flags = 1;
    char volume_name[16] = "x";
    char file_system[16] = "";
    CHECK(GetVolumeInformationA("C:\\", volume_name, sizeof volume_name, &serial, &max_component_length, &flags,
                                file_system, sizeof file_system) != 0);
    CHECK(serial == 0x0EB0C0DEU);
    CHECK(volume_name[0] == '\0');
    CHECK(max_component_length == 255);
    CHECK(flags == 0);
    CHECK(std::strcmp(file_system, "NTFS") == 0);
}

TEST_CASE("GetComputerName gives VERITY, with Windows' rules for a short buffer")
{
    char name[16] = "";
    DWORD size = sizeof name;
    CHECK(GetComputerNameA(name, &size) != 0);
    CHECK(std::strcmp(name, "VERITY") == 0);
    CHECK(size == 6);

    char tiny[6] = "";
    DWORD tiny_size = sizeof tiny;
    CHECK(GetComputerNameA(tiny, &tiny_size) == 0);
    CHECK(tiny_size == 7);
}

TEST_CASE("ShellExecute opens nothing and reports success")
{
    const HINSTANCE result =
        ShellExecuteA(nullptr, "open", "http://www.endless-online.com", nullptr, nullptr, SW_SHOWNORMAL);
    CHECK(reinterpret_cast<std::uintptr_t>(result) > 32);
}

TEST_CASE("SetCursorPos moves only the position the game reads back")
{
    CHECK(SetCursorPos(123, 45) != 0);
    CHECK(Mouse->GetCursorPos().x == 123);
    CHECK(Mouse->GetCursorPos().y == 45);
}

// On the web the registry file lives in the page's persistent folder (/persist, kept in IndexedDB), which the node
// runner of these tests does not have; the browser sessions of tests/e2e read and write it there.
#if !defined(__EMSCRIPTEN__)
TEST_CASE("TRegIniFile keeps an integer per section and name, names in any case")
{
    const char* store = "./verity-registry.txt"; // the native registry file, in the folder the tests run in
    (std::remove)(store);
    {
        TRegIniFile registry("Software\\EO Verity Test");
        registry.WriteInteger("Window", "Left", 17);
    }
    TRegIniFile registry("Software\\EO Verity Test");
    CHECK(registry.ReadInteger("Window", "Left", -1) == 17);
    CHECK(registry.ReadInteger("WINDOW", "left", -1) == 17);
    CHECK(registry.ReadInteger("Window", "Top", -1) == -1);
    (std::remove)(store);
}

TEST_CASE("TRegIniFile keeps text values beside the integers, any byte in them")
{
    const char* store = "./verity-registry.txt";
    (std::remove)(store);
    {
        TRegIniFile registry("Software\\EO Verity Test");
        registry.WriteInteger("", "Left", 17);
        registry.WriteString("", "Slot1", "1:23\tback\\slash\nnext");
        registry.WriteString("Hotkeys", "Empty", "");
    }
    TRegIniFile registry("Software\\EO Verity Test");
    CHECK(registry.ReadString("", "slot1", "none") == AnsiString("1:23\tback\\slash\nnext"));
    CHECK(registry.ReadString("Hotkeys", "Empty", "none") == AnsiString(""));
    CHECK(registry.ReadString("", "Missing", "none") == AnsiString("none"));
    CHECK(registry.ReadInteger("", "Left", -1) == 17);
    // A string is not an integer, and an integer not a string: each keeps its own default.
    CHECK(registry.ReadInteger("", "Slot1", -1) == -1);
    CHECK(registry.ReadString("", "Left", "none") == AnsiString("none"));
    (std::remove)(store);
}

TEST_CASE("Canvas Pixels can be written, as the 0.3 clients write them, and read back")
{
    Graphics::TBitmap bitmap;
    bitmap.Width = 4;
    bitmap.Height = 2;
    bitmap.Canvas->Pixels[1][1] = static_cast<Graphics::TColor>(0x00336699);
    const int read = bitmap.Canvas->Pixels[1][1];
    CHECK((read & 0xF8F8F8) == (0x00336699 & 0xF8F8F8));            // as exact as the bitmap's pixel format keeps it
    bitmap.Canvas->Pixels[9][9] = static_cast<Graphics::TColor>(0); // off the bitmap: nothing happens
    CHECK(static_cast<int>(bitmap.Canvas->Pixels[9][9]) == -1);
}
#endif

TEST_CASE("A path under a folder that cannot be listed is kept as written")
{
    // The game's paths are matched without case, folder by folder (compat::ResolvePath). Under the node runner the
    // root folder answers a listing with a permission error part-way; the part is then kept as written instead of
    // the search throwing. Natively on Windows the path is already the file system's own.
    const std::string path = "/verity-no-such-folder/Screen/ENDL001.BMP";
    std::string resolved;
    CHECK_NOTHROW(resolved = compat::ResolvePath(path));
    CHECK(resolved == path);
}
