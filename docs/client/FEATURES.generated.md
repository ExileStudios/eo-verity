<!-- generated from the archive source; do not edit by hand -->

199 handler branches over 194 distinct family/action pairs in `PacketProcessor::DispatchPacket`; 9 raw-frame routes in `Client::HandleRawPacket`; 128 send operations in `PacketOperator`; 39 UI controllers.

## Server packets handled (DispatchPacket)

| # | family | action | source line | extra guard |
|---:|---|---|---:|---|
| 1 | OP_PLAY | AC_SYN1 | Packetproces.cpp:54 | |
| 2 | OP_PLAY | AC_SYN2 | Packetproces.cpp:61 | |
| 3 | OP_PLAY | AC_SYN3 | Packetproces.cpp:73 | |
| 4 | OP_PLAY | AC_SYN4 | Packetproces.cpp:85 | |
| 5 | OP_PLAY | AC_SYN5 | Packetproces.cpp:97 | |
| 6 | OP_PLAY | AC_RESULT | Packetproces.cpp:109 | |
| 7 | OP_LOGIN | AC_RESULT | Packetproces.cpp:320 | |
| 8 | OP_ACCOUNT | AC_RESULT | Packetproces.cpp:424 | |
| 9 | OP_BOOK | AC_RESULT | Packetproces.cpp:503 | `!MainForm->animation->book->is_visible` |
| 10 | OP_PAPERDOLL | AC_RESULT | Packetproces.cpp:507 | `!MainForm->animation->paperdoll->is_visible` |
| 11 | OP_PAPERDOLL | AC_SYN1 | Packetproces.cpp:509 | |
| 12 | OP_PAPERDOLL | AC_UPDATE | Packetproces.cpp:511 | |
| 13 | OP_PAPERDOLL | AC_DELETE | Packetproces.cpp:638 | |
| 14 | OP_ITEM | AC_ADD | Packetproces.cpp:767 | |
| 15 | OP_ITEM | AC_DELETE | Packetproces.cpp:780 | |
| 16 | OP_ITEM | AC_GIVE | Packetproces.cpp:785 | |
| 17 | OP_ITEM | AC_REMOVE | Packetproces.cpp:793 | |
| 18 | OP_ITEM | AC_PICKUP | Packetproces.cpp:802 | |
| 19 | OP_ITEM | AC_DROP | Packetproces.cpp:826 | |
| 20 | OP_ITEM | AC_JUNK | Packetproces.cpp:858 | |
| 21 | OP_ITEM | AC_UPDATE | Packetproces.cpp:883 | |
| 22 | OP_ITEM | AC_RESULT | Packetproces.cpp:888 | |
| 23 | OP_ITEM | AC_HIT | Packetproces.cpp:1052 | |
| 24 | OP_ITEM | AC_CONFIRM | Packetproces.cpp:1055 | |
| 25 | OP_CHARACTER | AC_SET | Packetproces.cpp:1060 | |
| 26 | OP_CHARACTER | AC_RESULT | Packetproces.cpp:1076 | |
| 27 | OP_ATTACK | AC_ERROR | Packetproces.cpp:1163 | |
| 28 | OP_ATTACK | AC_SET | Packetproces.cpp:1166 | |
| 29 | OP_GAMEBAR | AC_GROUP | Packetproces.cpp:1190 | |
| 30 | OP_GAMEBAR | AC_LIST | Packetproces.cpp:1204 | |
| 31 | OP_GAMEBAR | AC_SET | Packetproces.cpp:1224 | |
| 32 | OP_GAMEBAR | AC_UPDATE | Packetproces.cpp:1232 | |
| 33 | OP_GAMEBAR | AC_RESULT | Packetproces.cpp:1243 | |
| 34 | OP_EFFECT | AC_UPDATE | Packetproces.cpp:1266 | |
| 35 | OP_EFFECT | AC_SET | Packetproces.cpp:1277 | |
| 36 | OP_EFFECT | AC_DO | Packetproces.cpp:1287 | |
| 37 | OP_EFFECT | AC_HIT | Packetproces.cpp:1297 | |
| 38 | OP_EFFECT | AC_PUBLIC | Packetproces.cpp:1329 | |
| 39 | OP_EFFECT | AC_CAST | Packetproces.cpp:1336 | |
| 40 | OP_EFFECT | AC_TARGET | Packetproces.cpp:1350 | |
| 41 | OP_MUSIC | AC_SET | Packetproces.cpp:1380 | |
| 42 | OP_MUSIC | AC_DO | Packetproces.cpp:1385 | |
| 43 | OP_MUSIC | AC_RESULT | Packetproces.cpp:1392 | `MainForm->animation->jukebox->is_visible` |
| 44 | OP_MUSIC | AC_UPDATE | Packetproces.cpp:1399 | |
| 45 | OP_MUSIC | AC_OPEN | Packetproces.cpp:1410 | |
| 46 | OP_MUSIC | AC_PLAY | Packetproces.cpp:1428 | |
| 47 | OP_SOUND | AC_SET | Packetproces.cpp:1438 | |
| 48 | OP_MAGIC | AC_ERROR | Packetproces.cpp:1442 | |
| 49 | OP_MAGIC | AC_REQUEST | Packetproces.cpp:1445 | |
| 50 | OP_MAGIC | AC_GROUP | Packetproces.cpp:1452 | |
| 51 | OP_MAGIC | AC_TARGET | Packetproces.cpp:1488 | |
| 52 | OP_MAGIC | AC_SELF | Packetproces.cpp:1517 | |
| 53 | OP_MAGIC | AC_RESULT | Packetproces.cpp:1549 | |
| 54 | OP_MAGIC | AC_SET | Packetproces.cpp:1562 | |
| 55 | OP_DIR | AC_SET | Packetproces.cpp:1575 | |
| 56 | OP_REST | AC_RESULT | Packetproces.cpp:1589 | |
| 57 | OP_REST | AC_CLOSE | Packetproces.cpp:1605 | |
| 58 | OP_REST | AC_SET | Packetproces.cpp:1611 | |
| 59 | OP_REST | AC_DELETE | Packetproces.cpp:1626 | |
| 60 | OP_SIT | AC_RESULT | Packetproces.cpp:1636 | |
| 61 | OP_SIT | AC_CLOSE | Packetproces.cpp:1645 | |
| 62 | OP_SIT | AC_SET | Packetproces.cpp:1651 | |
| 63 | OP_SIT | AC_DELETE | Packetproces.cpp:1659 | |
| 64 | OP_PLAYER | AC_RESULT | Packetproces.cpp:1669 | |
| 65 | OP_PLAYER | AC_CAST | Packetproces.cpp:1686 | |
| 66 | OP_PLAYER | AC_SET | Packetproces.cpp:1708 | |
| 67 | OP_PLAYER | AC_UPDATE | Packetproces.cpp:1713 | |
| 68 | OP_PLAYER | AC_DELETE | Packetproces.cpp:1715 | |
| 69 | OP_PLAYERS | AC_LIST | Packetproces.cpp:1734 | |
| 70 | OP_PLAYERS | AC_RESULT | Packetproces.cpp:1736 | |
| 71 | OP_PLAYERS | AC_DELETE | Packetproces.cpp:1738 | |
| 72 | OP_PLAYERS | AC_UPDATE | Packetproces.cpp:1746 | |
| 73 | OP_PLAYERS | AC_SYN1 | Packetproces.cpp:1748 | |
| 74 | OP_PLAYERS | AC_SYN2 | Packetproces.cpp:1756 | |
| 75 | OP_PLAYERS | AC_SYN3 | Packetproces.cpp:1764 | |
| 76 | OP_RANGE | AC_RESULT | Packetproces.cpp:1773 | |
| 77 | OP_M_NPC | AC_RESULT | Packetproces.cpp:1777 | |
| 78 | OP_M_NPC | AC_HIT | Packetproces.cpp:1829 | |
| 79 | OP_M_NPC | AC_CONFIRM | Packetproces.cpp:1829 | |
| 80 | OP_M_NPC | AC_CONFIRM | Packetproces.cpp:1863 | |
| 81 | OP_M_NPC | AC_CONFIRM | Packetproces.cpp:1905 | |
| 82 | OP_NPC | AC_RESULT | Packetproces.cpp:1914 | |
| 83 | OP_NPC | AC_HIT | Packetproces.cpp:1950 | |
| 84 | OP_NPC | AC_CONFIRM | Packetproces.cpp:1950 | |
| 85 | OP_NPC | AC_CONFIRM | Packetproces.cpp:1977 | |
| 86 | OP_NPC | AC_CONFIRM | Packetproces.cpp:2016 | |
| 87 | OP_NPC | AC_UPDATE | Packetproces.cpp:2020 | |
| 88 | OP_NPC | AC_SET | Packetproces.cpp:2035 | |
| 89 | OP_NPC | AC_TALK | Packetproces.cpp:2136 | |
| 90 | OP_NPC | AC_JUNK | Packetproces.cpp:2149 | |
| 91 | OP_MOVE | AC_RESULT | Packetproces.cpp:2154 | |
| 92 | OP_MOVE | AC_SET | Packetproces.cpp:2195 | |
| 93 | OP_MOVE | AC_OPEN | Packetproces.cpp:2230 | |
| 94 | OP_MOVE | AC_CLOSE | Packetproces.cpp:2235 | |
| 95 | OP_ARENA | AC_HIT | Packetproces.cpp:2243 | |
| 96 | OP_ARENA | AC_DROP | Packetproces.cpp:2262 | |
| 97 | OP_ARENA | AC_DO | Packetproces.cpp:2274 | |
| 98 | OP_ARENA | AC_CONFIRM | Packetproces.cpp:2290 | |
| 99 | OP_CHAT | AC_HIT | Packetproces.cpp:2318 | `!MainForm->edits->chat_locked` |
| 100 | OP_CHAT | AC_RESULT | Packetproces.cpp:2327 | |
| 101 | OP_CHAT | AC_PRIVATE | Packetproces.cpp:2340 | `MainForm->config->GetAcceptPrivateMessages` |
| 102 | OP_CHAT | AC_OPEN | Packetproces.cpp:2361 | |
| 103 | OP_CHAT | AC_CAST | Packetproces.cpp:2388 | |
| 104 | OP_CHAT | AC_SYSTEM | Packetproces.cpp:2403 | |
| 105 | OP_CHAT | AC_REQUEST | Packetproces.cpp:2413 | |
| 106 | OP_CHAT | AC_LIST | Packetproces.cpp:2428 | |
| 107 | OP_CHAT | AC_GLOBAL | Packetproces.cpp:2452 | |
| 108 | OP_CHAT | AC_PLAY | Packetproces.cpp:2475 | |
| 109 | OP_CHAT | AC_SET | Packetproces.cpp:2488 | |
| 110 | OP_EMOTE | AC_SET | Packetproces.cpp:2512 | |
| 111 | OP_SECURITY | AC_SET | Packetproces.cpp:2519 | |
| 112 | OP_REFRESH | AC_RESULT | Packetproces.cpp:2527 | |
| 113 | OP_INN | AC_REQUEST | Packetproces.cpp:2540 | |
| 114 | OP_INN | AC_CONFIRM | Packetproces.cpp:2547 | |
| 115 | OP_INN | AC_DELETE | Packetproces.cpp:2564 | |
| 116 | OP_INN | AC_RESULT | Packetproces.cpp:2576 | |
| 117 | OP_INN | AC_OPEN | Packetproces.cpp:2591 | |
| 118 | OP_BANK | AC_RESULT | Packetproces.cpp:2607 | |
| 119 | OP_BANK | AC_OPEN | Packetproces.cpp:2619 | |
| 120 | OP_BARBER | AC_OPEN | Packetproces.cpp:2629 | |
| 121 | OP_BARBER | AC_UPDATE | Packetproces.cpp:2634 | |
| 122 | OP_LAW | AC_RESULT | Packetproces.cpp:2649 | |
| 123 | OP_LAW | AC_OPEN | Packetproces.cpp:2708 | |
| 124 | OP_PRIEST | AC_RESULT | Packetproces.cpp:2716 | |
| 125 | OP_PRIEST | AC_OPEN | Packetproces.cpp:2776 | |
| 126 | OP_PRIEST | AC_REQUEST | Packetproces.cpp:2784 | |
| 127 | OP_GUILD | AC_REMOVE | Packetproces.cpp:2797 | |
| 128 | OP_GUILD | AC_SELL | Packetproces.cpp:2805 | `MainForm->animation->guild->is_visible` |
| 129 | OP_GUILD | AC_BUY | Packetproces.cpp:2817 | |
| 130 | OP_GUILD | AC_GET | Packetproces.cpp:2834 | `MainForm->animation->guild->is_visible` |
| 131 | OP_GUILD | AC_RANK | Packetproces.cpp:2842 | `MainForm->animation->guild->is_visible` |
| 132 | OP_GUILD | AC_PRIVATE | Packetproces.cpp:2852 | |
| 133 | OP_GUILD | AC_PUBLIC | Packetproces.cpp:2871 | |
| 134 | OP_GUILD | AC_RESULT | Packetproces.cpp:2930 | |
| 135 | OP_GUILD | AC_CONFIRM | Packetproces.cpp:3069 | |
| 136 | OP_GUILD | AC_UPDATE | Packetproces.cpp:3077 | |
| 137 | OP_GUILD | AC_NEW | Packetproces.cpp:3092 | |
| 138 | OP_GUILD | AC_REQUEST | Packetproces.cpp:3117 | `!MainForm->animation->game->large_box_visible` |
| 139 | OP_GUILD | AC_OPEN | Packetproces.cpp:3138 | |
| 140 | OP_MSGBOARD | AC_OPEN | Packetproces.cpp:3146 | |
| 141 | OP_MSGBOARD | AC_SET | Packetproces.cpp:3155 | |
| 142 | OP_SHOP | AC_NEW | Packetproces.cpp:3160 | |
| 143 | OP_SHOP | AC_SELL | Packetproces.cpp:3211 | |
| 144 | OP_SHOP | AC_BUY | Packetproces.cpp:3234 | |
| 145 | OP_SHOP | AC_OPEN | Packetproces.cpp:3257 | |
| 146 | OP_TRADE | AC_DO | Packetproces.cpp:3300 | |
| 147 | OP_TRADE | AC_RESULT | Packetproces.cpp:3383 | |
| 148 | OP_TRADE | AC_CAST | Packetproces.cpp:3383 | |
| 149 | OP_TRADE | AC_CAST | Packetproces.cpp:3386 | `MainForm->animation->trade->trade_locked` |
| 150 | OP_TRADE | AC_UPDATE | Packetproces.cpp:3458 | |
| 151 | OP_TRADE | AC_HIT | Packetproces.cpp:3485 | |
| 152 | OP_TRADE | AC_CLOSE | Packetproces.cpp:3493 | |
| 153 | OP_TRADE | AC_OPEN | Packetproces.cpp:3511 | |
| 154 | OP_TRADE | AC_REQUEST | Packetproces.cpp:3539 | `MainForm->config->GetAcceptRequests` |
| 155 | OP_GROUP | AC_GROUP | Packetproces.cpp:3558 | |
| 156 | OP_GROUP | AC_DELETE | Packetproces.cpp:3584 | |
| 157 | OP_GROUP | AC_ADD | Packetproces.cpp:3604 | |
| 158 | OP_GROUP | AC_LIST | Packetproces.cpp:3626 | |
| 159 | OP_GROUP | AC_CLOSE | Packetproces.cpp:3631 | |
| 160 | OP_GROUP | AC_NEW | Packetproces.cpp:3636 | |
| 161 | OP_GROUP | AC_REQUEST | Packetproces.cpp:3646 | `MainForm->config->GetAcceptRequests` |
| 162 | OP_GROUP | AC_RESULT | Packetproces.cpp:3672 | |
| 163 | OP_GROUP | AC_UPDATE | Packetproces.cpp:3703 | |
| 164 | OP_DOOR | AC_OPEN | Packetproces.cpp:3712 | |
| 165 | OP_DOOR | AC_CLOSE | Packetproces.cpp:3719 | |
| 166 | OP_LOCKER | AC_HIT | Packetproces.cpp:3733 | |
| 167 | OP_LOCKER | AC_BUY | Packetproces.cpp:3746 | |
| 168 | OP_LOCKER | AC_OPEN | Packetproces.cpp:3762 | |
| 169 | OP_LOCKER | AC_RESULT | Packetproces.cpp:3789 | |
| 170 | OP_LOCKER | AC_PICKUP | Packetproces.cpp:3818 | |
| 171 | OP_CHEST | AC_HIT | Packetproces.cpp:3850 | |
| 172 | OP_CHEST | AC_OPEN | Packetproces.cpp:3853 | |
| 173 | OP_CHEST | AC_UPDATE | Packetproces.cpp:3877 | |
| 174 | OP_CHEST | AC_RESULT | Packetproces.cpp:3896 | |
| 175 | OP_CHEST | AC_PICKUP | Packetproces.cpp:3925 | |
| 176 | OP_CHEST | AC_CLOSE | Packetproces.cpp:3954 | |
| 177 | OP_SKILL | AC_RESULT | Packetproces.cpp:3979 | |
| 178 | OP_SKILL | AC_JUNK | Packetproces.cpp:3999 | |
| 179 | OP_SKILL | AC_GET | Packetproces.cpp:4028 | |
| 180 | OP_SKILL | AC_DELETE | Packetproces.cpp:4043 | |
| 181 | OP_SKILL | AC_CONFIRM | Packetproces.cpp:4055 | |
| 182 | OP_SKILL | AC_SET | Packetproces.cpp:4065 | |
| 183 | OP_SKILL | AC_OPEN | Packetproces.cpp:4086 | |
| 184 | OP_ADMIN | AC_RESULT | Packetproces.cpp:4127 | |
| 185 | OP_ADMIN | AC_PRIVATE | Packetproces.cpp:4145 | |
| 186 | OP_ADMIN | AC_LIST | Packetproces.cpp:4160 | |
| 187 | OP_ADMIN | AC_DELETE | Packetproces.cpp:4182 | |
| 188 | OP_ADMIN | AC_UPDATE | Packetproces.cpp:4188 | |
| 189 | OP_SYSTEM | AC_CONFIRM | Packetproces.cpp:4197 | |
| 190 | OP_SYSTEM | AC_OPEN | Packetproces.cpp:4217 | |
| 191 | OP_SYSTEM | AC_CLOSE | Packetproces.cpp:4223 | `MainForm->animation->GetScreenMode() == ScreenMode_Game` |
| 192 | OP_SYSTEM | AC_SYN2 | Packetproces.cpp:4246 | |
| 193 | OP_QUEST | AC_PUBLIC | Packetproces.cpp:4264 | |
| 194 | OP_QUEST | AC_TALK | Packetproces.cpp:4286 | |
| 195 | OP_QUEST | AC_LIST | Packetproces.cpp:4345 | |
| 196 | OP_MAP | AC_NEW | Packetproces.cpp:4368 | |
| 197 | OP_MAP | AC_SET | Packetproces.cpp:4391 | |
| 198 | OP_MAP | AC_UPDATE | Packetproces.cpp:4403 | |
| 199 | OP_MAP | AC_REQUEST | Packetproces.cpp:4452 | |

## Raw frames routed into DispatchPacket (HandleRawPacket)

| family | action | source line |
|---|---|---:|
| OP_MAP | AC_SET | Packetcontrols.cpp:219 |
| OP_PLAY | AC_SYN1 | Packetcontrols.cpp:221 |
| OP_PLAY | AC_SYN2 | Packetcontrols.cpp:223 |
| OP_PLAY | AC_SYN3 | Packetcontrols.cpp:225 |
| OP_PLAY | AC_SYN4 | Packetcontrols.cpp:227 |
| OP_PLAY | AC_SYN5 | Packetcontrols.cpp:229 |
| OP_PLAYERS | AC_LIST | Packetcontrols.cpp:231 |
| OP_MAP | AC_NEW | Packetcontrols.cpp:233 |
| OP_PLAYERS | AC_RESULT | Packetcontrols.cpp:235 |

## Client packets sent (PacketOperator)

| # | operation | sends | purpose (source comment) | line |
|---:|---|---|---|---:|
| 1 | `RequestAccountNameCheck` | OP_ACCOUNT/AC_REQUEST | Sends the account name on its own, before SendAccountCreate sends the whole form. | 21 |
| 2 | `SendFindPlayer` | OP_PLAYERS/AC_CONFIRM | Asks where a player is; the caller sends names of 4 to 16 letters. | 28 |
| 3 | `SendAccountCreate` | OP_ACCOUNT/AC_NEW | Sends the new account form; the computer name and the serial number of drive c: go with it. | 35 |
| 4 | `SendChangePassword` | OP_ACCOUNT/AC_UPDATE | Sends the account name, the old password and the new one, each ended by a byte of 255. | 81 |
| 5 | `RequestCharacterCreate` | OP_CHARACTER/AC_REQUEST | Asks to open the new character form. | 94 |
| 6 | `RequestCharacterDelete` | OP_CHARACTER/AC_GET | Asks to delete a character; the server asks for a confirmation, which ConfirmCharacterDelete sends. | 103 |
| 7 | `ConfirmCharacterDelete` | OP_CHARACTER/AC_DELETE | Confirms the delete of the character the menu asked about. | 111 |
| 8 | `SendCharacterCreate` | OP_CHARACTER/AC_NEW | Sends the new character: gender, hair style, hair color and skin, then the name. | 120 |
| 9 | `SelectCharacter` | OP_PLAY/AC_REQUEST | Logs in with one character of the account. | 136 |
| 10 | `SendPrivateMessagesOn` | OP_PCHAT/AC_DELETE |  | 143 |
| 11 | `SendPrivateMessagesOff` | OP_PCHAT/AC_SET |  | 148 |
| 12 | `SendGlobalChatClose` | OP_PCHAT/AC_CLOSE |  | 153 |
| 13 | `SendGlobalChatOpen` | OP_PCHAT/AC_OPEN |  | 158 |
| 14 | `SendWalkGhost` | OP_MOVE/AC_HIT | A step through the player who has blocked the way for a while: the direction, the action tick, then the tile. | 164 |
| 15 | `SendWalkNoWall` | OP_MOVE/AC_CAST | A step while walking through walls, which only admins of level 3 and up can turn on. | 176 |
| 16 | `SendWalk` | OP_MOVE/AC_SET | A step: the direction, the action tick, then the tile the player walks to. | 188 |
| 17 | `SendPrivateMessage` | OP_CHAT/AC_PRIVATE | Sends a private message: the name, a byte of 255, then the text. | 200 |
| 18 | `SendAdminChat` | OP_CHAT/AC_CAST |  | 209 |
| 19 | `SendGuildChat` | OP_CHAT/AC_REQUEST |  | 216 |
| 20 | `SendAnnouncement` | OP_CHAT/AC_GLOBAL |  | 223 |
| 21 | `SendGlobalChat` | OP_CHAT/AC_PLAY |  | 230 |
| 22 | `SendPartyChat` | OP_CHAT/AC_OPEN |  | 237 |
| 23 | `SendPublicChat` | OP_CHAT/AC_PUBLIC |  | 244 |
| 24 | `SendReportPlayer` | OP_ADMIN/AC_PUBLIC | Reports a player: the name, a byte of 255, then the reason; nothing is sent when either is empty. | 252 |
| 25 | `SendHelpQuestion` | OP_ADMIN/AC_PRIVATE |  | 265 |
| 26 | `SendEmote` | OP_EMOTE/AC_PUBLIC | Shows an emote over the player. | 275 |
| 27 | `SendTrainStat` | OP_SKILL/AC_ADD | Trains a stat: kind 1, then the stat. | 283 |
| 28 | `SendTrainSkill` | OP_SKILL/AC_ADD | Trains a skill: kind 2, then the skill. | 292 |
| 29 | `SendFace` | OP_DIR/AC_SET | Turns the player to face a direction without walking. | 301 |
| 30 | `SendSpellChant` | OP_MAGIC/AC_REQUEST | Starts a spell: its id and the time it was started. | 309 |
| 31 | `SendSpellCastDirectional` | OP_MAGIC/AC_SELF | Casts a spell in a direction: the direction, the spell and the time. | 323 |
| 32 | `SendSpellCastGroup` | OP_MAGIC/AC_GROUP | Casts a spell on the player's group: the spell and the time, with no target. | 336 |
| 33 | `SendSpellCastOnPlayer` | OP_MAGIC/AC_TARGET | Casts a spell on a player; the first byte says what the target is: 1 = a player, 2 = an npc. | 348 |
| 34 | `SendSpellCastOnNpc` | OP_MAGIC/AC_TARGET | Casts a spell on an npc, with target kind 2. | 364 |
| 35 | `SendAttack` | OP_ATTACK/AC_DO | An attack in a direction, with the action tick. | 380 |
| 36 | `SendChairSit` | OP_SIT/AC_REQUEST | Sits on the chair at a tile: kind 1, then the tile. SendChairStand sends kind 2. | 390 |
| 37 | `SendFloorSit` | OP_REST/AC_REQUEST | Sits on the floor: kind 1, then the tile. SendFloorStand sends kind 2. | 400 |
| 38 | `SendFloorStand` | OP_REST/AC_REQUEST |  | 409 |
| 39 | `SendChairStand` | OP_SIT/AC_REQUEST |  | 416 |
| 40 | `RequestRefresh` | OP_REFRESH/AC_REQUEST | Asks the server to send the map's players, npcs and items again. | 424 |
| 41 | `RequestPaperdoll` | OP_PAPERDOLL/AC_REQUEST | Asks for the paperdoll of a player. | 432 |
| 42 | `RequestBook` | OP_BOOK/AC_REQUEST | Asks for the book of a player. | 440 |
| 43 | `SendEquipItem` | OP_PAPERDOLL/AC_ADD | Equips an item in slot 0 or 1 of its kind. | 448 |
| 44 | `SendUnequipItem` | OP_PAPERDOLL/AC_DELETE | Takes off the item in slot 0 or 1 of its kind. | 457 |
| 45 | `RequestOnlinePlayers` | OP_PLAYERS/AC_REQUEST | Asks for the list of players online, for the player list. | 466 |
| 46 | `RequestOnlineNames` | OP_PLAYERS/AC_LIST | Asks for the names of players online, for the friend list. | 474 |
| 47 | `RequestQuestProgress` | OP_QUEST/AC_LIST | Asks for the quests in progress: kind 1. | 482 |
| 48 | `RequestQuestHistory` | OP_QUEST/AC_LIST | Asks for the quests done: kind 2. | 488 |
| 49 | `RequestBankOpen` | OP_BANK/AC_OPEN |  | 493 |
| 50 | `SendGiveUpCitizenship` | OP_INN/AC_DELETE |  | 500 |
| 51 | `RequestInnSleep` | OP_INN/AC_REQUEST | Asks the inn for a sleep; ConfirmInnSleep answers the inn's question that follows. | 507 |
| 52 | `ConfirmInnSleep` | OP_INN/AC_CONFIRM |  | 514 |
| 53 | `SendCitizenshipAnswers` | OP_INN/AC_RESULT | Answers the three questions of the inn's citizenship form, each after a byte of 255. | 522 |
| 54 | `RequestInnOpen` | OP_INN/AC_OPEN |  | 537 |
| 55 | `SendBankWithdraw` | OP_BANK/AC_GET | Takes gold out of the bank: the amount, then session_value. | 545 |
| 56 | `SendBankDeposit` | OP_BANK/AC_ADD | Puts gold in the bank: the amount, then session_value. | 554 |
| 57 | `RequestPriestOpen` | OP_PRIEST/AC_OPEN |  | 562 |
| 58 | `RequestWedding` | OP_PRIEST/AC_REQUEST | Asks the priest for a wedding with the named partner. | 570 |
| 59 | `ConfirmWeddingVow` | OP_PRIEST/AC_DO |  | 578 |
| 60 | `AcceptWeddingRequest` | OP_PRIEST/AC_CONFIRM |  | 584 |
| 61 | `RequestBarberOpen` | OP_BARBER/AC_OPEN |  | 590 |
| 62 | `SendBuyHairstyle` | OP_BARBER/AC_BUY | Buys a hair style and color at the barber. | 598 |
| 63 | `RequestQuestDialog` | OP_QUEST/AC_DO | Opens the quest dialog of an npc. | 608 |
| 64 | `SendQuestDialogOk` | OP_QUEST/AC_CONFIRM | Answers a quest dialog with OK. | 617 |
| 65 | `SendQuestDialogLink` | OP_QUEST/AC_CONFIRM | Answers a quest dialog with the link the player clicked; the values come back as the dialog sent them. | 630 |
| 66 | `RequestSkillMasterOpen` | OP_SKILL/AC_OPEN |  | 643 |
| 67 | `SendSkillReset` | OP_SKILL/AC_JUNK | Asks the skill master for a reset, once the player has said yes. | 651 |
| 68 | `SendForgetSkill` | OP_SKILL/AC_DELETE | Asks the skill master to take a skill away. | 659 |
| 69 | `SendLearnSkill` | OP_SKILL/AC_GET | Buys a skill from the skill master. | 668 |
| 70 | `RequestLawOpen` | OP_LAW/AC_OPEN |  | 676 |
| 71 | `SendLawMenuOption1Request` | OP_LAW/AC_REQUEST | The first request of the law window: kind 1, session_value, then the text typed in, of 4 letters or more. | 684 |
| 72 | `SendLawMenuOption2Request` | OP_LAW/AC_REQUEST | The second request of the law window: kind 2, session_value, then the text typed in, of 4 letters or more. | 695 |
| 73 | `RequestGuildOpen` | OP_GUILD/AC_OPEN |  | 705 |
| 74 | `RemoveGuildMember` | OP_GUILD/AC_REMOVE | Takes a member out of the guild. | 713 |
| 75 | `DisbandGuild` | OP_GUILD/AC_JUNK | Ends the guild. | 722 |
| 76 | `RequestGuildCreate` | OP_GUILD/AC_REQUEST | The first step of making a guild: the tag and the name. SendGuildCreate is the last, with the description. | 730 |
| 77 | `RequestGuildInfo` | OP_GUILD/AC_PUBLIC | Asks for the information page of a guild. | 743 |
| 78 | `RequestGuildMemberList` | OP_GUILD/AC_PRIVATE | Asks for the member list of a guild. | 752 |
| 79 | `SendGuildCreate` | OP_GUILD/AC_NEW | Creates a guild: the tag, the name with a capital first letter, and the description. | 761 |
| 80 | `AcceptGuildInvite` | OP_GUILD/AC_CONFIRM | Accepts an invite to a guild; its one caller passes 20202 for session_value. | 776 |
| 81 | `RequestGuildDescription` | OP_GUILD/AC_GET | Asks for one part of the player's own guild, picked by the 2-byte kind after session_value: 1 = description (RequestGuildDescription) 2 = rank names (RequestGuildRanks) 3 = bank (RequestGuildBank) | 788 |
| 82 | `SendGuildDeposit` | OP_GUILD/AC_BUY | Puts gold in the guild bank. | 798 |
| 83 | `RequestGuildBank` | OP_GUILD/AC_GET |  | 806 |
| 84 | `RequestGuildRanks` | OP_GUILD/AC_GET |  | 814 |
| 85 | `SetGuildMemberRank` | OP_GUILD/AC_RANK | Gives a member a rank: session_value, the rank, then the name. | 824 |
| 86 | `SetGuildRankNames` | OP_GUILD/AC_UPDATE | Sends the nine guild rank names, each ended by a byte of 255; SetGuildDescription uses the same request with kind 1. | 834 |
| 87 | `SetGuildDescription` | OP_GUILD/AC_UPDATE |  | 861 |
| 88 | `RequestGuildJoin` | OP_GUILD/AC_SET | Asks to join a guild with the two lines of the join form, the tag first. | 871 |
| 89 | `AcceptGuildJoinRequest` | OP_GUILD/AC_DO | Lets in a player who asked to join the guild. | 884 |
| 90 | `LeaveGuild` | OP_GUILD/AC_DELETE | Leaves the player's guild. | 892 |
| 91 | `SendBoardDeletePost` | OP_MSGBOARD/AC_DELETE | Deletes a post from a message board. | 901 |
| 92 | `SendBoardPost` | OP_MSGBOARD/AC_NEW | Posts on a message board: the subject and the text, each ended by a byte of 255. | 910 |
| 93 | `RequestBoardOpen` | OP_MSGBOARD/AC_OPEN |  | 922 |
| 94 | `RequestBoardPost` | OP_MSGBOARD/AC_GET | Asks for one post of a message board. | 930 |
| 95 | `RequestShopOpen` | OP_SHOP/AC_OPEN |  | 938 |
| 96 | `SendCraftItem` | OP_SHOP/AC_NEW | Crafts an item at the shop. | 946 |
| 97 | `SendBuyItem` | OP_SHOP/AC_BUY | Buys an amount of an item at the shop. | 955 |
| 98 | `SendSellItem` | OP_SHOP/AC_SELL | Sells an amount of an item at the shop. | 965 |
| 99 | `RequestJukeboxOpen` | OP_MUSIC/AC_OPEN | Opens the jukebox at a tile. | 975 |
| 100 | `SendJukeboxRequest` | OP_MUSIC/AC_PLAY | Asks the jukebox at a tile to play a song. | 984 |
| 101 | `SendOpenDoor` | OP_DOOR/AC_OPEN | Opens the door at a tile. | 994 |
| 102 | `SendPlayInstrument` | OP_MUSIC/AC_DO | Plays one note, up to 36, on an instrument. | 1003 |
| 103 | `SendDropItem` | OP_ITEM/AC_DROP | Drops an item on a tile, or where the player stands when x or y is below 0. | 1012 |
| 104 | `SendJunkItem` | OP_ITEM/AC_JUNK | Destroys an amount of an item. | 1049 |
| 105 | `SendPickupItem` | OP_ITEM/AC_PICKUP | Picks up the map item with this index. | 1058 |
| 106 | `SendUseItem` | OP_ITEM/AC_DO | Uses an item from the inventory. | 1066 |
| 107 | `SendLogin` | OP_LOGIN/AC_REQUEST | Logs in with the account name and password, each ended by a byte of 255. | 1074 |
| 108 | `SendConnectionPong` | OP_SECURITY/AC_SYN1 | Answers the server's connection check, after taking its new packet sequence. | 1085 |
| 109 | `RequestGameData` | (none directly) | Asks for the next needed part of the map or a data file; with none left, loads the files and enters the game. | 1091 |
| 110 | `RequestChestOpen` | OP_CHEST/AC_OPEN | Opens the chest at a tile. | 1157 |
| 111 | `SendChestAddItem` | OP_CHEST/AC_ADD | Puts an amount of an item in the chest at a tile. | 1166 |
| 112 | `SendChestTakeItem` | OP_CHEST/AC_GET | Takes an item out of the chest at a tile. | 1177 |
| 113 | `RequestLockerOpen` | OP_LOCKER/AC_OPEN | Opens the locker at a tile. | 1187 |
| 114 | `SendBuyLockerUpgrade` | OP_LOCKER/AC_BUY | Buys more room in the locker. | 1196 |
| 115 | `SendLockerAddItem` | OP_LOCKER/AC_ADD | Puts an amount of an item in the locker at a tile. | 1202 |
| 116 | `SendLockerTakeItem` | OP_LOCKER/AC_GET | Takes an item out of the locker at a tile. | 1213 |
| 117 | `SendTradeAgree` | OP_TRADE/AC_UPDATE | Agrees to the trade as it stands; SendTradeDisagree takes the agreement back. | 1223 |
| 118 | `SendTradeDisagree` | OP_TRADE/AC_UPDATE |  | 1230 |
| 119 | `SendTradeClose` | OP_TRADE/AC_CLOSE |  | 1237 |
| 120 | `RequestTrade` | OP_TRADE/AC_REQUEST | Asks a player to trade. | 1245 |
| 121 | `SendTradeAddItem` | OP_TRADE/AC_ADD | Puts an amount of an item into the trade. | 1255 |
| 122 | `SendTradeRemoveItem` | OP_TRADE/AC_DELETE |  | 1263 |
| 123 | `RequestPartyJoin` | OP_GROUP/AC_REQUEST | Asks to join a player's group: kind 0. RequestPartyInvite sends kind 1 to invite the player instead. | 1271 |
| 124 | `RequestPartyInvite` | OP_GROUP/AC_REQUEST |  | 1279 |
| 125 | `AcceptPartyJoin` | OP_GROUP/AC_CONFIRM | Answers a request to join the group with kind 0; AcceptPartyInvite answers an invite with kind 1. | 1288 |
| 126 | `AcceptTrade` | OP_TRADE/AC_CONFIRM | Accepts a player's trade request. | 1297 |
| 127 | `AcceptPartyInvite` | OP_GROUP/AC_CONFIRM |  | 1305 |
| 128 | `SendPingRequest` | OP_SYSTEM/AC_SYN1 | Asks the server for a reply, to measure the time it takes. | 1314 |

## UI controllers

| unit | class | what it is (source comment) |
|---|---|---|
| Ctrl_bank | `BankController` | The banker's window: the gold in the bank and the locker upgrade level. |
| Ctrl_barber | `BarberController` | The barber window: a preview of the player with the new hair, and the price. |
| Ctrl_book | `BookController` | The book window: a player's info lines and class with a scrolling list of entries. |
| Ctrl_chat | `ChatController` | The chat panel: six tabs (two private, local, global, group, system), each with its lines, colors and scrolling. |
| Ctrl_chest | `ChestController` | The chest window: the items in the chest at a map tile. |
| Ctrl_credits | `CreditsController` | The credits that scroll on the title screen, read from data\dat001.edf. |
| Ctrl_dialog | `DialogController` | The quest dialog window: the pages of an npc's dialog with previous and next buttons, the reply links on the last page, and a list of the npc's other quests to switch to. |
| Ctrl_game | `GameController` | The game screen's boxes (message, large message, input box, form, amount box), the player menu, and the own character's actions: walking, sitting, attacking, emotes and using tiles. |
| Ctrl_gamebars | `GameBars` | The strip at the top of the game screen: the stats and quest buttons and four bars. The health, mana, stamina and experience bars have 20 segments of 5 percent each. |
| Ctrl_group | `GroupController` | The group panel: the group's members with level, health and leader mark, the waits between invites and between list requests, and the player whose invite is waiting. |
| Ctrl_groupmember | `GroupMember` | One member of the own group, as the group list shows them. |
| Ctrl_guild | `GuildController` | The guild master's window: menu pages for guild information, joining, creating and managing a guild, and text pages whose link line starts the chosen request, with a scroll bar for the text. |
| Ctrl_help | `HelpController` | The help panel: a page read from a help file, as lines with a bold flag, an icon flag and an optional link to another page, with a scroll bar. |
| Ctrl_inn | `InnController` | The innkeeper's window: a menu to sleep or to see the citizenship page, and text pages to become a citizen, answering the innkeeper's questions, or to give citizenship up. |
| Ctrl_interface | `InterfaceController` | The game screen's interface: the panel buttons, the status line, the screen shake and the panel controllers. |
| Ctrl_into | `IntroController` | The flags of the intro animation, which the animation controller sets as the intro plays. |
| Ctrl_inventory | `InventoryController` | The inventory grid: the items and their cells, dragging between cells and from the paperdoll, the drop and junk buttons, and the layout saved in the registry. |
| Ctrl_jukebox | `JukeboxController` | The jukebox window: the song picked, whether a song is playing, and who asked for it. |
| Ctrl_law | `LawController` | The law npc's window: a menu with two requests, each with a text page whose link line opens the input box for it. |
| Ctrl_learn | `LearnController` | The skill master's window: a menu page, the list of skills on offer, a skill's details and an info text page, with one scroll bar for the list or the text. |
| Ctrl_locker | `LockerController` | The locker window: the items in the locker at a map tile, in a scrolling list. |
| Ctrl_memo | `MemoController` | The memo window: a scrolling page of lines, each with an optional value on the right, used for a character's stats, an inventory and locker listing, and notices. |
| Ctrl_menu | `MenuController` | The title screens before the game: account form, text window, message box and password letter pad. It also tracks which map and data files still have to be downloaded. |
| Ctrl_msgboard | `MsgBoardController` | The message board window: the board's post list, one post read in the subject and body edits, or a new post being written, with a scroll bar for the list or the body. |
| Ctrl_musician | `MusicianController` | The musician window: a grid of notes to play on the instrument held. |
| Ctrl_news | `NewslistController` | The news panel: the news items from the server's welcome reply, with a scroll bar and a blinking hint. |
| Ctrl_paperdoll | `PaperdollController` | The paperdoll window: a character's equipment boxes and info lines, and the own character's equipment. The *_item_id and *_graphic members are the boxes shown, the equipped_* members the own character's equipment. |
| Ctrl_playerlist | `PlayerlistController` | The online list panel: every player the server listed, and the shown list after the filter (all, friends, by icon, or the own guild), each name with its icon, title, guild tag and class. |
| Ctrl_priest | `PriestController` | The priest's state: the request id from the last priest reply, sent back with the wedding answers. |
| Ctrl_quests | `QuestController` | The quest book window: the character's current quests, each with an icon, a step text and its progress, or the list of finished quests, with a scroll bar. |
| Ctrl_report | `ReportController` | The help window opened from the help button: lines of text, up to three of them links, with a scroll bar. |
| Ctrl_settings | `SettingsController` | The settings panel of the game screen: ten switches in two columns. |
| Ctrl_shop | `ShopController` | The shop window: the items to buy, to sell and to craft, the page shown with its scrolling list, and the item picked for the confirm or amount box. |
| Ctrl_skills | `SkillController` | The skill panel: the known skills on a grid that scrolls by rows, and the skill selected for training. The grid layout is kept in the registry. |
| Ctrl_social | `SocialController` | The friend and ignore lists, kept in config/friends.ini and config/ignore.ini, and the window that shows them. |
| Ctrl_spells | `SpellController` | The spell panel: the known spells on a grid that scrolls by rows, the selected spell waiting for a target, and the cast in progress. The grid layout is kept in the registry. |
| Ctrl_stats | `StatController` | The stats window: its place on screen, whether it is shown, and the move and close-button state. |
| Ctrl_status | `StatusController` | The own character's numbers: health, mana, stamina, weight, level and experience, stat and skill points, the guild tag, and the experience totals the stats window shows. |
| Ctrl_trade | `TradeController` | The trade window: both players' offers in two scrolling lists, each side's status text, and the wait before the agree button works again. |

