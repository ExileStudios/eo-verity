// The 0.3.29K units' pointers and 32-bit numbers on any pointer width (docs/client/SEMANTICS.md #21; the hunks A036
// to A040 in docs/client/ADAPTATIONS.md): each place where K keeps a pointer or a handle in an int, or counts on a
// 32-bit long, run through K's own code where it can be reached without the whole game, otherwise through the
// statements K runs, with K's types. The released clients are 32-bit; these pass there and on a 64-bit target
// (macOS arm64, Linux x86-64), where every one of them failed before the hunks and the handle tables.
#include <vcl.h>

#include "Ctrl_game.h"
#include "Ctrl_gamebars.h"
#include "Ctrl_group.h"
#include "Ctrl_interface.h"
#include "Ctrl_status.h"
#include "Gfx_alpha.h"
#include "Gfx_interface.h"
#include "Sys_npc.h"
#include "Sys_npcs.h"
#include "Tmainform.h"

#include <Clipbrd.hpp>
#include <verity/host/Host.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace {

// Zero-filled storage for an object the code under test only reads fields of, as the game's heap left them.
template <class T> T* Zeroed()
{
    void* raw = ::operator new(sizeof(T));
    std::memset(raw, 0, sizeof(T));
    return static_cast<T*>(raw);
}

class SteppedHost final : public verity::host::Host {
public:
    std::string clipboard;
    std::uint64_t now_ms = 1000;
    std::uint64_t NowMs() override { return now_ms; }
    void Sleep(std::uint32_t) override {}
    std::vector<verity::host::Event> PollEvents() override { return {}; }
    void Present(const verity::gfx::PixelBuffer&, const verity::gfx::Rect&) override {}
    std::string ClipboardText() override { return clipboard; }
    void ShowMessage(const std::string&, const std::string&) override {}
};

struct HostScope {
    SteppedHost host;
    HostScope() { verity::host::SetCurrent(&host); }
    ~HostScope() { verity::host::SetCurrent(nullptr); }
    HostScope(const HostScope&) = delete;
    HostScope& operator=(const HostScope&) = delete;
};

// The main form with what the experience bar and the group's health bars read; every other member is zero.
struct FormScope {
    HostScope host;
    TMainForm* form = nullptr;
    InterfaceController* interface = nullptr;

    FormScope()
    {
        void* raw = ::operator new(sizeof(TMainForm));
        std::memset(raw, 0, sizeof(TMainForm));
        form = new (raw) TMainForm(nullptr);
        MainForm = form;
        form->config = Zeroed<Config>();
        auto* animation = Zeroed<AnimationController>();
        animation->game = Zeroed<GameController>();
        interface = Zeroed<InterfaceController>();
        interface->status = Zeroed<StatusController>();
        interface->game_bars = Zeroed<GameBars>();
        interface->group = new GroupController();
        animation->interface_controller = interface;
        form->animation = animation;
    }
    ~FormScope() { MainForm = nullptr; }
    FormScope(const FormScope&) = delete;
    FormScope& operator=(const FormScope&) = delete;
};

// A system-memory surface of the display's format: XRGB32 windowed, RGB565 in the full-screen mode K asks for.
struct Surface {
    TDx_Draw draw;
    TDDSurfaceDesc desc;
    TDDSCaps caps;
    TDx_DrawSurface surface;

    Surface(int width, int height, bool full_screen)
    {
        draw.Create(nullptr);
        if (full_screen)
            REQUIRE(draw.SetDisplayMode(640, 480, 16, 0, 0));
        desc.Flags = DDSD_WIDTH | DDSD_HEIGHT;
        desc.SCaps = &caps;
        caps.Caps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
        desc.Width = static_cast<dword>(width);
        desc.Height = static_cast<dword>(height);
        REQUIRE(surface.Create(&desc, &draw));
    }
};

// One 16-bit or 32-bit half blend as HalfBlendBlt computes it: each channel halved, its low bit dropped first.
std::uint32_t HalfBlend(std::uint32_t dest, std::uint32_t source, std::uint32_t half_mask)
{
    return ((dest & half_mask) >> 1) + ((source & half_mask) >> 1);
}

} // namespace

TEST_CASE("A036: HalfBlendBlt reaches both surfaces' pixels through lpSurface, in 565 and in 32 bits")
{
    // Three columns: the 16-bit path blends two pixels a word and the odd third alone.
    for (const bool full_screen : {true, false}) {
        CAPTURE(full_screen);
        Surface dest(3, 2, full_screen);
        Surface source(3, 2, full_screen);
        const std::uint32_t dest_value = full_screen ? 0x0842U : 0x00204060U;
        const std::uint32_t source_value = full_screen ? 0xF7DEU : 0x00FEFEFEU;
        dest.surface.pixels().Fill(0, 0, 3, 2, dest_value);
        source.surface.pixels().Fill(0, 0, 3, 2, source_value);
        // On the heap, as the game makes it: its light tables outgrow a wasm stack.
        auto blitter = std::make_unique<ExtBlts>(&dest.surface);
        REQUIRE(blitter->pixel_format == (full_screen ? 565 : 32));
        TRect whole(0, 0, 3, 2);
        blitter->HalfBlendBlt(0, 0, &dest.surface, &source.surface, &whole);
        const std::uint32_t expected = HalfBlend(dest_value, source_value, full_screen ? 0xF7DEU : 0xFEFEFEU);
        for (int y = 0; y < 2; y++)
            for (int x = 0; x < 3; x++)
                CHECK(dest.surface.pixels().Get(x, y) == expected);
    }
}

TEST_CASE("A037: Npcs::SortByPosition swaps the npc pointers whole, in drawing order by y and then x")
{
    auto npcs = std::make_unique<Npcs>(0);
    const std::pair<int, int> places[] = {{4, 9}, {7, 2}, {1, 9}, {3, 2}, {5, 5}};
    std::vector<Npc*> made;
    for (const auto& [x, y] : places) {
        auto* npc = new Npc(static_cast<int>(made.size()));
        npc->x = x;
        npc->y = y;
        npcs->npcs.push_back(npc);
        made.push_back(npc);
    }
    npcs->SortByPosition();
    // (3,2) (7,2) (5,5) (1,9) (4,9): the same objects, moved, none lost to a cut pointer.
    const std::vector<Npc*> sorted = {made[3], made[1], made[4], made[2], made[0]};
    CHECK(npcs->npcs == sorted);
    // ~Npcs deletes each npc on the list.
}

TEST_CASE("A038: K's paste reads the clipboard's text through an unsigned int handle and an INT_PTR")
{
    HostScope scope;
    scope.host.clipboard = "hello from the clipboard";
    // KeyBoard's two paste paths (Sys_keyboard.cpp), statement for statement, with K's types.
    unsigned int clip_handle;
    INT_PTR clip_text;
    unsigned int clip_memory;
    String pasted;
    Clipboard()->Open();
    clip_handle = (unsigned int)Clipboard()->GetAsHandle(CF_TEXT);
    clip_memory = clip_handle;
    clip_text = (INT_PTR)GlobalLock((void*)clip_memory);
    pasted = (char*)clip_text;
    GlobalUnlock((void*)clip_memory);
    Clipboard()->Close();
    CHECK(clip_handle != 0);
    CHECK(pasted == "hello from the clipboard");

    // A second paste frees the first block; its number names the new one.
    scope.host.clipboard = "again";
    const auto second = (unsigned int)Clipboard()->GetAsHandle(CF_TEXT);
    CHECK(second == clip_handle);
    CHECK(String((char*)(INT_PTR)GlobalLock((void*)second)) == "again");

    // An empty clipboard has no handle, and a null or never-issued handle locks nothing.
    scope.host.clipboard.clear();
    CHECK(Clipboard()->GetAsHandle(CF_TEXT) == nullptr);
    CHECK(GlobalLock(nullptr) == nullptr);
    CHECK(GlobalLock((void*)(INT_PTR)0x7FFF) == nullptr);
}

TEST_CASE("A039: the offscreen DC that TMainForm keeps in an INT_PTR reaches DrawGroupHealthBars' int and draws")
{
    FormScope scope;
    Surface offscreen(640, 480, false);
    scope.interface->group->members.push_back(GroupMember(1, "member", 5, 0, 50));
    auto* graphics = Zeroed<InterfaceGraphics>();
    // RenderGame_BottomPanel (TMainForm.cpp), with its types: the DC as GetDC writes it, then passed as an int.
    INT_PTR dc;
    REQUIRE(offscreen.surface.GetDC((void**)&dc));
    graphics->DrawGroupHealthBars(dc);
    CHECK(offscreen.surface.ReleaseDC((void*)dc));
    // The member's bar: 50 pixels from x 351 on row 0 (y 352 to 359), filled; nothing left of the outline.
    CHECK(offscreen.surface.pixels().Get(360, 355) != 0);
    CHECK(offscreen.surface.pixels().Get(399, 357) != 0);
    CHECK(offscreen.surface.pixels().Get(300, 355) == 0);
    // A released DC names nothing: a canvas on it draws nowhere.
    TCanvas canvas;
    canvas.Handle = (void*)dc;
    canvas.Brush->Color = clWhite;
    canvas.FillRect(TRect(0, 0, 10, 10));
    CHECK(offscreen.surface.pixels().Get(5, 5) == 0);
}

TEST_CASE("A040: the experience to the next level is a 32-bit long, wrapping as K's did, on any target")
{
    FormScope scope;
    StatusController& status = *scope.interface->status;
    // A total past 2^31 (a four-byte number the server can send) arrives negative from DecodeNumber's int; the next
    // level's start is a level-201 total, so their difference passes 2^31 and wraps in Win32's 32-bit long.
    status.skip_next_exp_gain = true;
    status.level = 200;
    const int new_experience = -2000000000;
    status.SetExperience(new_experience);
    const int next_level_start = scope.form->animation->game->GetExperienceForLevel(201);
    const auto wrapped = static_cast<std::int32_t>(static_cast<std::uint32_t>(next_level_start) -
                                                   static_cast<std::uint32_t>(new_experience));
    REQUIRE(wrapped < 0); // the case: the true difference does not fit 32 bits
    CHECK(status.experience == new_experience);
    CHECK(status.experience_to_next_level == wrapped);
    CHECK(status.next_level_experience == next_level_start);
    CHECK(IntToStr(status.experience_to_next_level) == IntToStr(wrapped));
    CHECK(sizeof(status.experience) == 4);
    CHECK(sizeof(status.experience_to_next_level) == 4);
}

TEST_CASE("K's window menu: a submenu passed as K passes it, `(unsigned int)menu`, is the same menu")
{
    // TMainForm's constructor: InsertMenuA(system_menu, 6, MF_POPUP | MF_BYPOSITION, (unsigned int)scale_menu, ...).
    HMENU scale_menu = CreatePopupMenu();
    InsertMenuA(scale_menu, 0, MF_BYPOSITION, 170, "Scale: 1x");
    HMENU holder = CreatePopupMenu();
    InsertMenuA(holder, 0, MF_POPUP | MF_BYPOSITION, (unsigned int)scale_menu, "Size");
    const auto& items = verity::legacy::MenuItems(holder);
    REQUIRE(items.size() == 1);
    CHECK(items[0].submenu == scale_menu);
    REQUIRE(verity::legacy::MenuItems(items[0].submenu).size() == 1);
    CHECK(verity::legacy::MenuItems(items[0].submenu)[0].id == 170);
    CHECK(CheckMenuItem(holder, 170, MF_BYCOMMAND | MF_CHECKED) == MF_UNCHECKED);
    CHECK(verity::legacy::MenuItems(scale_menu)[0].checked);
}

TEST_CASE("K's clock() is BCB5's 32-bit count: a wait started past 2^31 ms still lasts its time")
{
    HostScope scope;
    SteppedHost& host = scope.host;
    // The boss bar's 5 s (Ctrl_bossbar.cpp: `shown_time = clock();`, `if (clock() - shown_time > 5000)`), started
    // 24.9 days in, after the count passed 2^31 and BCB5's clock_t turned negative; and one across that point.
    for (const std::uint64_t start : {std::uint64_t{0x80000000ULL} + 3600000U, std::uint64_t{0x7FFFFFFFULL} - 2000U}) {
        CAPTURE(start);
        host.now_ms = start;
        const int shown_time = clock();
        host.now_ms = start + 5000;
        CHECK_FALSE(clock() - shown_time > 5000);
        host.now_ms = start + 5001;
        CHECK(clock() - shown_time > 5000);
    }
    CHECK(sizeof(clock()) == 4);
}
