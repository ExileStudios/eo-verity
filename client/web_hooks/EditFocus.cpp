// For the page's touch layer (client/web/verity-touch.js), in every browser build: after each pass, the game's text
// boxes as the game holds them, so the phone keyboard can follow the game's own focus. On any change the window gets a
//   verity-edit event, detail { caret: bool, boxes: [{ id, x, y, width, height, focused }] }
// (game coordinates, 640 x 480; only the boxes on screen). It reads the game's state and changes nothing
// (ADAPTATIONS: Touch devices, the keyboard follows the game's text boxes).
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

void PublishEdits()
{
    if (!MainForm || !MainForm->edits)
        return;
    std::vector<int> boxes;
    for (const Edit& edit : MainForm->edits->edits) {
        if (edit.visible)
            boxes.insert(boxes.end(), {edit.id, edit.x, edit.y, edit.width, edit.height, edit.focused ? 1 : 0});
    }
    const int caret = MainForm->edits->caret_enabled ? 1 : 0;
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
