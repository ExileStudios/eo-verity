// A-ACTIVITY: [server] activity_log, one console line per connection and session event (verity_port.h). The original
// showed its players in the window's list and logged none of this; a console server needs the lines instead. Each
// line starts with the host's local time (HH:MM:SS, 24-hour, as the original's own log files carry the time) and
// names the connection by its id (#12), and the account and character once the session holds them. Never a password,
// a hash, a token, chat or a packet's contents. With the log off (the default) every call returns at once.
#include <ScktComp.hpp>

#include "verity_port.h"

#include <boost/asio/error.hpp>

#include <array>
#include <ctime>
#include <functional>
#include <string>
#include <utility>

namespace verity::port {

namespace {

struct Sink {
    std::function<void(const std::string&)> log;
    std::function<std::tm()> clock;
};

Sink& sink()
{
    static Sink s;
    return s;
}

std::tm localNow()
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    return local;
}

void emit(const std::string& line)
{
    const std::tm at = sink().clock ? sink().clock() : localNow();
    std::array<char, 16> stamp{};
    if (std::strftime(stamp.data(), stamp.size(), "%H:%M:%S", &at) == 0) {
        stamp = {'?', '?', ':', '?', '?', ':', '?', '?'};
    }
    sink().log(std::string(stamp.data()) + " " + LogText(line)); // A-LOGTEXT: an account name can hold a newline
}

bool live(const Scktcomp::TCustomWinSocket* socket)
{
    return sink().log && socket != nullptr && socket->connected();
}

std::string where(const Scktcomp::TCustomWinSocket& socket)
{
    return std::string(socket.isWebSocket() ? "ws " : "tcp ") + socket.RemoteAddress.str();
}

// Who ended the connection. A client that closes with bytes it has not read (the server's pings, the map's news)
// resets the connection instead of closing it, as Windows does and as the stock clients do: the socket reports the
// reset as an error, and the original's error handler only marks the player for removal, so the server's own close
// comes later. That is still the client's hang-up.
std::string cause(const Scktcomp::TCustomWinSocket& socket)
{
    const auto& activity = socket.activity();
    if (activity.closedByPeer) {
        return "closed by the client";
    }
    if (activity.socketError == static_cast<int>(boost::asio::error::connection_reset) ||
        activity.socketError == static_cast<int>(boost::asio::error::connection_aborted)) {
        return "closed by the client (connection reset)";
    }
    if (activity.socketError != 0) {
        return "connection lost (socket error " + std::to_string(activity.socketError) + ")";
    }
    if (!activity.droppedFor.empty()) {
        return "closed by the server (" + activity.droppedFor + ")";
    }
    return "closed by the server";
}

// A family's and an action's name, as the protocol's documents write them (OP_CHARACTER is CHARACTER, AC_NEW is NEW);
// a number for one the units do not name.
std::string familyName(int family)
{
    static const std::array<const char*, 53> names = {
        nullptr,       "SECURITY", "ACCOUNT", "CHARACTER", "LOGIN",   "PLAY",   "MOVE",    "DIR",      "SIT",
        "EMOTE",       nullptr,    "ATTACK",  "MAGIC",     "SHOP",    "ITEM",   nullptr,   "SKILL",    "PCHAT",
        "CHAT",        "MAP",      nullptr,   "MUSIC",     "PLAYERS", "PLAYER", "GROUP",   "REFRESH",  "NPC",
        "PLAYERRANGE", "NPCRANGE", "RANGE",   "PAPERDOLL", "EFFECT",  "TRADE",  "CHEST",   "DOOR",     "SYSTEM",
        "BANK",        "LOCKER",   "BARBER",  "GUILD",     "SOUND",   "REST",   "GAMEBAR", "MSGBOARD", "M_NPC",
        "ARENA",       "PRIEST",   "LAW",     "ADMIN",     "INN",     "QUEST",  "BOOK",    "BOSS"};
    if (family >= 0 && family < static_cast<int>(names.size()) && names[static_cast<std::size_t>(family)] != nullptr) {
        return names[static_cast<std::size_t>(family)];
    }
    return family == 249 ? "CAPTCHA" : "family " + std::to_string(family);
}

std::string actionName(int action)
{
    static const std::array<const char*, 36> names = {
        nullptr,  "REQUEST", "CONFIRM", "RESULT", "DELETE", "UPDATE", "NEW",   "ADD",  "SET",
        "GET",    "DO",      "BUY",     "SELL",   "OPEN",   "CLOSE",  "PLAY",  "HIT",  "CAST",
        "LIST",   nullptr,   "PRIVATE", "PUBLIC", "GLOBAL", "SYSTEM", "DROP",  "JUNK", "GIVE",
        "PICKUP", "REMOVE",  "RANK",    "SELF",   "TARGET", nullptr,  "GROUP", "TALK", "SWAP"};
    if (action >= 0 && action < static_cast<int>(names.size()) && names[static_cast<std::size_t>(action)] != nullptr) {
        return names[static_cast<std::size_t>(action)];
    }
    switch (action) {
    case 220:
        return "CONFIG";
    case 240:
        return "SYN1";
    case 241:
        return "SYN2";
    case 242:
        return "SYN3";
    case 250:
        return "ERROR";
    default:
        return "action " + std::to_string(action);
    }
}

// The value of `key=` in a resume reply, up to the next space.
std::string field(const std::string& frame, const std::string& key)
{
    const auto at = frame.find(" " + key + "=");
    if (at == std::string::npos) {
        return {};
    }
    const auto from = at + key.size() + 2;
    return frame.substr(from, frame.find(' ', from) - from);
}

} // namespace

void SetActivityLog(std::function<void(const std::string& line)> log, std::function<std::tm()> clock)
{
    sink().log = std::move(log);
    sink().clock = std::move(clock);
}

bool ActivityLogOn()
{
    return static_cast<bool>(sink().log);
}

void ActivityLine(const std::string& line)
{
    if (sink().log) {
        emit(line);
    }
}

std::string ActivityWho(const Scktcomp::TCustomWinSocket& socket)
{
    std::string line = "#" + std::to_string(socket.SocketHandle);
    const auto& activity = socket.activity();
    if (!activity.account.empty()) {
        line += " account=" + activity.account;
    }
    if (!activity.character.empty()) {
        line += " character=" + activity.character;
    }
    return line;
}

void ActivityConnected(Scktcomp::TCustomWinSocket* socket)
{
    if (!live(socket)) {
        return;
    }
    emit("connect " + ActivityWho(*socket) + " " + where(*socket));
}

void ActivitySocketError(Scktcomp::TCustomWinSocket* socket, int code)
{
    if (live(socket) && socket->activity().socketError == 0) {
        socket->activity().socketError = code;
    }
}

void ActivityEnded(Scktcomp::TCustomWinSocket* socket)
{
    if (!sink().log || socket == nullptr) {
        return;
    }
    const auto& activity = socket->activity();
    // A character in the game leaves it here, unless the connection's resume token is held: then the player comes back
    // within the window (the resume's line), or the window's end is the logout (main.cpp).
    if (!activity.character.empty() && !activity.heldForResume) {
        emit("logout " + ActivityWho(*socket));
    }
    emit("disconnect " + ActivityWho(*socket) + " " + where(*socket) + ", " + cause(*socket) +
         (activity.heldForResume ? ", held for resume" : ""));
}

void ActivityPacketStarted(Scktcomp::TCustomWinSocket* socket)
{
    if (live(socket)) {
        socket->activity().packet.clear();
    }
}

void ActivityPacketRead(Scktcomp::TCustomWinSocket* socket, int family, int action)
{
    if (live(socket)) {
        socket->activity().packet = familyName(family) + " " + actionName(action);
    }
}

void ActivityPacketDropped(Scktcomp::TCustomWinSocket* socket)
{
    if (live(socket)) {
        auto& activity = socket->activity();
        activity.droppedFor = activity.packet.empty() ? "a packet too short to read" : activity.packet;
    }
}

void ActivityResumeReply(Scktcomp::TCustomWinSocket* socket, const std::string& frame)
{
    if (!live(socket)) {
        return;
    }
    if (frame.rfind("resume-result ok ", 0) == 0) {
        auto& activity = socket->activity();
        activity.resuming = true;
        activity.account = field(frame, "account");
        emit("resume ok " + ActivityWho(*socket));
    } else if (frame.rfind("resume-result refused ", 0) == 0) {
        emit("resume refused " + ActivityWho(*socket) + " reason=" + field(frame, "reason"));
    }
}

void ActivitySession(Scktcomp::TCustomWinSocket* socket, const std::string& event, const std::string& detail)
{
    if (!live(socket)) {
        return;
    }
    emit(event + " " + ActivityWho(*socket) + (detail.empty() ? std::string() : " " + detail));
}

void ActivityLoggedIn(Scktcomp::TCustomWinSocket* socket, const std::string& account)
{
    if (!live(socket)) {
        return;
    }
    socket->activity().account = account;
    if (!socket->activity().resuming) { // a resume's own login: part of the resume's line
        emit("login ok " + ActivityWho(*socket));
    }
}

void ActivityEnteredGame(Scktcomp::TCustomWinSocket* socket, const std::string& character)
{
    if (!live(socket)) {
        return;
    }
    auto& activity = socket->activity();
    activity.character = character;
    if (activity.resuming) { // the resume is complete: the player is back where the drop left them
        activity.resuming = false;
        return;
    }
    emit("enter game " + ActivityWho(*socket));
}

} // namespace verity::port
