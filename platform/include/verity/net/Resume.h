// Seamless reconnect, the client half (docs/server/PROTOCOL-EXT.md; docs/client/ADAPTATIONS.md, "Seamless
// reconnect"). The game's connection says `hello` and keeps the token the server sends on entering the game, in
// memory only. When that connection is lost in game, a Resumer tries new connections (every 0.25 s for 10 s, then
// every second, while the token's window lasts), each sending `hello` and `resume` with what the client has loaded.
// The one the server answers `resume-result ok` is handed to the game's socket, which then logs in as the original
// does.
#pragma once

#include <verity/net/Transport.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace verity::net::resume {

// One extension line split into its verb, its key=value fields and its bare words (`ok`, `refused`).
struct Line {
    std::string verb;
    std::map<std::string, std::string> fields;
    std::vector<std::string> words;
};
Line ParseLine(const std::string& text);

// What the server issued on the game's connection.
struct Grant {
    std::string compat; // from the server's hello
    std::string token;  // from `token value=`
    int window_s = 30;  // from `token window=` (or the hello)
};

// What the client has loaded, as the WELCOME REQUEST reply gave it (PROTOCOL-EXT.md, "The resume handshake").
struct Loaded {
    struct Pub {
        int checksum_high = 0;
        int checksum_low = 0;
        int records = 0;
    };
    Pub item, npc, spell, klass;
    int map_id = 0;
    int map_checksum_high = 0;
    int map_checksum_low = 0;
    int map_file_size = 0;
};

std::string HelloLine(const std::string& build_id);
std::string ResumeLine(const Grant& grant, const Loaded& loaded);

// The game connection's side: the grant the server gave and the close that ended the connection. One per program
// (the game has one connection).
class Session {
public:
    static Session& Instance();

    // A text line on the game's connection.
    void OnServerLine(const std::string& text);
    void NoteClose(int close_code) { close_code_ = close_code; }
    int CloseCode() const { return close_code_; }
    bool HasToken() const { return !grant_.token.empty() && !grant_.compat.empty(); }
    const Grant& GetGrant() const { return grant_; }
    void Forget() { grant_.token.clear(); }
    // The game closes its connection on purpose (the player leaves the game for the menu, or quits): on a connection
    // that said `hello` and holds a token, `logout` goes first, so the server deletes the token at once instead of
    // holding it for a resume, and the token is forgotten here (PROTOCOL-EXT.md, "The token"). The caller closes the
    // connection after. A connection the server or the network closed is never passed here: it keeps its token.
    void EndOnPurpose(Transport& connection);

    // The connection a Resumer made, waiting for the game's socket to adopt it.
    void Offer(std::unique_ptr<Transport> connection) { offered_ = std::move(connection); }
    std::unique_ptr<Transport> TakeOffered() { return std::move(offered_); }
    bool HasOffered() const { return offered_ != nullptr; }

    // While reconnecting the player's input is not delivered (the game shows its own box, and later logs in again
    // underneath). The page keeps Module.verityReconnecting for its tests.
    void SetReconnecting(bool on);
    bool Reconnecting() const { return reconnecting_; }
    // While the game logs in again through its menu, the page keeps the last game frame on screen (the game's own
    // reconnecting box over the game) and shows none of the menu frames.
    void SetHoldFrame(bool on);

    // Work the reconnect does on each pass of the application loop (installed by the game side, client/adapt).
    void SetPassHook(std::function<void()> hook) { pass_hook_ = std::move(hook); }
    void RunPass()
    {
        if (pass_hook_)
            pass_hook_();
    }

private:
    Grant grant_;
    int close_code_ = 0;
    std::unique_ptr<Transport> offered_;
    bool reconnecting_ = false;
    std::function<void()> pass_hook_;
};

// The page's build (verity-version.json): a resume is only for the same build, since a new one may read the data
// differently. StartVersionCheck fetches the file again; the answer comes later.
enum class VersionCheck { kPending, kSame, kChanged };
std::string PageBuildId();
void StartVersionCheck();
VersionCheck GetVersionCheck();

// Tries to resume until it gets `ok`, a refusal it cannot retry, or the window ends.
class Resumer {
public:
    enum class State { kTrying, kReady, kFailed };
    using Factory = std::function<std::unique_ptr<Transport>()>;

    // The wait before each attempt, in milliseconds: kQuickRetryMs for the first kQuickForMs (a restarted server is
    // listening again within seconds, and the attempt after that is the one that resumes), then kSlowRetryMs.
    static constexpr std::uint32_t kQuickRetryMs = 250;
    static constexpr std::uint32_t kQuickForMs = 10000;
    static constexpr std::uint32_t kSlowRetryMs = 1000;

    Resumer(Factory factory, std::string host, int port, std::string build_id, Grant grant, Loaded loaded,
            std::uint64_t now_ms);
    State Poll(std::uint64_t now_ms);

    State GetState() const { return state_; }
    const std::string& Account() const { return account_; }
    int Character() const { return character_; }
    // kFailed: a server reason (invalid, expired, compat, content_changed ...) or `timeout`.
    const std::string& Reason() const { return reason_; }
    int Attempts() const { return attempts_; }
    // kReady: the resumed connection, for the game's socket.
    std::unique_ptr<Transport> TakeConnection() { return std::move(connection_); }

private:
    void Fail(std::string reason);
    void Retry(std::uint64_t now_ms);

    Factory factory_;
    std::string host_;
    int port_;
    std::string build_id_;
    Grant grant_;
    Loaded loaded_;
    std::uint64_t started_ms_;
    std::uint64_t deadline_ms_;
    std::uint64_t next_attempt_ms_;
    std::unique_ptr<Transport> connection_;
    State state_ = State::kTrying;
    std::string account_;
    int character_ = 0;
    std::string reason_;
    int attempts_ = 0;
};

} // namespace verity::net::resume
