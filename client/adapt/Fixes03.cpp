// The 0.3.29K client's fixes that reach its own units (Fixes.h). The 0.3.29K tree only.
#include <vcl.h>
#pragma hdrstop

#include "Fixes.h"

#if defined(VERITY_GAME_0329K)

#include "Animationprotector.h"
#include "Ctrl_popupelement.h"
#include "Npcvalue.h"
#include "Tmainform.h"

bool VerityShowWeaknessPopup(NpcValue* npc)
{
    if (!npc) {
        if (!VerityFixOn(VerityFix::SpellPopupGuard))
            VerityOriginalFault("the weakness popup read an npc missing from the npc file");
        return false;
    }
    MainForm->animation->popup->Show(230, 244, npc->element_weakness, npc->name);
    return true;
}

#endif
