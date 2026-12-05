// A-ONECHAR: one character, once in the game (verity_port.h).
//
// The original lets a connection enter the game as a character of its own list (Packets.cpp, WELCOME MSG): the list
// is read from endl_characters at the login (DbQueryType_LoginCharacters) and kept in the connection's character
// slots, and WELCOME MSG looks only there [code]. One account has one connection (the login refuses a second: LoggedIn,
// Players::IsAccountIdentOnline), so in the original a character is in the game at most once. A character row that is
// moved to another account while a connection of its old account holds it in its list breaks that: both lists name
// it, and both connections can enter it. Our operator tool does move rows (verity-restore's restore of a bot's
// character, which waits for online = 0, and online is 0 at the character list).
//
// New code, built with the units because it reads their players.
#include <vcl.h>

#include "Player.h"
#include "Players.h"
#include "verity_port.h"

namespace verity::onechar {

bool InTheGame(Players* players, int characterId)
{
    for (const Player* p : players->players) {
        if (p->logged_in && p->character_id == characterId) {
            return true;
        }
    }
    return false;
}

} // namespace verity::onechar
