// A quest dialog left open across a warp (QuestWarp.h). Both clients.
#include <vcl.h>
#pragma hdrstop

#include "QuestWarp.h"

#include "Animationprotector.h"
#include "Ctrl_dialog.h"
#include "Fixes.h"
#include "Tmainform.h"

void VerityWarpAccepted()
{
    if (!VerityFixOn(VerityFix::WarpClosesQuestDialog))
        return;
    if (!MainForm || !MainForm->animation || !MainForm->animation->dialog)
        return;
    if (MainForm->animation->dialog->is_visible)
        MainForm->animation->dialog->Close();
}
