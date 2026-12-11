// The text boxes over K's game view on Modern's frames between two passes (BoxText.h). 0.3.29K only.
#include <vcl.h>
#pragma hdrstop

#include "BoxText.h"

#include "Gfx_edits.h"
#include "Sys_edits.h"
#include "Tmainform.h"

bool VerityBoxEditShown()
{
    if (!MainForm || !MainForm->edits)
        return false;
    // The group is kept as text ("3"), compared with the number as DrawEditBoxes compares it.
    for (const Edit& edit : MainForm->edits->edits) {
        if (edit.visible && edit.screen_group == static_cast<int>(EditGroup_Game) && edit.id != EditId_Chat)
            return true;
    }
    return false;
}

void VerityExtraFrameDrawn()
{
#if defined(VERITY_GAME_0329K)
    if (!MainForm || !MainForm->edit_canvas || !VerityBoxEditShown())
        return;
    // As RenderGame_BottomPanel draws them: DrawEditBoxes takes the fonts' surface itself.
    MainForm->edit_canvas->DrawEditBoxes(EditGroup_Game);
#endif
}
