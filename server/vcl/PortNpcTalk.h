// A-NPCTALK: the application gives the units' npc talk hooks (verity_port.h) the operator's settings.
#pragma once

#include "npctalk/NpcTalk.h"

namespace verity::port {

// [game] npc_talk_*; the defaults are the original's. Setting them forgets the lines said so far.
void SetNpcTalkSettings(const npctalk::Settings& settings);

} // namespace verity::port
