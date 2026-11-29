// The other players' TP drains and recoveries, the 0.3.29K client's side (docs/server/PROTOCOL-EXT.md, family 200;
// ADAPTATIONS.md A035). A stock 0.3.29K client has no handler for the family and ignores the packet.
#pragma once

#include <compat/AnsiString.h>

// The packet's family; its action is AC_LIST (18).
constexpr int kVerityFamilyTp = 200;

// PacketProcessor::DispatchPacket's last block (A035). Action AC_LIST: a kind (1 a drain, 2 a recovery), then one entry
// of five bytes per player: id (2), TP percent (1), amount (2). Each player on the screen shows the amount as a drain
// or a heal of TP (Players::ShowDamage, kind 2 or 3, as the client shows its own) and the TP bar at the percent
// (ShowManaBar, 8 passes). The own player id is skipped (the client shows its own from its own packets), and so is
// an id not on the screen; an unknown kind or another action does nothing, and bytes short of an entry are left.
void VerityShowOthersTp(int action, const System::AnsiString& packet);
