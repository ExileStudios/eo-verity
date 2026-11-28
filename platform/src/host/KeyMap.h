// SDL scancodes as the codes the original read: DirectInput scan codes (DIK_*) for the keyboard state, and Windows
// virtual-key codes (VK_*) for the form's OnKeyDown.
#pragma once

#include <SDL3/SDL_scancode.h>

namespace verity::host {

// The DIK code of a key, 0 for a key DirectInput's keyboard did not report.
int DikFromScancode(SDL_Scancode scancode);

// The VK code of a key, 0 when it has none.
int VirtualKeyFromScancode(SDL_Scancode scancode);

} // namespace verity::host
