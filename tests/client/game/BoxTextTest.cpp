// A014 (K): Modern's frames between two passes draw the text boxes over the game view as the pass does
// (client/adapt/BoxText.h), on K's own units (client_game_tests_0329k), built with the legacy prelude as in the game.
// The amount box is opened by the game's own GameController::OpenAmountBox and its number drawn by the game's own
// EditCanvas::DrawEditBoxes, on an offscreen surface with a test face for MS Sans Serif 8 whose every glyph is a solid
// block. A frame of the view draws the box over its number (TMainForm.cpp: the box's background from the control
// sheet); VerityExtraFrameDrawn is the call after an extra frame's view. The case is the author's on eshost (Dec 8
// 2026): with Modern drawing and players walking, the gold to offer in a trade blinked.
#include <vcl.h>

#include "Animationprotector.h"
#include "BoxText.h"
#include "Ctrl_game.h"
#include "Filethemes.h"
#include "Fonts.h"
#include "Gfx_edits.h"
#include "Sys_edits.h"
#include "Tmainform.h"

#include <verity/host/Host.h>
#include <verity/text/FontLibrary.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace {

constexpr int kBoxX = 100;
constexpr int kBoxY = 60;
// The view's frame: what the amount box's background leaves where the number goes.
constexpr std::uint32_t kBoxBackground = 0x00203040;
// Four solid glyphs 5 wide and 13 high: "1234" or "5000".
constexpr int kFourDigits = 4 * 5 * 13;

template <class T> T* Zeroed()
{
    void* raw = ::operator new(sizeof(T));
    std::memset(raw, 0, sizeof(T));
    return static_cast<T*>(raw);
}

class StillHost final : public verity::host::Host {
public:
    std::uint64_t NowMs() override { return 1000; }
    void Sleep(std::uint32_t) override {}
    std::vector<verity::host::Event> PollEvents() override { return {}; }
    void Present(const verity::gfx::PixelBuffer&, const verity::gfx::Rect&) override {}
    std::string ClipboardText() override { return ""; }
    void ShowMessage(const std::string&, const std::string&) override {}
};

// MS Sans Serif at 8 points, every glyph a solid block 5 wide in a 6-pixel advance: any text drawn shows.
void AddSolidFace()
{
    verity::text::FaceMetrics metrics;
    metrics.height = 13;
    metrics.ascent = 11;
    std::vector<verity::text::Glyph> glyphs(256);
    for (verity::text::Glyph& glyph : glyphs) {
        glyph.advance = 6;
        glyph.width = 5;
        glyph.height = metrics.height;
        glyph.coverage.assign(static_cast<std::size_t>(glyph.width * glyph.height), 255);
    }
    verity::text::FontLibrary::Instance().Add("MS Sans Serif", 8, false,
                                              std::make_unique<verity::text::FontFace>(metrics, std::move(glyphs)));
}

// K's main form with what the amount box and the edits' drawing reach: the offscreen surface, the edits and their
// canvas, the fonts, the themes and the game controller.
struct BoxScope {
    StillHost host;
    TDx_Draw draw;
    TDDSurfaceDesc desc;
    TDDSCaps caps;
    TDx_DrawSurface surface;
    TMainForm* form = nullptr;
    GameController* game = nullptr;

    BoxScope()
    {
        verity::host::SetCurrent(&host);
        AddSolidFace();
        draw.Create(nullptr);
        desc.Flags = DDSD_WIDTH | DDSD_HEIGHT;
        desc.SCaps = &caps;
        caps.Caps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
        desc.Width = 640;
        desc.Height = 480;
        REQUIRE(surface.Create(&desc, &draw));
        void* raw = ::operator new(sizeof(TMainForm));
        std::memset(raw, 0, sizeof(TMainForm));
        form = new (raw) TMainForm(nullptr);
        MainForm = form;
        form->Dx_Draw1 = &draw;
        form->OffscreenSurface = &surface;
        form->fonts = new Fonts(true);
        form->themes = Zeroed<FileThemes>();
        form->themes->color_popup_edits = 0x00DCC8B4;
        form->edits = new Edits(0);
        form->edit_canvas = new EditCanvas();
        auto* animation = Zeroed<AnimationController>();
        game = Zeroed<GameController>();
        game->amount_box_x = kBoxX;
        game->amount_box_y = kBoxY;
        animation->game = game;
        form->animation = animation;
        // The chat's box, as the game adds it on entering (Packetproces.cpp), at the bottom panel.
        form->edits->AddEdit(EditId_Chat, EditGroup_Game, 120, 309, 470, 20);
    }
    ~BoxScope()
    {
        verity::text::FontLibrary::Instance().Clear();
        MainForm = nullptr;
        verity::host::SetCurrent(nullptr);
    }
    BoxScope(const BoxScope&) = delete;
    BoxScope& operator=(const BoxScope&) = delete;

    // The gold to offer in a trade, as the inventory's drop on the trade window opens it (Sys_mouse.cpp), the
    // number then set as typing or the slider sets it.
    void OpenTradeGold(const char* amount)
    {
        game->OpenAmountBox(AmountBoxKind_TradeAddItem, 5000, 1, 0);
        form->edits->SetText(EditId_Amount, amount);
    }

    // A frame of the view: the box drawn over where its number was (the chat's line left as it was).
    void ViewFrame() { surface.pixels().Fill(kBoxX, kBoxY, kBoxX + 265, kBoxY + 170, kBoxBackground); }

    // The pixels of the number's place (the edit at the box's 158,94, 72 by 20) the box's background no longer holds.
    int NumberInk()
    {
        int ink = 0;
        for (int y = kBoxY + 94; y < kBoxY + 114; y++) {
            for (int x = kBoxX + 158; x < kBoxX + 230; x++) {
                if (surface.pixels().Get(x, y) != kBoxBackground)
                    ink++;
            }
        }
        return ink;
    }

    // The pixels of the chat's line that are not the surface's empty background.
    int ChatInk()
    {
        int ink = 0;
        for (int y = 309; y < 329; y++) {
            for (int x = 120; x < 590; x++) {
                if (surface.pixels().Get(x, y) != 0)
                    ink++;
            }
        }
        return ink;
    }
};

} // namespace

TEST_CASE("A014 (K): the pass draws an open amount box's number on every frame: its edit stays dirty")
{
    // RenderGame_BottomPanel draws the game's edits when one is dirty; a new Edit is dirty, and only the chat's is
    // ever made clean (ConsumeDirty(EditId_Chat)). So the original never shows the box without its number.
    BoxScope scope;
    scope.OpenTradeGold("1234");
    for (int pass = 0; pass < 3; pass++) {
        scope.form->edits->ConsumeDirty(EditId_Chat);
        scope.form->edits->ConsumeTickRedraw();
        CHECK(scope.form->edits->HasDirtyEdit());
    }
    scope.ViewFrame();
    scope.form->edit_canvas->DrawEditBoxes(EditGroup_Game);
    CHECK(scope.NumberInk() == kFourDigits);
}

TEST_CASE("A014 (K): a Modern frame between two passes draws the amount box's number again after the view")
{
    BoxScope scope;
    scope.OpenTradeGold("1234");
    CHECK(VerityBoxEditShown());
    for (int frame = 0; frame < 3; frame++) {
        scope.ViewFrame();
        CHECK(scope.NumberInk() == 0); // the view's frame alone: the box without its number (the blink)
        VerityExtraFrameDrawn();
        CHECK(scope.NumberInk() == kFourDigits);
    }
}

TEST_CASE("A014 (K): the number a Modern frame draws is the one the box holds now")
{
    BoxScope scope;
    scope.OpenTradeGold("7");
    scope.ViewFrame();
    VerityExtraFrameDrawn();
    CHECK(scope.NumberInk() == 5 * 13);
    scope.form->edits->SetText(EditId_Amount, "500");
    scope.ViewFrame();
    VerityExtraFrameDrawn();
    CHECK(scope.NumberInk() == 3 * 5 * 13);
}

TEST_CASE("A014 (K): with no box over the view a Modern frame draws no text box")
{
    BoxScope scope;
    CHECK_FALSE(VerityBoxEditShown()); // the chat's box alone
    scope.form->edits->SetText(EditId_Chat, "hello");
    VerityExtraFrameDrawn();
    CHECK(scope.ChatInk() == 0);
}

TEST_CASE("A014 (K): a message box over the amount box hides its number on a Modern frame, as on the pass")
{
    // GameController::ShowMessageBox hides the amount box's edit; the original draws the number itself under a small
    // message box (DrawItemAmountText), in the view's frame.
    BoxScope scope;
    scope.OpenTradeGold("1234");
    scope.form->edits->SetVisible(EditId_Amount, false);
    CHECK_FALSE(VerityBoxEditShown());
    scope.ViewFrame();
    VerityExtraFrameDrawn();
    CHECK(scope.NumberInk() == 0);
}
