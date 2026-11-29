// Seamless reconnect, the client half (Resume.h).
#include <verity/net/Resume.h>

#include <algorithm>
#include <charconv>
#include <iterator>
#include <sstream>

#if defined(__EMSCRIPTEN__)
#include <emscripten/em_js.h>
#include <emscripten/emscripten.h>

// The page side (client/web/verity-loader.js keeps Module.verityBuildId; verity-present.js holds the last frame while
// Module.verityHoldFrame is set; Module.verityReconnecting is for the tests).
// clang-format off
EM_JS(char*, VerityPageBuildId, (), {
    return stringToNewUTF8(String(Module.verityBuildId || "dev"));
});
EM_JS(void, VerityNoteReconnecting, (int on), {
    Module.verityReconnecting = !!on;
});
EM_JS(void, VerityHoldFrame, (int on), {
    Module.verityHoldFrame = !!on;
});
EM_JS(void, VerityStartVersionCheck, (), {
    Module.verityVersionCheck = 0;
    fetch("verity-version.json", { cache: "no-store" })
        .then((response) => (response.ok ? response.json() : null))
        .then((version) => {
            // An unreadable file says nothing about a change: the build the page started with stays the answer.
            Module.verityVersionCheck = version && version.build && Module.verityBuildId &&
                version.build !== Module.verityBuildId ? 2 : 1;
        })
        .catch(() => { Module.verityVersionCheck = 1; });
});
EM_JS(int, VerityVersionCheck, (), {
    return Module.verityVersionCheck === undefined ? 1 : Module.verityVersionCheck;
});
// clang-format on
#endif

namespace verity::net::resume {

#if defined(__EMSCRIPTEN__)
std::string PageBuildId()
{
    char* text = VerityPageBuildId();
    std::string id(text);
    free(text);
    return id;
}

void StartVersionCheck()
{
    VerityStartVersionCheck();
}

VersionCheck GetVersionCheck()
{
    switch (VerityVersionCheck()) {
    case 0:
        return VersionCheck::kPending;
    case 2:
        return VersionCheck::kChanged;
    default:
        return VersionCheck::kSame;
    }
}

void Session::SetReconnecting(bool on)
{
    reconnecting_ = on;
    VerityNoteReconnecting(on ? 1 : 0);
}

void Session::SetHoldFrame(bool on)
{
    VerityHoldFrame(on ? 1 : 0);
}
#else
std::string PageBuildId()
{
    return "native";
}

void StartVersionCheck() {}

VersionCheck GetVersionCheck()
{
    return VersionCheck::kSame;
}

void Session::SetReconnecting(bool on)
{
    reconnecting_ = on;
}

void Session::SetHoldFrame(bool) {}
#endif

namespace {

int ToInt(const std::string& text, int fallback)
{
    int value = fallback;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc() && result.ptr == text.data() + text.size() ? value : fallback;
}

std::string Triple(const Loaded::Pub& pub)
{
    return std::to_string(pub.checksum_high) + "," + std::to_string(pub.checksum_low) + "," +
           std::to_string(pub.records);
}

// The window a token or hello gives, kept to what PROTOCOL-EXT.md allows (1 to 3600 s).
int Window(const Line& line, int fallback)
{
    const auto found = line.fields.find("window");
    if (found == line.fields.end())
        return fallback;
    return std::clamp(ToInt(found->second, fallback), 1, 3600);
}

} // namespace

Line ParseLine(const std::string& text)
{
    Line line;
    std::istringstream stream(text);
    std::string word;
    if (!(stream >> line.verb))
        return line;
    while (stream >> word) {
        const auto equals = word.find('=');
        if (equals == std::string::npos)
            line.words.push_back(word);
        else if (equals > 0)
            line.fields[word.substr(0, equals)] = word.substr(equals + 1);
    }
    return line;
}

std::string HelloLine(const std::string& build_id)
{
    return "hello ext=1 client=" + build_id;
}

std::string ResumeLine(const Grant& grant, const Loaded& loaded)
{
    return "resume token=" + grant.token + " compat=" + grant.compat + " item=" + Triple(loaded.item) +
           " npc=" + Triple(loaded.npc) + " spell=" + Triple(loaded.spell) + " class=" + Triple(loaded.klass) +
           " map=" + std::to_string(loaded.map_id) + "," + std::to_string(loaded.map_checksum_high) + "," +
           std::to_string(loaded.map_checksum_low) + "," + std::to_string(loaded.map_file_size);
}

// Session

Session& Session::Instance()
{
    static Session session;
    return session;
}

void Session::EndOnPurpose(Transport& connection)
{
    if (!HasToken() || !connection.Connected())
        return;
    connection.SendText("logout");
    Forget();
}

void Session::OnServerLine(const std::string& text)
{
    const Line line = ParseLine(text);
    if (line.verb == "hello") {
        const auto compat = line.fields.find("compat");
        if (compat != line.fields.end())
            grant_.compat = compat->second;
        grant_.window_s = Window(line, grant_.window_s);
        const auto resume = line.fields.find("resume");
        if (resume != line.fields.end() && resume->second != "on")
            grant_.token.clear();
    } else if (line.verb == "token") {
        const auto value = line.fields.find("value");
        if (value != line.fields.end())
            grant_.token = value->second;
        grant_.window_s = Window(line, grant_.window_s);
    }
}

// Resumer

Resumer::Resumer(Factory factory, std::string host, int port, std::string build_id, Grant grant, Loaded loaded,
                 std::uint64_t now_ms)
    : factory_(std::move(factory)), host_(std::move(host)), port_(port), build_id_(std::move(build_id)),
      grant_(std::move(grant)), loaded_(loaded), started_ms_(now_ms),
      deadline_ms_(now_ms + static_cast<std::uint64_t>(grant_.window_s) * 1000),
      next_attempt_ms_(now_ms + kQuickRetryMs)
{
}

void Resumer::Fail(std::string reason)
{
    if (connection_)
        connection_->Close();
    connection_.reset();
    reason_ = std::move(reason);
    state_ = State::kFailed;
}

void Resumer::Retry(std::uint64_t now_ms)
{
    if (connection_)
        connection_->Close();
    connection_.reset();
    next_attempt_ms_ = now_ms + (now_ms - started_ms_ < kQuickForMs ? kQuickRetryMs : kSlowRetryMs);
}

Resumer::State Resumer::Poll(std::uint64_t now_ms)
{
    if (state_ != State::kTrying)
        return state_;
    if (now_ms >= deadline_ms_) {
        Fail("timeout");
        return state_;
    }
    if (!connection_) {
        if (now_ms < next_attempt_ms_)
            return state_;
        ++attempts_;
        connection_ = factory_();
        if (!connection_) {
            Fail("unavailable");
            return state_;
        }
        connection_->Connect(host_, port_);
    }
    for (const TransportEvent& event : connection_->Poll()) {
        switch (event.type) {
        case TransportEvent::Type::kConnected:
            connection_->SendText(HelloLine(build_id_));
            connection_->SendText(ResumeLine(grant_, loaded_));
            break;
        case TransportEvent::Type::kText: {
            const Line line = ParseLine(event.bytes);
            if (line.verb != "resume-result")
                break;
            const bool ok = std::find(line.words.begin(), line.words.end(), "ok") != line.words.end();
            const auto account = line.fields.find("account");
            const auto character = line.fields.find("character");
            if (ok && account != line.fields.end() && character != line.fields.end()) {
                account_ = account->second;
                character_ = ToInt(character->second, 0);
                state_ = State::kReady;
                return state_;
            }
            const auto reason = line.fields.find("reason");
            const std::string why = reason != line.fields.end() ? reason->second : "bad_message";
            // Another connection holding the token for a moment, or the server's database: worth another try.
            if (why == "in_use" || why == "unavailable") {
                Retry(now_ms);
                return state_;
            }
            Fail(why);
            return state_;
        }
        case TransportEvent::Type::kClosed:
        case TransportEvent::Type::kError:
            // The server is not back yet (refused) or dropped the attempt: try again after the next wait.
            Retry(now_ms);
            return state_;
        case TransportEvent::Type::kData:
            break;
        }
    }
    return state_;
}

} // namespace verity::net::resume
