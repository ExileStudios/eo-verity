// A-DBERROR: a database statement that fails is written to the server log (verity_port.h). The original's database
// thread ran every statement inside `catch (...) {}`, so a failed write (a full disk, a locked file, a broken
// statement) was invisible: the game went on as if it had worked, and a select that failed left its request
// unanswered. What the clients receive does not change; only the log learns of it.
#include "verity_port.h"

#include <compat/SysUtils.h>

#include <chrono>
#include <cstdio>
#include <exception>
#include <functional>
#include <mutex>
#include <string>
#include <utility>

namespace verity::port {

namespace {

struct State {
    std::mutex lock;
    std::function<void(const std::string&)> log;
    std::function<long long()> nowMs;
    long long lastLoggedMs = 0;
    bool loggedOnce = false;
    long suppressed = 0;
};

State& state()
{
    static State s;
    return s;
}

long long steadyMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// The game's query types (Mysqltask.h DbQueryType); a number not listed is printed alone.
const char* queryTypeName(int type)
{
    switch (type) {
    case 1:
        return "a silent write";
    case 64:
        return "Login";
    case 65:
        return "LoginCharacters";
    case 66:
        return "AccountChangePassword";
    case 67:
        return "AccountCheck";
    case 68:
        return "AccountCreate";
    case 69:
        return "CharacterCreate";
    case 70:
        return "CharacterList";
    case 71:
        return "GuildRankName";
    case 72:
        return "GuildRankTarget";
    case 73:
        return "GuildKickMember";
    case 74:
        return "GuildDescription";
    case 75:
        return "GuildRanks";
    case 76:
        return "GuildBank";
    case 77:
        return "GuildMemberList";
    case 78:
        return "GuildInfo";
    case 79:
        return "GuildRankedMembers";
    case 80:
        return "GuildCreateCheck";
    case 81:
        return "GuildRequestCheck";
    case 82:
        return "GuildJoin";
    case 83:
        return "GuildTopList";
    default:
        return nullptr;
    }
}

// The error's own words, on one line. Never the statement: it can carry a password or a player's text. A driver's
// message that quotes part of the statement ("near ...", or a quoted value) is cut there.
std::string safeMessage(std::string message)
{
    for (char& c : message) {
        if (c == '\r' || c == '\n' || c == '\t') {
            c = ' ';
        }
    }
    for (const char* cut : {" near ", "'", "\""}) {
        const auto at = message.find(cut);
        if (at != std::string::npos) {
            message = message.substr(0, at) + " [...]";
        }
    }
    const auto first = message.find_first_not_of(' ');
    message = first == std::string::npos ? std::string() : message.substr(first);
    while (message.find("  ") != std::string::npos) {
        message.erase(message.find("  "), 1);
    }
    return message.empty() ? std::string("no message") : message;
}

std::string currentMessage()
{
    try {
        throw;
    } catch (const Sysutils::Exception& e) {
        return safeMessage(e.Message.str());
    } catch (const std::exception& e) {
        return safeMessage(e.what());
    } catch (...) {
        return "an exception of unknown type";
    }
}

} // namespace

void SetDatabaseErrorLog(std::function<void(const std::string& line)> log, std::function<long long()> nowMs)
{
    State& s = state();
    const std::lock_guard<std::mutex> hold(s.lock);
    s.log = std::move(log);
    s.nowMs = std::move(nowMs);
    s.lastLoggedMs = 0;
    s.loggedOnce = false;
    s.suppressed = 0;
}

void DatabaseStatementFailed(int queryType)
{
    const std::string error = currentMessage();
    State& s = state();
    const std::lock_guard<std::mutex> hold(s.lock);
    const long long now = s.nowMs ? s.nowMs() : steadyMs();
    if (s.loggedOnce && now - s.lastLoggedMs < kDatabaseErrorLogIntervalMs) {
        ++s.suppressed; // a dead disk fails every statement: one line per interval, with the count
        return;
    }
    const char* name = queryTypeName(queryType);
    std::string line = std::string("database: ") + (name != nullptr ? name : "a statement") + " (query type " +
                       std::to_string(queryType) + ") failed: " + error;
    if (s.suppressed > 0) {
        line += " (" + std::to_string(s.suppressed) + " more failed since the last line)";
    }
    s.suppressed = 0;
    s.loggedOnce = true;
    s.lastLoggedMs = now;
    if (s.log) {
        s.log(line);
    } else {
        std::fprintf(stderr, "[verity-server] %s\n", line.c_str());
        std::fflush(stderr);
    }
}

} // namespace verity::port
