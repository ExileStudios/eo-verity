// The Win32 and VCL stand-ins whose results the player can tell apart from Windows (docs/client/ADAPTATIONS.md,
// platform stand-ins): the drive serial, the computer name, opening a web page, moving the pointer and the registry.
#include <vcl.h>

#include <Controls.hpp>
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
