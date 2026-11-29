// For the page's touch layer (client/web/verity-touch.js), in every browser build: after each pass, the game's text
// boxes as the game holds them, so the phone keyboard can follow the game's own focus. On any change the window gets a
//   verity-edit event, detail { caret: bool, boxes: [{ id, x, y, width, height, focused }] }
// (game coordinates, 640 x 480; only the boxes on screen). It reads the game's state and changes nothing
// (ADAPTATIONS: Touch devices, the keyboard follows the game's text boxes).
// It also tells the application loop whether the game takes typing in a text box (verity::legacy::SetTextEntry):
// while it does, a held text key holds the ticks back until its release arrives (platform TypingHold.h). On 0.3.29K's
// game screen an empty chat line is not text entry: Space attacks there, and W A S D walk when the setting is on.
#include <vcl.h>
#pragma hdrstop

#if defined(__EMSCRIPTEN__)

#include "Sys_edits.h"
#include "Tmainform.h"

#include <verity/legacy/Loop.h>

#include <emscripten/em_js.h>

#include <string>
#include <vector>

// Each box is 6 numbers: id, x, y, width, height, focused.
// clang-format off
EM_JS(void, ShowEdits, (int caret, const int* boxes, int count), {
    const list = [];
    for (let i = 0; i < count; i++) {
        const at = (boxes >> 2) + 6 * i;
        list.push({ id: HEAP32[at], x: HEAP32[at + 1], y: HEAP32[at + 2], width: HEAP32[at + 3],
            height: HEAP32[at + 4], focused: HEAP32[at + 5] !== 0 });
    }
    window.dispatchEvent(new CustomEvent('verity-edit', { detail: { caret: caret !== 0, boxes: list } }));
});
// clang-format on

namespace {

std::vector<int> last_boxes;
int last_caret = -1;

// Whether the game types the keys into a box now: the caret is on and a box on screen has the focus.
bool TakesTyping(bool caret, bool any_focused)
{
    if (!caret || !any_focused)
        return false;
#if defined(VERITY_GAME_0329K)
    if (MainForm->animation && MainForm->animation->GetScreenMode() == ScreenMode_Game &&
        MainForm->edits->GetTextLength(EditId_Chat) < 1)
        return false;
#endif
    return true;
}

void PublishEdits()
{
    if (!MainForm || !MainForm->edits) {
        verity::legacy::SetTextEntry(false);
        return;
    }
    std::vector<int> boxes;
    bool any_focused = false;
    for (const Edit& edit : MainForm->edits->edits) {
        if (edit.visible) {
            boxes.insert(boxes.end(), {edit.id, edit.x, edit.y, edit.width, edit.height, edit.focused ? 1 : 0});
            any_focused = any_focused || edit.focused;
        }
    }
    const int caret = MainForm->edits->caret_enabled ? 1 : 0;
    verity::legacy::SetTextEntry(TakesTyping(caret != 0, any_focused));
    if (boxes == last_boxes && caret == last_caret)
        return;
    last_boxes = boxes;
    last_caret = caret;
    ShowEdits(caret, boxes.data(), static_cast<int>(boxes.size() / 6));
}

const bool kInstalled = [] {
    verity::legacy::AddIdleHooks(nullptr, PublishEdits);
    return true;
}();

} // namespace

#endif
