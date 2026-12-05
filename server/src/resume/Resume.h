// Seamless reconnect for WebSocket players (ADAPTATIONS.md A-RESUME, docs/server/PROTOCOL-EXT.md).
//
// A client that said `hello` gets a resume token when it enters the game. After a dropped connection or a planned
// restart, it presents the token on a new connection with the ids of the content it has loaded. When the token is
// valid and nothing it loaded is stale, that connection may log in to the token's account without the password.
// The login itself is the original's: every check, every reply. The service keeps no game state; it only grants.
//
// Tokens live in the database (endl_resume_tokens, docs/server/SCHEMA.md) as their SHA-256 only. All calls run on
// the event loop thread.
#pragma once

#include "db/Database.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace verity::resume {

// What a resumed client may assume about the server; it changes only when that changes (PROTOCOL-EXT.md).
inline constexpr const char* kCompatibilityId = "verity-0.0.28-r1";
inline constexpr int kExtensionVersion = 1;
// How long after `resume-result ok` the connection's LOGIN may use the grant.
inline constexpr int kGrantSeconds = 10;

// The server's table of resume tokens, made at start-up (Service::start). It is session state: verity-dbtool export
// leaves it out, and import makes it with this schema for a dump that has its rows (CONFIG.md, Moving data).
inline constexpr const char* kTokensTable = "endl_resume_tokens";
inline constexpr const char* kTokensSchema =
    "CREATE TABLE IF NOT EXISTS endl_resume_tokens (token_hash VARCHAR(64) NOT NULL PRIMARY KEY, "
    "ident_account INT NOT NULL, ident_character INT NOT NULL, issued BIGINT NOT NULL, expires BIGINT)";

struct Settings {
    bool enabled = true;    // [network] resume
    int windowSeconds = 30; // [network] resume_window_s
};

// A pub file as the original's WELCOME REQUEST reply describes it: its two rid words and its record count.
struct PubIds {
    int rid0 = 0;
    int rid1 = 0;
    int records = 0;
    bool operator==(const PubIds&) const = default;
};

struct Content {
    PubIds item;
    PubIds npc;
    PubIds spell;
    PubIds cls;
};

// A map as the same reply describes it.
struct MapIds {
    int checksumHigh = 0;
    int checksumLow = 0;
    int size = 0;
    bool operator==(const MapIds&) const = default;
};

// The content the server has loaded (the game's pub tables and maps).
class ContentSource {
public:
    ContentSource() = default;
    ContentSource(const ContentSource&) = delete;
    ContentSource& operator=(const ContentSource&) = delete;
    ContentSource(ContentSource&&) = delete;
    ContentSource& operator=(ContentSource&&) = delete;
    virtual ~ContentSource() = default;
    virtual Content pubs() const = 0;
    virtual std::optional<MapIds> map(int id) const = 0; // nullopt: no such map
};

struct Message;

// A token held for its window, for the activity log's end of it (main.cpp): its hash (for stillHeld) and how many
// seconds of its window are left.
struct Held {
    std::string hash;
    std::int64_t seconds = 0;
};

// A token the last process left held (a drop, a planned restart or a crash), as start() found it, and whose it is.
struct HeldAtStart {
    Held held;
    std::string account;
    std::string character;
};

class Service {
public:
    using Key = const void*;                     // one connection
    using Clock = std::function<std::int64_t()>; // seconds since the epoch
    using Log = std::function<void(const std::string&)>;

    Service(Settings config, std::unique_ptr<db::Connection> database, const ContentSource& content, Clock now,
            Log log);

    // Creates endl_resume_tokens when it is missing; gives every token a crash left live its window from now;
    // deletes expired tokens (every token when resume is off). Throws db::Error.
    void start();

    // A text frame from a connection; returns the frames to send back, in order.
    std::vector<std::string> onText(Key connection, const std::string& line);
    // The next LOGIN on this connection, whose password did not match: true when a resume on this connection granted
    // that exact account within the last kGrantSeconds. The grant is used up by this call, whatever it answers, so
    // any other empty-password login fails as the original's does.
    bool takeGrant(Key connection, int accountIdent);
    // The connection entered the game (WELCOME MSG answered): the token frame to send, when it asked for one.
    std::optional<std::string> enteredGame(Key connection, int accountIdent, int characterId);
    // The connection ended, for any reason: its live token gets its window; its grant ends. The token held for the
    // window, when there is one: a drop in game (not a logout), or a resume that was accepted and ended before its
    // connection entered the game (the token keeps the window it had, and another resume may still use it).
    std::optional<Held> ended(Key connection);
    // The tokens held when start() ran, which the last process left for the window. Throws db::Error.
    std::vector<HeldAtStart> heldAtStart();
    // The token ended() held was never resumed: it is still stored and no connection has claimed it. Throws
    // db::Error.
    bool stillHeld(const std::string& tokenHash);
    // The account's password changed: its tokens end.
    void passwordChanged(int accountIdent);
    // The server began to shut down (restart, stop or shutdown): every resume from now on is refused with
    // reason=shutting_down before its token is looked at, so the token stays good for the next process.
    void shuttingDown() { shuttingDown_ = true; }

    const Settings& settings() const { return settings_; }

private:
    struct Session {
        bool hello = false;
        std::string claimed; // the hash of the token this connection is resuming with
        int grantAccount = -1;
        std::int64_t grantAt = 0;
        bool grantUsed = false;
        std::string live; // the hash of the token issued to this connection in the game
        int liveAccount = -1;
    };

    std::string resume(Session& session, Key connection, const Message& m);
    bool claimedElsewhere(Key connection, const std::string& hash) const;

    Settings settings_;
    std::unique_ptr<db::Connection> db_;
    const ContentSource& content_;
    Clock now_;
    Log log_;
    std::map<Key, Session> sessions_;
    bool shuttingDown_ = false;
};

// The parts of an extension line: the verb, then each key=value (PROTOCOL-EXT.md "Framing"). nullopt: malformed.
struct Message {
    std::string verb;
    std::map<std::string, std::string> fields;
};
std::optional<Message> ParseMessage(const std::string& line);

// SHA-256 of a token, as lower-case hex (what the table stores).
std::string HashToken(const std::string& token);

} // namespace verity::resume
