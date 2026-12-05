// The 0.3.29K window's scale (Config::scale, setup.ini's Scale, the window menu's Size: 1x to 4x), A041. On the
// desktop it is the original's: the window is 640 x 480 times the scale. In the browser the page sizes, fits and zooms
// the 640 x 480 frame itself (client/web/verity-present.js), and a larger form fought it, so the scale is always 1
// there, whatever a saved settings file holds, and the window menu offers no Size.
#pragma once

// The scale the game uses for the one it read (1 to 4): `scale` on the desktop, 1 in the browser.
int VerityWindowScale(int scale);
