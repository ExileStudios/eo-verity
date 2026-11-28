// For the page's touch layer (client/web/verity-touch.js), in every browser build: after each mouse button's press
// or release the game draws its next frame, so what the click changed shows at once. The original draws a frame only
// when something asks for one (MainForm->redraw_needed, the cursor's tile changing, a figure moving: TMainForm.cpp
// OnIdle, 0.3.29K's RenderMainLoop_Game), and not every click asks: the shop's menu turns to its buy, sell or craft
// list without it (ShopController::MouseDown). A mouse is never still for long, so its next move drew the change; a
// finger has no hover, nothing moves between two taps, and the list showed only with the next tap, which also landed
// on its first item. Asking for the frame here covers every window and menu alike. It draws only: what the game does
// is unchanged, and the frame is the one the next move of the mouse would have drawn
// (ADAPTATIONS: Touch devices, a click draws its result).
#include <vcl.h>
#pragma hdrstop

#if defined(__EMSCRIPTEN__)

#include "Tmainform.h"

#include <verity/legacy/Loop.h>

namespace {

void AskForFrame()
{
    if (MainForm)
        MainForm->redraw_needed = true;
}

const bool kInstalled = [] {
    verity::legacy::AddMouseButtonHook(AskForFrame);
    return true;
}();

} // namespace

#endif
