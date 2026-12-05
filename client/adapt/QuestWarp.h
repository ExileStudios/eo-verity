// A quest dialog left open across a warp (docs/client/ADAPTATIONS.md A043; the site's `fixes.warpClosesQuestDialog`,
// Fixes.h). Both clients.
//
// The original server's warp accept, to another map and on the same map, and its map file request (Warp Take) set
// the player's session token to -1 [code: server Packets.cpp OP_MAP AC_CONFIRM and AC_TAKE]. A quest dialog's answer
// (Quest Confirm) must carry the token of the dialog it answers, and one that does not is refused by closing the
// connection [code: Packets.cpp OP_QUEST]. The clients close the trade, chest, guild, (K) crafter, shop and bank
// windows on a warp request but leave a quest dialog open [code: both trees' Packetproces.cpp OP_MAP AC_REQUEST]: a
// player who reads a dialog beside a warp for 12 seconds (the server's idle warp) and then clicks a link was
// disconnected. Found by the bots on eshost, Dec 2 2026 (BACKLOG 1.3.1 item 14); the author chose this client fix.
#pragma once

// MapController::AcceptPendingWarp and PacketProcessor's OP_MAP AC_SET, right before each first sends the warp accept
// (A043). With the fix on, a quest dialog open then is closed: the accept ends its token on the server. A dialog the
// server sends after the accept is a new one with a new token and is left open, as is every dialog with the fix off.
void VerityWarpAccepted();
