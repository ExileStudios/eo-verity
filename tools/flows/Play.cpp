#include "Play.h"

#include "verity/tools/EoNumber.h"

#include <chrono>
#include <cstdio>
#include <vector>

namespace verity::flows::play {

namespace {

long long Number(std::string_view data, std::size_t at, std::size_t width)
{
    return static_cast<long long>(tools::DecodeEoNumber(data.substr(at, width)));
}

std::string Encoded(long long value, int width)
{
    return tools::EncodeEoNumber(static_cast<std::uint64_t>(value), width);
}

} // namespace

account::Started Start(const std::filesystem::path& exe, const std::filesystem::path& root, const std::string& dbName)
{
    return account::Start(exe, root, dbName, "legacy", {{"VERITY_SERVER_ACTIVITY_LOG", "on"}});
}

Session Connect(int ws, bool hello)
{
    Session s = Session::WebSocket("127.0.0.1", ws);
    if (hello) {
        s.SendText("hello ext=1 client=resume_flow");
        const std::string reply = s.RecvText();
        if (reply.rfind("hello ext=1 compat=" + std::string(kCompat) + " resume=on", 0) != 0) {
            throw FlowError("hello: " + reply);
        }
    }
    return s;
}

int LoginCode(Session& s, std::string_view name, std::string_view password, bool retryBusy, bool untilGone)
{
    RequestOptions options;
    if (retryBusy) {
        options.againOn.push_back(Encoded(LOGIN_BUSY, 2));
    }
    if (untilGone) {
        options.againOn.push_back(Encoded(account::LOGIN_LOGGED_IN, 2));
    }
    const std::string data = s.Request(OP_LOGIN, AC_REQUEST, Fields({name, password}), options);
    return static_cast<int>(Number(data, 0, 2));
}

long long NewCharacter(Session& s, std::string_view name)
{
    s.Send(OP_CHARACTER, AC_REQUEST, "NEW");
    const std::string asked = s.Expect(OP_CHARACTER, AC_RESULT);
    const long long session = Number(asked, 0, 2);
    // The same create cooldown as an account's (account::Create), which an account made on this connection set:
    // waited out, and sent again only after a long silence, since a copy while the first is pending drops the
    // connection (pending_char_name, kSilence).
    const std::string named = std::string(name) + "\xFF";
    const std::string form = Encoded(session, 2) + std::string("\x01\xFE\x02\xFE\x01\xFE\x01\xFE\xFF", 9) + named;
    Sleep(kCreateCooldown);
    const auto started = std::chrono::steady_clock::now();
    RequestOptions options;
    options.reply = std::pair{OP_CHARACTER, AC_RESULT};
    const std::string data = s.Request(OP_CHARACTER, AC_NEW, form, options);
    const bool resent = s.stale() == Packet{OP_CHARACTER, AC_RESULT, data}; // the reply it got after a resend
    const std::size_t at = data.find(named);
    if (at == std::string::npos) {
        // CHARACTER RESULT without the new name: its reply code (CharacterReply_*, Packets.cpp) says why. Ok (5)
        // without it: the INSERT failed, and the original answers with the list as it stands (A-DBERROR).
        const long long code = Number(data, 0, 2);
        const std::string why =
            code == CHARACTER_REPLY_OK
                ? "the server answered Ok but the character was not stored (see the database error in the server log)"
                : "reply code " + std::to_string(code) + " (CharacterReply_*, Packets.h)";
        char took[32];
        std::snprintf(took, sizeof took, "%.1f",
                      std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
        throw FlowError("create " + std::string(name) + ": " + why + ". CHARACTER RESULT (family " +
                        std::to_string(OP_CHARACTER) + ", action " + std::to_string(AC_RESULT) + ") after " + took +
                        " s" + (resent ? ", sent again" : "") + ", data " + Hex(data) +
                        "; the NEW request's reply was " + Hex(asked));
    }
    return Number(data, at + named.size(), 4);
}

std::string Enter(Session& s, long long character)
{
    s.Send(OP_PLAY, AC_REQUEST, Encoded(character, 4));
    std::string data = s.Expect(OP_PLAY, AC_RESULT);
    if (Number(data, 0, 2) != 1) {
        throw FlowError("select refused: " + Hex(data.substr(0, 2)));
    }
    const long long welcome = Number(data, 2, 2);
    const long long fields[] = {Number(data, 8, 2), Number(data, 10, 2), Number(data, 12, 2), Number(data, 14, 3)};
    std::vector<long long> pubs;
    for (std::size_t i = 17; i < 41; i += 2) {
        pubs.push_back(Number(data, i, 2));
    }
    auto three = [&](std::size_t from) {
        return std::to_string(pubs[from]) + "," + std::to_string(pubs[from + 1]) + "," + std::to_string(pubs[from + 2]);
    };
    const std::string content = " item=" + three(0) + " npc=" + three(3) + " spell=" + three(6) + " class=" + three(9) +
                                " map=" + std::to_string(fields[0]) + "," + std::to_string(fields[1]) + "," +
                                std::to_string(fields[2]) + "," + std::to_string(fields[3]);
    s.Send(OP_PLAY, AC_MSG, Encoded(welcome, 3) + Encoded(character, 4));
    data = s.Expect(OP_PLAY, AC_RESULT);
    if (Number(data, 0, 2) != 2) {
        throw FlowError("enter refused: " + Hex(data.substr(0, 2)));
    }
    return content;
}

std::string TokenOf(Session& s)
{
    const std::string frame = s.RecvText();
    if (frame.rfind("token value=", 0) != 0) {
        throw FlowError("expected a token, got " + frame);
    }
    // "token value=TOKEN ...": the value field's text after its "="
    const std::size_t from = frame.find('=') + 1;
    const std::size_t end = frame.find(' ', from);
    return frame.substr(from, end == std::string::npos ? std::string::npos : end - from);
}

Player MakePlayer(int ws, const std::string& name)
{
    Session s = Connect(ws);
    s.Init();
    s.answerPings = true; // the join may outlast two pings (kSilence), which the server would remove it for
    account::Create(s, name, "secret1");
    if (LoginCode(s, name, "secret1") != LOGIN_OK) {
        throw FlowError("login " + name + " failed");
    }
    const long long character = NewCharacter(s, name + "c");
    std::string content = Enter(s, character);
    std::string token = TokenOf(s);
    return Player{name, character, std::move(content), std::move(token), std::move(s)};
}

void Drop(Player& p)
{
    p.session.Close();
    Sleep(Seconds(1.0)); // the server sees the close: the player is saved and removed, the token gets its window
}

std::pair<Session, std::string> Resume(int ws, const std::string& token, const std::string& content)
{
    Session s = Connect(ws);
    s.SendText("resume token=" + token + " compat=" + std::string(kCompat) + content);
    std::string result = s.RecvText();
    return {std::move(s), std::move(result)};
}

Resumed ResumeAndLogin(int ws, Player& p, bool retryBusy)
{
    auto [s, result] = Resume(ws, p.token, p.content);
    if (result.rfind("resume-result ok", 0) != 0) {
        s.Close();
        return {result, std::nullopt};
    }
    s.Init();
    const int code = LoginCode(s, p.name, "", retryBusy);
    if (code == LOGIN_OK) {
        Enter(s, p.character);
        p.token = TokenOf(s);
        p.session = std::move(s);
    } else {
        s.Close();
    }
    return {result, code};
}

} // namespace verity::flows::play
