# Feature ledger

Every behaviour of the original server, with how it is tested, generated from the archive. A feature counts as
accounted for only with a passing test named in its row.

Status values: `untested`, `unit:<test>`, `tcp:<test>`, `ws:<test>`, `tcp+ws:<test>`,
`replay:<run>` (a lockstep replay of that oracle run matched every byte),
`needs-trace` (needs a capture from the original server),
`no-client-path:<reason>` (no client can reach it in the original; not counted as tested).

## Packet handlers (`Packets::Player_HandlePacket`)

| key | family | action | where | what | status |
|---|---|---|---|---|---|
| H:OP_MOVE:(any) | OP_MOVE | (any) | Packets.cpp:401 | Walk: a step that comes sooner than MIN_ACTION_DELAY_MS after the last waits in the action queue | replay:runA2_v3 |
| H:OP_CHAT:AC_DO+AC_SET+AC_PUBLIC | OP_CHAT | AC_DO / AC_SET / AC_PUBLIC | Packets.cpp:435 | Talk: chat, the player commands and the admin commands | replay:runA2_v3 |
| H:OP_CHAT:AC_OPEN | OP_CHAT | AC_OPEN | Packets.cpp:1119 | Talk Open: party chat | replay:runB2 |
| H:OP_CHAT:AC_REQUEST | OP_CHAT | AC_REQUEST | Packets.cpp:1136 | Talk Request: guild chat | replay:runE |
| H:OP_CHAT:AC_PRIVATE | OP_CHAT | AC_PRIVATE | Packets.cpp:1152 | Talk Tell: a whisper; the reply says when the name is not online | replay:runA2_v3 |
| H:OP_CHAT:AC_PLAY | OP_CHAT | AC_PLAY | Packets.cpp:1202 | Talk Msg: world chat, while it is on and the global budget lasts ( not from the jail ) | replay:runA2_v3 |
| H:OP_CHAT:AC_CAST | OP_CHAT | AC_CAST | Packets.cpp:1250 | Talk Admin: the admins' channel ( light guide and up ) | replay:runE |
| H:OP_CHAT:AC_GLOBAL | OP_CHAT | AC_GLOBAL | Packets.cpp:1266 | Talk Announce: an announcement ( guardian and up ) | replay:runE |
| H:OP_ATTACK:(any) | OP_ATTACK | (any) | Packets.cpp:1287 | Attack: within the attack budget, and queued like a step; a flagged bot loses 6 in 10 | replay:runC_v3 |
| H:OP_MAGIC:(any) | OP_MAGIC | (any) | Packets.cpp:1318 | Spell: like Attack | replay:runC_v3 |
| H:OP_SECURITY:AC_SYN1 | OP_SECURITY | AC_SYN1 | Packets.cpp:1351 | Connection: the ping's answer, and the client's accept of the init | replay:runA2_v3 |
| H:OP_SECURITY:AC_CONFIRM | OP_SECURITY | AC_CONFIRM | Packets.cpp:1356 | Connection: the ping's answer, and the client's accept of the init | replay:runA2_v3 |
| H:OP_LOGIN:AC_REQUEST | OP_LOGIN | AC_REQUEST | Packets.cpp:1373 | Login: refused while access is locked, or while the ip logs in too often; the account is looked up | replay:runA2_v3 |
| H:OP_ACCOUNT:AC_UPDATE | OP_ACCOUNT | AC_UPDATE | Packets.cpp:1403 | Account: Agree changes the password, Request checks a new name, Create makes the account | replay:runE |
| H:OP_ACCOUNT:AC_REQUEST | OP_ACCOUNT | AC_REQUEST | Packets.cpp:1414 | Account: Agree changes the password, Request checks a new name, Create makes the account | replay:runA2_v3 |
| H:OP_ACCOUNT:AC_NEW | OP_ACCOUNT | AC_NEW | Packets.cpp:1442 | Account: Agree changes the password, Request checks a new name, Create makes the account | replay:runA2_v3 |
| H:OP_CHARACTER:AC_GET | OP_CHARACTER | AC_GET | Packets.cpp:1462 | Character: Take asks the delete, Remove deletes, Request asks to make one, Create makes it | replay:runA2_v3 |
| H:OP_CHARACTER:AC_DELETE | OP_CHARACTER | AC_DELETE | Packets.cpp:1469 | Character: Take asks the delete, Remove deletes, Request asks to make one, Create makes it | replay:runA2_v3 |
| H:OP_CHARACTER:AC_REQUEST | OP_CHARACTER | AC_REQUEST | Packets.cpp:1552 | Character: Take asks the delete, Remove deletes, Request asks to make one, Create makes it | replay:runA2_v3 |
| H:OP_CHARACTER:AC_NEW | OP_CHARACTER | AC_NEW | Packets.cpp:1566 | Character: Take asks the delete, Remove deletes, Request asks to make one, Create makes it | replay:runA2_v3 |
| H:OP_PLAY:AC_REQUEST | OP_PLAY | AC_REQUEST | Packets.cpp:1617 | Welcome: Request picks a character, Msg enters the game, Agree sends a file | replay:runA2_v3 |
| H:OP_PLAY:AC_PLAY | OP_PLAY | AC_PLAY | Packets.cpp:1775 | Welcome Msg: the character enters the game | replay:runA2_v3 |
| H:OP_PLAY:AC_UPDATE | OP_PLAY | AC_UPDATE | Packets.cpp:2140 | Welcome Agree: the map, or a part of the item, npc, spell or class file | replay:runE |
| H:OP_RANGE:AC_REQUEST | OP_RANGE | AC_REQUEST | Packets.cpp:2198 | Range: the client asks about players and npcs it sees but does not know | replay:runE |
| H:OP_PLAYERRANGE:AC_REQUEST | OP_PLAYERRANGE | AC_REQUEST | Packets.cpp:2240 | PlayerRange: one player on the same map | replay:runE |
| H:OP_NPCRANGE:AC_REQUEST | OP_NPCRANGE | AC_REQUEST | Packets.cpp:2261 | NpcRange: npcs by their index on the map | replay:runE |
| H:OP_DIR:(any) | OP_DIR | (any) | Packets.cpp:2288 | Face: a turn, queued like a step | replay:runA2_v3 |
| H:OP_PLAYERS:AC_LIST | OP_PLAYERS | AC_LIST | Packets.cpp:2314 | Players: List the online names, Accept finds a player, Request the full online list | replay:runA2_v3 |
| H:OP_PLAYERS:AC_CONFIRM | OP_PLAYERS | AC_CONFIRM | Packets.cpp:2321 | Players: List the online names, Accept finds a player, Request the full online list | replay:runA2_v3 |
| H:OP_PLAYERS:AC_REQUEST | OP_PLAYERS | AC_REQUEST | Packets.cpp:2348 | Players: List the online names, Accept finds a player, Request the full online list | replay:runA2_v3 |
| H:OP_EMOTE:AC_PUBLIC | OP_EMOTE | AC_PUBLIC | Packets.cpp:2357 | Emote: emotes 1 to 10 and 14 | replay:runA2_v3 |
| H:OP_REFRESH:AC_REQUEST | OP_REFRESH | AC_REQUEST | Packets.cpp:2372 | Refresh: everything in view again; queued actions are dropped | replay:runA2_v3 |
| H:OP_REST:AC_REQUEST | OP_REST | AC_REQUEST | Packets.cpp:2381 | Sit: 1 sits on the floor or stands up; on a chair it goes to Chair | replay:runA2_v3 |
| H:OP_SIT:(any) | OP_SIT | (any) | Packets.cpp:2435 | Chair: queued like a step | replay:runE |
| H:OP_DOOR:AC_OPEN | OP_DOOR | AC_OPEN | Packets.cpp:2459 | Door: opens a door in view; a locked one needs its key | replay:runF |
| H:OP_ITEM:AC_DO | OP_ITEM | AC_DO | Packets.cpp:2495 | Item Use: one of the item is used up, then it acts by its type | replay:runE |
| H:OP_ITEM:AC_DROP | OP_ITEM | AC_DROP | Packets.cpp:2721 | Item Drop: within 2 tiles, on a clear tile, within the drop budget; lore items stay | replay:runC_v3 |
| H:OP_ITEM:AC_JUNK | OP_ITEM | AC_JUNK | Packets.cpp:2793 | Item Junk: destroys the amount | replay:runE |
| H:OP_ITEM:AC_PICKUP | OP_ITEM | AC_PICKUP | Packets.cpp:2828 | Item Get: picks up an item within 2 tiles | replay:runC_v3 |
| H:OP_MAP:AC_GET | OP_MAP | AC_GET | Packets.cpp:2874 | Warp: Take asks for the new map's file, Accept arrives at the warp's spot | replay:runF |
| H:OP_MAP:AC_CONFIRM | OP_MAP | AC_CONFIRM | Packets.cpp:2921 | Warp Accept | replay:runE |
| H:OP_PAPERDOLL:AC_REQUEST | OP_PAPERDOLL | AC_REQUEST | Packets.cpp:2994 | Paperdoll: Request shows a player's equipment, Add puts on, Remove takes off | replay:runA2_v3 |
| H:OP_PAPERDOLL:AC_ADD | OP_PAPERDOLL | AC_ADD | Packets.cpp:3014 | Paperdoll: Request shows a player's equipment, Add puts on, Remove takes off | replay:runE |
| H:OP_PAPERDOLL:AC_DELETE | OP_PAPERDOLL | AC_DELETE | Packets.cpp:3108 | Paperdoll: Request shows a player's equipment, Add puts on, Remove takes off | replay:runE |
| H:OP_BOOK:AC_REQUEST | OP_BOOK | AC_REQUEST | Packets.cpp:3189 | Book: another player's paperdoll | replay:runE |
| H:OP_CHEST:AC_GET | OP_CHEST | AC_GET | Packets.cpp:3207 | Chest: Take, Add and Open, from a tile next to the chest | replay:runF |
| H:OP_CHEST:AC_ADD | OP_CHEST | AC_ADD | Packets.cpp:3244 | Chest: Take, Add and Open, from a tile next to the chest | replay:runF |
| H:OP_CHEST:AC_OPEN | OP_CHEST | AC_OPEN | Packets.cpp:3295 | Chest: Take, Add and Open, from a tile next to the chest | replay:runF |
| H:OP_SHOP:AC_NEW | OP_SHOP | AC_NEW | Packets.cpp:3333 | Shop: Create crafts, Buy, Sell and Open, with the shop the player opened last | replay:runE |
| H:OP_SHOP:AC_BUY | OP_SHOP | AC_BUY | Packets.cpp:3424 | Shop: Create crafts, Buy, Sell and Open, with the shop the player opened last | replay:runC_v3 |
| H:OP_SHOP:AC_SELL | OP_SHOP | AC_SELL | Packets.cpp:3468 | Shop: Create crafts, Buy, Sell and Open, with the shop the player opened last | replay:runC_v3 |
| H:OP_SHOP:AC_OPEN | OP_SHOP | AC_OPEN | Packets.cpp:3511 | Shop: Create crafts, Buy, Sell and Open, with the shop the player opened last | replay:runC_v3 |
| H:OP_LOCKER:AC_GET | OP_LOCKER | AC_GET | Packets.cpp:3537 | Locker: Take, Add, Open and Buy, from a tile next to a bank vault | replay:runE |
| H:OP_LOCKER:AC_ADD | OP_LOCKER | AC_ADD | Packets.cpp:3578 | Locker: Take, Add, Open and Buy, from a tile next to a bank vault | replay:runE |
| H:OP_LOCKER:AC_OPEN | OP_LOCKER | AC_OPEN | Packets.cpp:3641 | Locker: Take, Add, Open and Buy, from a tile next to a bank vault | replay:runE |
| H:OP_LOCKER:AC_BUY | OP_LOCKER | AC_BUY | Packets.cpp:3665 | Locker: Take, Add, Open and Buy, from a tile next to a bank vault | replay:runE |
| H:OP_MSGBOARD:AC_DELETE | OP_MSGBOARD | AC_DELETE | Packets.cpp:3687 | Board: Remove deletes a post by its id, Create posts, Take reads a post, Open lists a board | replay:runF |
| H:OP_MSGBOARD:AC_NEW | OP_MSGBOARD | AC_NEW | Packets.cpp:3698 | Board: Remove deletes a post by its id, Create posts, Take reads a post, Open lists a board | replay:runF |
| H:OP_MSGBOARD:AC_GET | OP_MSGBOARD | AC_GET | Packets.cpp:3722 | Board: Remove deletes a post by its id, Create posts, Take reads a post, Open lists a board | replay:runF |
| H:OP_MSGBOARD:AC_OPEN | OP_MSGBOARD | AC_OPEN | Packets.cpp:3736 | Board: Remove deletes a post by its id, Create posts, Take reads a post, Open lists a board | replay:runF |
| H:OP_BARBER:AC_BUY | OP_BARBER | AC_BUY | Packets.cpp:3753 | Barber: Open at a barber in view, Buy a new hair style and color | replay:runE |
| H:OP_BARBER:AC_OPEN | OP_BARBER | AC_OPEN | Packets.cpp:3788 | Barber: Open at a barber in view, Buy a new hair style and color | replay:runE |
| H:OP_INN:AC_REQUEST+AC_CONFIRM | OP_INN | AC_REQUEST / AC_CONFIRM | Packets.cpp:3814 | Citizen: an inn's sleep, giving up the citizenship, the three answers, and Open | replay:runE |
| H:OP_INN:AC_DELETE | OP_INN | AC_DELETE | Packets.cpp:3860 | Citizen: an inn's sleep, giving up the citizenship, the three answers, and Open | replay:runE |
| H:OP_INN:AC_RESULT | OP_INN | AC_RESULT | Packets.cpp:3884 | Citizen: an inn's sleep, giving up the citizenship, the three answers, and Open | replay:runE |
| H:OP_INN:AC_OPEN | OP_INN | AC_OPEN | Packets.cpp:3916 | Citizen: an inn's sleep, giving up the citizenship, the three answers, and Open | replay:runE |
| H:OP_BANK:AC_ADD | OP_BANK | AC_ADD | Packets.cpp:3944 | Bank: Add deposits gold, Take withdraws it, Open at a banker in view | replay:runC_v3 |
| H:OP_BANK:AC_GET | OP_BANK | AC_GET | Packets.cpp:3966 | Bank: Add deposits gold, Take withdraws it, Open at a banker in view | replay:runC_v3 |
| H:OP_BANK:AC_OPEN | OP_BANK | AC_OPEN | Packets.cpp:3985 | Bank: Add deposits gold, Take withdraws it, Open at a banker in view | replay:runC_v3 |
| H:OP_MUSIC:AC_OPEN | OP_MUSIC | AC_OPEN | Packets.cpp:4013 | Jukebox: Open lists the recent tracks, Msg plays one for 25 gold, Use plays an instrument | replay:runF |
| H:OP_MUSIC:AC_PLAY | OP_MUSIC | AC_PLAY | Packets.cpp:4024 | Jukebox: Open lists the recent tracks, Msg plays one for 25 gold, Use plays an instrument | replay:runF |
| H:OP_MUSIC:AC_DO | OP_MUSIC | AC_DO | Packets.cpp:4048 | Jukebox: Open lists the recent tracks, Msg plays one for 25 gold, Use plays an instrument | replay:runF |
| H:OP_TRADE:AC_ADD | OP_TRADE | AC_ADD | Packets.cpp:4074 | Trade: Request asks a player, Accept opens it, Add and Remove change an offer, Agree accepts, Close ends it | replay:runC_v3 |
| H:OP_TRADE:AC_DELETE | OP_TRADE | AC_DELETE | Packets.cpp:4133 | Trade: Request asks a player, Accept opens it, Add and Remove change an offer, Agree accepts, Close ends it | replay:runC_v3 |
| H:OP_TRADE:AC_UPDATE | OP_TRADE | AC_UPDATE | Packets.cpp:4180 | Trade: Request asks a player, Accept opens it, Add and Remove change an offer, Agree accepts, Close ends it | replay:runC_v3 |
| H:OP_TRADE:AC_CLOSE | OP_TRADE | AC_CLOSE | Packets.cpp:4361 | Trade: Request asks a player, Accept opens it, Add and Remove change an offer, Agree accepts, Close ends it | replay:runE |
| H:OP_TRADE:AC_REQUEST | OP_TRADE | AC_REQUEST | Packets.cpp:4380 | Trade: Request asks a player, Accept opens it, Add and Remove change an offer, Agree accepts, Close ends it | replay:runC_v3 |
| H:OP_TRADE:AC_CONFIRM | OP_TRADE | AC_CONFIRM | Packets.cpp:4419 | Trade: Request asks a player, Accept opens it, Add and Remove change an offer, Agree accepts, Close ends it | replay:runC_v3 |
| H:OP_GROUP:AC_GET | OP_GROUP | AC_GET | Packets.cpp:4457 | Party: Take refreshes the list, Request asks or invites, Remove takes a member out, Accept joins | replay:runE |
| H:OP_GROUP:AC_REQUEST | OP_GROUP | AC_REQUEST | Packets.cpp:4475 | Party: Take refreshes the list, Request asks or invites, Remove takes a member out, Accept joins | replay:runB2 |
| H:OP_GROUP:AC_DELETE | OP_GROUP | AC_DELETE | Packets.cpp:4534 | Party: Take refreshes the list, Request asks or invites, Remove takes a member out, Accept joins | replay:runE |
| H:OP_GROUP:AC_CONFIRM | OP_GROUP | AC_CONFIRM | Packets.cpp:4559 | Party: Take refreshes the list, Request asks or invites, Remove takes a member out, Accept joins | replay:runB2 |
| H:OP_GUILD:AC_BUY | OP_GUILD | AC_BUY | Packets.cpp:4653 | Guild Buy: gold into the guild's bank | replay:runE |
| H:OP_GUILD:AC_RANK | OP_GUILD | AC_RANK | Packets.cpp:4680 | Guild: everything at a guild master, with the session it handed out; one request a server each 5 seconds | replay:runE |
| H:OP_GUILD:AC_REMOVE | OP_GUILD | AC_REMOVE | Packets.cpp:4710 | Guild Kick: the leader removes a member; an offline one goes through the database | replay:runE |
| H:OP_GUILD:AC_JUNK | OP_GUILD | AC_JUNK | Packets.cpp:4759 | Guild: everything at a guild master, with the session it handed out; one request a server each 5 seconds | replay:runE |
| H:OP_GUILD:AC_UPDATE | OP_GUILD | AC_UPDATE | Packets.cpp:4762 | Guild Agree: the leader changes the description or the 9 rank names | replay:runE |
| H:OP_GUILD:AC_GET | OP_GUILD | AC_GET | Packets.cpp:4822 | Guild Take: the description, the ranks or the bank | replay:runE |
| H:OP_GUILD:AC_PRIVATE | OP_GUILD | AC_PRIVATE | Packets.cpp:4865 | Guild Tell: a guild's member list, by its tag | replay:runE |
| H:OP_GUILD:AC_PUBLIC | OP_GUILD | AC_PUBLIC | Packets.cpp:4892 | Guild Report: a guild's info, by its tag | replay:runE |
| H:OP_GUILD:AC_DELETE | OP_GUILD | AC_DELETE | Packets.cpp:4918 | Guild Remove: they leave their guild | replay:runE |
| H:OP_GUILD:AC_SET | OP_GUILD | AC_SET | Packets.cpp:4935 | Guild Player: asks to join, through a recruiter on the map | replay:runE |
| H:OP_GUILD:AC_NEW | OP_GUILD | AC_NEW | Packets.cpp:4994 | Guild Create: makes the guild once enough players agreed to be in it | replay:runD2 |
| H:OP_GUILD:AC_DO | OP_GUILD | AC_DO | Packets.cpp:5048 | Guild Use: a recruiter takes in the player who asked them | replay:runE |
| H:OP_GUILD:AC_CONFIRM | OP_GUILD | AC_CONFIRM | Packets.cpp:5072 | Guild Accept: a player agrees to be in a guild that is being made | replay:runD2 |
| H:OP_GUILD:AC_REQUEST | OP_GUILD | AC_REQUEST | Packets.cpp:5108 | Guild Request: starts a new guild; 10 players with no guild must be on the map | replay:runD2 |
| H:OP_GUILD:AC_OPEN | OP_GUILD | AC_OPEN | Packets.cpp:5175 | Guild: everything at a guild master, with the session it handed out; one request a server each 5 seconds | replay:runD2 |
| H:OP_QUEST:AC_LIST | OP_QUEST | AC_LIST | Packets.cpp:5201 | Quest: List shows the quests, Accept answers a dialog, Use talks to a quest npc | replay:runF |
| H:OP_QUEST:AC_CONFIRM | OP_QUEST | AC_CONFIRM | Packets.cpp:5269 | Quest Accept: a dialog answer moves the quest on to the state its rule names | replay:runF |
| H:OP_QUEST:AC_DO | OP_QUEST | AC_DO | Packets.cpp:5340 | Quest Use: talking to a quest npc in view | replay:runF |
| H:OP_SKILL:AC_GET | OP_SKILL | AC_GET | Packets.cpp:5458 | StatSkill: Take learns a spell, Junk resets, Remove forgets, Open at a master, Add raises | replay:runE |
| H:OP_SKILL:AC_JUNK | OP_SKILL | AC_JUNK | Packets.cpp:5513 | StatSkill: Take learns a spell, Junk resets, Remove forgets, Open at a master, Add raises | replay:runE |
| H:OP_SKILL:AC_DELETE | OP_SKILL | AC_DELETE | Packets.cpp:5573 | StatSkill: Take learns a spell, Junk resets, Remove forgets, Open at a master, Add raises | replay:runE |
| H:OP_SKILL:AC_OPEN | OP_SKILL | AC_OPEN | Packets.cpp:5588 | StatSkill: Take learns a spell, Junk resets, Remove forgets, Open at a master, Add raises | replay:runE |
| H:OP_SKILL:AC_ADD | OP_SKILL | AC_ADD | Packets.cpp:5610 | StatSkill: Take learns a spell, Junk resets, Remove forgets, Open at a master, Add raises | replay:runE |
| H:OP_LAW:AC_REQUEST | OP_LAW | AC_REQUEST | Packets.cpp:5680 | Marriage: at the marriage npc, 1 approves a partner for 500 gold, 2 divorces for 10000 | replay:runF |
| H:OP_LAW:AC_OPEN | OP_LAW | AC_OPEN | Packets.cpp:5770 | Marriage: at the marriage npc, 1 approves a partner for 500 gold, 2 divorces for 10000 | replay:runF |
| H:OP_PRIEST:AC_OPEN | OP_PRIEST | AC_OPEN | Packets.cpp:5796 | Priest: Open at a free priest, Request asks the partner, Accept starts the wedding, Use says yes | replay:runF |
| H:OP_PRIEST:AC_REQUEST | OP_PRIEST | AC_REQUEST | Packets.cpp:5846 | Priest: Open at a free priest, Request asks the partner, Accept starts the wedding, Use says yes | replay:runF |
| H:OP_PRIEST:AC_CONFIRM | OP_PRIEST | AC_CONFIRM | Packets.cpp:5918 | Priest: Open at a free priest, Request asks the partner, Accept starts the wedding, Use says yes | replay:runF |
| H:OP_PRIEST:AC_DO | OP_PRIEST | AC_DO | Packets.cpp:5945 | Priest: Open at a free priest, Request asks the partner, Accept starts the wedding, Use says yes | replay:runF |
| H:OP_ADMIN:AC_PRIVATE | OP_ADMIN | AC_PRIVATE | Packets.cpp:5960 | AdminInteract: a message or a report to the admins | replay:runE |
| H:OP_ADMIN:AC_PUBLIC | OP_ADMIN | AC_PUBLIC | Packets.cpp:5974 | AdminInteract: a message or a report to the admins | replay:runE |
| H:OP_SYSTEM:AC_REQUEST | OP_SYSTEM | AC_REQUEST | Packets.cpp:5997 | Message: Request S, P or G for the server's numbers, the top players or the top guilds | replay:runE |
| H:OP_SYSTEM:AC_LIST | OP_SYSTEM | AC_LIST | Packets.cpp:6072 | Message: Request S, P or G for the server's numbers, the top players or the top guilds | replay:runE |
| H:OP_SYSTEM:AC_SYN1 | OP_SYSTEM | AC_SYN1 | Packets.cpp:6077 | Message: Request S, P or G for the server's numbers, the top players or the top guilds | replay:runE |
| H:OP_PCHAT:AC_OPEN | OP_PCHAT | AC_OPEN | Packets.cpp:6090 | Global: Open and Close the world chat; Player and Remove turn the whisper block on and off | replay:runE |
| H:OP_PCHAT:AC_CLOSE | OP_PCHAT | AC_CLOSE | Packets.cpp:6101 | Global: Open and Close the world chat; Player and Remove turn the whisper block on and off | replay:runE |
| H:OP_PCHAT:AC_SET | OP_PCHAT | AC_SET | Packets.cpp:6106 | Global: Open and Close the world chat; Player and Remove turn the whisper block on and off | replay:runE |
| H:OP_PCHAT:AC_DELETE | OP_PCHAT | AC_DELETE | Packets.cpp:6111 | Global: Open and Close the world chat; Player and Remove turn the whisper block on and off | replay:runE |

## Chat commands

| key | command | where | what | status |
|---|---|---|---|---|
| C:#kills/#kill | `#kills/#kill` | Packets.cpp:443 | player command | replay:runA2_v3 |
| C:$j/$f | `$j/$f` | Packets.cpp:460 | $j jails a player, $f frees one from the jail map ( guardian and up ) | replay:runC_v3 |
| C:$t | `$t` | Packets.cpp:502 | $t brings a player to the tile in front of you ( game master and up ) | replay:runC_v3 |
| C:$w | `$w` | Packets.cpp:555 | $w warps you to a player: in front of them, or for a light guide somewhere else on their map | replay:runC_v3 |
| C:$m | `$m` | Packets.cpp:615 | $m mutes a player ( guardian and up ) | replay:runC_v3 |
| C:$q | `$q` | Packets.cpp:636 | $q shakes the map with a quake of strength 1 to 7 ( game master and up ) | replay:runC_v3 |
| C:$g | `$g` | Packets.cpp:652 | $g turns the world ( global ) chat on or off ( game master and up ) | replay:runC_v3 |
| C:$d | `$d` | Packets.cpp:674 | $d speaks as another player, only for vult-r and arglon | replay:runG |
| C:$c | `$c` | Packets.cpp:700 | $c stats or $c config prints the server's numbers on the map ( guardian and up ) | replay:runC_v3 |
| C:$x | `$x` | Packets.cpp:736 | $x hides you, or shows you again ( guardian and up ) | replay:runC_v3 |
| C:$k/$s/$b | `$k/$s/$b` | Packets.cpp:760 | $k kicks, $s kicks with a 20 minute ban, $b bans for 2 hours ( game master ), up to 11 names | replay:runC_v3 |
| C:$i/$p/$a/$h | `$i/$p/$a/$h` | Packets.cpp:883 | $p shows a player's stats, $i the inventory and bank, $h flags a bot, $a asks the flag | replay:runC_v3 |
| C:$l/$u | `$l/$u` | Packets.cpp:1009 | $l freezes a player's movement, $u lets them walk again ( guardian and up ) | replay:runC_v3 |
| C:$r | `$r` | Packets.cpp:1043 | $r map reads your map again, $r guilds the top guilds ( high game master ) | replay:runE |
| C:$v | `$v` | Packets.cpp:1064 | $v plays a map's music to you and the players near you ( game master and up ) | replay:runC_v3 |
| C:$y | `$y` | Packets.cpp:1082 | $y warps you to the middle of a map by its number ( guardian and up ) | replay:runC_v3 |

## Database result callbacks (`Packets::MysqlCallback_Dispatch`)

| key | query type | where | what | status |
|---|---|---|---|---|
| D:DbQueryType_Login | DbQueryType_Login | Packets.cpp:6130 | Login: the password, the ban, a login still pending or online; then their characters | replay:runA2_v3 |
| D:DbQueryType_LoginCharacters | DbQueryType_LoginCharacters | Packets.cpp:6200 |  | replay:runA2_v3 |
| D:DbQueryType_CharacterCreate | DbQueryType_CharacterCreate | Packets.cpp:6206 | CharacterCreate: a new character on the start map, when the name is free | replay:runA2_v3 |
| D:DbQueryType_CharacterList | DbQueryType_CharacterList | Packets.cpp:6245 |  | replay:runA2_v3 |
| D:DbQueryType_AccountCheck | DbQueryType_AccountCheck | Packets.cpp:6254 | AccountCheck: the name is free; the reply carries the session for Create | replay:runA2_v3 |
| D:DbQueryType_AccountCreate | DbQueryType_AccountCreate | Packets.cpp:6269 | AccountCreate: the new account, with its password hidden and its ip | replay:runA2_v3 |
| D:DbQueryType_AccountChangePassword | DbQueryType_AccountChangePassword | Packets.cpp:6317 | AccountChangePassword: the old password must match | replay:runE |
| D:DbQueryType_GuildRankName | DbQueryType_GuildRankName | Packets.cpp:6343 | GuildRankName: the rank's name, then the member gets the rank, online or not | replay:runE |
| D:DbQueryType_GuildRankTarget | DbQueryType_GuildRankTarget | Packets.cpp:6381 |  | replay:runE |
| D:DbQueryType_GuildKickMember | DbQueryType_GuildKickMember | Packets.cpp:6407 | GuildKickMember: an offline member leaves the guild in the database | replay:runE |
| D:DbQueryType_GuildDescription | DbQueryType_GuildDescription | Packets.cpp:6430 |  | replay:runE |
| D:DbQueryType_GuildRanks | DbQueryType_GuildRanks | Packets.cpp:6440 |  | replay:runE |
| D:DbQueryType_GuildBank | DbQueryType_GuildBank | Packets.cpp:6465 |  | replay:runE |
| D:DbQueryType_GuildMemberList | DbQueryType_GuildMemberList | Packets.cpp:6473 |  | replay:runE |
| D:DbQueryType_GuildInfo | DbQueryType_GuildInfo | Packets.cpp:6496 | GuildInfo: the guild's name, tag, description, wealth, ranks, then its leaders | replay:runE |
| D:DbQueryType_GuildRankedMembers | DbQueryType_GuildRankedMembers | Packets.cpp:6550 |  | replay:runE |
| D:DbQueryType_GuildCreateCheck | DbQueryType_GuildCreateCheck | Packets.cpp:6578 | GuildCreateCheck: the name and tag are free; the players on the map are asked to join | replay:runD2 |
| D:DbQueryType_GuildRequestCheck | DbQueryType_GuildRequestCheck | Packets.cpp:6597 | GuildRequestCheck: 10 agreed and 50000 gold: the guild is made, its bank starts at 10000 | replay:runD2 |
| D:DbQueryType_GuildJoin | DbQueryType_GuildJoin | Packets.cpp:6652 | GuildJoin: each new member costs the guild's bank 1000 | replay:runE |
| D:DbQueryType_GuildTopList | DbQueryType_GuildTopList | Packets.cpp:6693 | GuildTopList: the top guilds again | replay:runE |

## Timed systems and server lifecycle

| key | system | where | status |
|---|---|---|---|
| T:Game_Tick | game tick: pings, timers, regen, removal, shutdown, kill-counter clear | Packets.cpp | replay:runA2_v3 |
| T:Players_Tick | players tick: queued actions | Players.cpp | replay:runE |
| T:Npc_Tick | NPC movement, attacks, spawns | Npccontrol.cpp | replay:runA2_v3 |
| T:Logins_Tick | login throttling | Logins.cpp | replay:runC_v3 |
| T:Door_Tick | doors close again | Doorcontrol.cpp | replay:runF |
| T:Effect_Tick | quakes, hp/tp drain, spikes | Effectcontrol.cpp | replay:runF |
| T:Event_Tick | evacuations and arenas | Eventcontrol.cpp | replay:runF |
| T:Wedding_Tick | wedding ceremonies | Weddings.cpp | replay:runF |
| T:Chest_Tick | chest refills | Chestcontrol.cpp | replay:runF |
| T:Status_Tick | endl_server status row, window panels | MainForm.cpp, Mysqlcontrols.cpp | replay:runF |
| T:Licence_Tick | licence and registered-name checks | MainForm.cpp, Serial.cpp | no-client-path:the oracle build bypasses the licence check, so no trace of the original can show it |
| L:Startup | boot log, DB init, caches, pub files, maps, quests, arenas, listener | MainForm.cpp | replay:runA2_v3 |
| L:Init | connection init handshake, version/ban replies | Packets.cpp Server_HandleInit | replay:runA2_v3 |
| L:Disconnect | socket close/error removes the player and saves | MainForm.cpp, Players.cpp | replay:runA2_v3 |
| L:Shutdown | shutdown: notify, remove all, flush caches, quit | Packets.cpp Server_Shutdown | replay:runG |
| L:ErrorLog | unhandled exceptions to logs/error.log | MainForm.cpp | no-client-path:the original wrote it in run E only for the double disconnect fault (SEMANTICS S-AV-E), which the port does not have; otherwise only the two S-AV fuzz inputs reach it |
| L:ChatLog | chat log files | Packets.cpp Server_AppendChatLog | replay:runE |

**171 of 173 features have a passing test; 2 have no client path in the original.**
