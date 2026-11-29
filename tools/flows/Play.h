// A player in the game over the WebSocket, with the extension's text frames (docs/server/PROTOCOL-EXT.md): the hello,
// the original's character create and select, and the resume token the server sends on entering (ADAPTATIONS.md
// A-RESUME). The resume and dbtool flows play through these.
#pragma once

#include "AccountFlow.h"
#include "EoClient.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace verity::flows::play {

inline constexpr int OP_CHARACTER = 3;
inline constexpr int OP_PLAY = 5;
inline constexpr int AC_MSG = 15;
inline constexpr int LOGIN_BANNED = 4;
inline constexpr int LOGIN_BUSY = 6;
inline constexpr int CHARACTER_REPLY_OK = 5; // CharacterReply_Ok, Packets.h
inline constexpr std::string_view kCompat = "verity-0.0.28-r1";

// account::Start with the activity log on (its lines show how each connection ended).
account::Started Start(const std::filesystem::path& exe, const std::filesystem::path& root, const std::string& dbName);

// A WebSocket session on 127.0.0.1:`ws`; with `hello`, the extension's hello, which must offer resume. Throws
// FlowError when it does not.
Session Connect(int ws, bool hello = true);
// A login's reply code. `retryBusy`: asked again while the server answers Busy (its login queue is over its
// threshold); `untilGone`: while it answers LoggedIn, as it does until it has removed the account's last connection.
int LoginCode(Session& s, std::string_view name, std::string_view password, bool retryBusy = false,
              bool untilGone = false);
// A new character on the logged-in session (after the create cooldown); its id. Throws FlowError, with the reply,
// when the server does not store it.
long long NewCharacter(Session& s, std::string_view name);
// WELCOME REQUEST then WELCOME MSG for `character`; the resume line's content fields from the select reply.
std::string Enter(Session& s, long long character);
// The token frame the server sends on entering; its value.
std::string TokenOf(Session& s);

struct Player {
    std::string name;
    long long character = 0;
    std::string content;
    std::string token;
    Session session;
};
// An account `name` (password "secret1") with the character `name` + "c", in the game, pings answered.
Player MakePlayer(int ws, const std::string& name);
// Closes the player's connection and gives the server a second to save and remove the player (the token then has its
// window).
void Drop(Player& p);

// A resume line for `token` on a new connection (with the hello): the connection and the server's answer.
std::pair<Session, std::string> Resume(int ws, const std::string& token, const std::string& content);
// A full resume: the result line, then the login code (none when refused); in the game on success, with the new
// token and connection in `p`.
struct Resumed {
    std::string result;
    std::optional<int> code;
};
Resumed ResumeAndLogin(int ws, Player& p, bool retryBusy = false);

} // namespace verity::flows::play
