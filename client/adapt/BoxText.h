// The text boxes over K's game view on Modern's frames between two passes (docs/client/ADAPTATIONS.md A014, K; the
// author's blinking trade gold on eshost, Dec 8 2026). 0.3.29K only; always on, as Modern itself.
//
// The amount box ("How much Gold would you like to offer?", and the drop, junk, bank, shop, locker and chest
// amounts), the input box and the captcha each hold a text box of the game's group (EditGroup_Game) over the game
// view. K draws that group's text after its bottom panel (RenderGame_BottomPanel, `edits->HasDirtyEdit() ||
// edits->ConsumeTickRedraw()`) [code: K's TMainForm.cpp]. An Edit is made dirty (Sys_edit.cpp) and only the chat's
// is ever made clean again (`ConsumeDirty(EditId_Chat)`), so while such a box is open every pass draws its text
// after the view: the original never shows the box without it. Modern's frames between two passes
// (`else if (VerityDrawExtra()) RenderGame_ViewPort_Frame();`, DrawRate.h) draw the view, the box over its text,
// and not the bottom panel: while anything walked the number showed only on the passes' frames and blinked
// (the field empty on most frames). 0.0.28 is not affected: its OnIdle draws the edits on every frame, extra ones too.
#pragma once

// Whether a text box of the game's group other than the chat's shows: a box over the view is open.
bool VerityBoxEditShown();

// K's RenderMainLoop_Game, after a Modern frame between two passes has drawn the view: with a box over the view open,
// the game group's text boxes are drawn on it as the pass draws them (EditCanvas::DrawEditBoxes), so the frame shows
// what the pass's frame showed. Nothing is consumed; with no such box nothing is drawn.
void VerityExtraFrameDrawn();
