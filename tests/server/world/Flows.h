// What a player does, as requests on a Client (the in-process twins of verity-flow account and
// verity-flow resume). Each returns what the server answered; none sleeps: the world's game seconds are ticks.
#pragma once

#include "world/World.h"

#include <optional>
#include <string>
#include <vector>

namespace verity::test {

// One game second: Game_Tick's once-a-second block runs every 100 fires of the game timer (Mainform timerTimer,
// Packets::Game_Tick).
inline constexpr int kTicksPerSecond = 100;

struct AccountForm {
    std::string name;
    std::string password = "secret1";
    std::string realName = "Real Name";
    std::string location = "Location";
    std::string email = "mail@example.com";
};

// ACCOUNT REQUEST (the name's check), then ACCOUNT NEW with the session it gave, once the create cooldown allows it.
// The reply codes (AccountReply_*): the check's when it refused, else the create's.
int CreateAccount(World& world, Client& c, const AccountForm& form);
// LOGIN REQUEST: the reply code (LoginReply_*) and, for Ok, the reply's data.
struct LoginResult {
    int code = 0;
    std::string data;
};
LoginResult Login(Client& c, const std::string& name, const std::string& password);

struct CharacterForm {
    std::string name;
    int gender = 1;
    int hairStyle = 2;
    int hairColor = 1;
    int skin = 1;
};
// CHARACTER REQUEST NEW and CHARACTER NEW. The reply (nullopt when the server dropped the create without a word) and
// the new character's id when the list names it.
struct CharacterResult {
    std::optional<Packet> reply;
    int code = 0;
    std::optional<int> id;
};
CharacterResult CreateCharacter(World& world, Client& c, const CharacterForm& form);

// A connection from `address` with an account and one character, logged in, not yet in the game.
struct NewPlayerResult {
    Client* client = nullptr;
    int characterId = 0;
};
NewPlayerResult NewPlayer(World& world, const std::string& account, const std::string& character,
                          const std::string& address = "10.1.2.3", int major = 0, int minor = 0, int patch = 28);

// The id after a character's name in a character list (LOGIN RESULT, CHARACTER RESULT): the name, a break, then
// the id in 4 bytes (Packets.cpp Login_SendCharacterList).
std::optional<int> IdInList(const std::string& data, const std::string& name);

} // namespace verity::test
