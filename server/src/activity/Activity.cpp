// A-ACTIVITY: the session events of [server] activity_log (verity_port.h). The units send every reply through
// Packets::Client_SendEncoded, so the replies that end a login, a create, a delete or a character's entry into the
// game are where the event is known. Only the family, the action and the reply code are read; the names are what the
// player's session already holds (the account's name once logged in, the new character as the list the create's
// reply carries holds it, the character's name once in the game). An account create's line has no name: the session
// holds none then (the name is only in the request). New code, built with the units because it reads their player.
#include <vcl.h>

#include "Packets.h"
#include "Player.h"
#include "Playercommand.h"
#include "verity_port.h"

#include <string>

namespace verity::activity {

namespace {

std::string text(const String& s)
{
    return s.c_str();
}

// A character create's refusals (CHARACTER RESULT): the reasons the clients show for them; nullptr for any other code.
const char* createRefusal(int code)
{
    switch (code) {
    case CharacterReply_Exists:
        return "exists";
    case CharacterReply_Full:
    case CharacterReply_FullRequest:
        return "full";
    case CharacterReply_NotApproved:
        return "not approved";
    default:
        return nullptr;
    }
}

const char* loginRefusal(int code)
{
    switch (code) {
    case LoginReply_WrongUser:
        return "no such account";
    case LoginReply_WrongUserPassword:
        return "wrong password";
    case LoginReply_Banned:
        return "banned";
    case LoginReply_LoggedIn:
        return "already logged in";
    case LoginReply_Busy:
        return "server busy";
    default:
        return "unknown";
    }
}

// The new character's name as stored, the form the game shows and enter game names: the character list the create's
// reply carries is the account's characters as loaded from the database (Login_SendCharacterList), and the pending
// name is the create's request in lower case (0.3.29K keeps the typed capitals, A-V03-NAMES).
std::string storedName(Player* player)
{
    const String pending = LowerCase(player->pending_char_name);
    for (Player* slot : player->character_slots) {
        if (slot != nullptr && LowerCase(slot->name) == pending) {
            return text(slot->name);
        }
    }
    return text(player->pending_char_name);
}

} // namespace

void Sent(Packets* packets, Player* player, unsigned char action, unsigned char family, const String& data)
{
    if (!port::ActivityLogOn()) {
        return;
    }
    if (player == nullptr || player->socket == nullptr || action != AC_RESULT || data.Length() < 2) {
        return;
    }
    Scktcomp::TCustomWinSocket* socket = player->socket;
    const int code = static_cast<int>(packets->DecodeNumber(data.SubString(1, 2)));
    if (family == OP_LOGIN) {
        if (code == LoginReply_Ok) {
            port::ActivityLoggedIn(socket, text(player->account_name));
        } else {
            port::ActivitySession(socket, "login refused",
                                  "code=" + std::to_string(code) + " (" + loginRefusal(code) + ")");
        }
    } else if (family == OP_ACCOUNT && code == AccountReply_Created) {
        port::ActivitySession(socket, "account created");
    } else if (family == OP_CHARACTER && code == CharacterReply_Ok) {
        const std::string name = storedName(player);
        port::ActivitySession(socket, "character created", name.empty() ? std::string() : "name=" + name);
    } else if (family == OP_CHARACTER && createRefusal(code) != nullptr) {
        // the name the create asked for, as the server checked it (lower case), while the request still holds it
        const std::string asked = text(player->pending_char_name);
        port::ActivitySession(socket, "create refused",
                              "code=" + std::to_string(code) + " (" + createRefusal(code) + ")" +
                                  (asked.empty() ? std::string() : " name=" + asked));
    } else if (family == OP_CHARACTER && code == CharacterReply_Deleted) {
        port::ActivitySession(socket, "character deleted");
    } else if (family == OP_PLAY && code == WelcomeCode_EnterGame) {
        port::ActivityEnteredGame(socket, text(player->name));
    }
}

} // namespace verity::activity
