#include "resume/Resume.h"

#include <sodium.h>

#include <array>
#include <charconv>
#include <exception>
#include <stdexcept>
#include <utility>

namespace verity::resume {

namespace {

constexpr std::size_t kTokenBytes = 32;

bool tableThere(db::Connection& c)
{
    try {
        c.query(std::string("SELECT 1 FROM ") + kTokensTable + " LIMIT 1");
        return true;
    } catch (const db::Error&) {
        return false;
    }
}

bool valueChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
           c == ',' || c == ':' || c == '-';
}

std::optional<int> toInt(const std::string& text)
{
    int value = 0;
    const char* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc() || ptr != end || text.empty()) {
        return std::nullopt;
    }
    return value;
}

// "a,b,c" with exactly `count` integers
std::optional<std::vector<int>> toInts(const std::string& text, std::size_t count)
{
    std::vector<int> values;
    std::size_t from = 0;
    for (;;) {
        const std::size_t comma = text.find(',', from);
        const auto value = toInt(text.substr(from, comma == std::string::npos ? std::string::npos : comma - from));
        if (!value) {
            return std::nullopt;
        }
        values.push_back(*value);
        if (comma == std::string::npos) {
            break;
        }
        from = comma + 1;
    }
    if (values.size() != count) {
        return std::nullopt;
    }
    return values;
}

std::optional<PubIds> pubField(const Message& m, const char* key)
{
    const auto it = m.fields.find(key);
    if (it == m.fields.end()) {
        return std::nullopt;
    }
    const auto v = toInts(it->second, 3);
    if (!v) {
        return std::nullopt;
    }
    return PubIds{(*v)[0], (*v)[1], (*v)[2]};
}

std::string refused(const char* reason)
{
    return std::string("resume-result refused reason=") + reason;
}

void ensureSodium()
{
    if (sodium_init() < 0) {
        throw std::runtime_error("libsodium could not initialise");
    }
}

std::string newToken()
{
    ensureSodium();
    std::array<unsigned char, kTokenBytes> bytes{};
    randombytes_buf(bytes.data(), bytes.size());
    std::string text(sodium_base64_ENCODED_LEN(kTokenBytes, sodium_base64_VARIANT_URLSAFE_NO_PADDING), '\0');
    sodium_bin2base64(text.data(), text.size(), bytes.data(), bytes.size(), sodium_base64_VARIANT_URLSAFE_NO_PADDING);
    text.resize(text.find('\0'));
    sodium_memzero(bytes.data(), bytes.size());
    return text;
}

std::string quoted(const std::string& hexHash)
{
    return "'" + hexHash + "'"; // lower-case hex only: safe in a literal
}

} // namespace

std::optional<Message> ParseMessage(const std::string& line)
{
    Message m;
    std::size_t from = 0;
    bool first = true;
    while (from <= line.size()) {
        const std::size_t space = line.find(' ', from);
        const std::string part = line.substr(from, space == std::string::npos ? std::string::npos : space - from);
        if (part.empty()) {
            return std::nullopt; // a leading, trailing or double space
        }
        if (first) {
            for (const char c : part) {
                if (!((c >= 'a' && c <= 'z') || c == '-')) {
                    return std::nullopt;
                }
            }
            m.verb = part;
            first = false;
        } else {
            const std::size_t eq = part.find('=');
            if (eq == std::string::npos || eq == 0) {
                return std::nullopt;
            }
            const std::string key = part.substr(0, eq);
            const std::string value = part.substr(eq + 1);
            for (const char c : key) {
                if (!((c >= 'a' && c <= 'z') || c == '_')) {
                    return std::nullopt;
                }
            }
            for (const char c : value) {
                if (!valueChar(c)) {
                    return std::nullopt;
                }
            }
            m.fields[key] = value;
        }
        if (space == std::string::npos) {
            break;
        }
        from = space + 1;
    }
    return m;
}

std::string HashToken(const std::string& token)
{
    ensureSodium();
    std::array<unsigned char, crypto_hash_sha256_BYTES> digest{};
    crypto_hash_sha256(digest.data(), reinterpret_cast<const unsigned char*>(token.data()), token.size());
    std::string hex(digest.size() * 2 + 1, '\0');
    sodium_bin2hex(hex.data(), hex.size(), digest.data(), digest.size());
    hex.pop_back();
    return hex;
}

Service::Service(Settings config, std::unique_ptr<db::Connection> database, const ContentSource& content, Clock now,
                 Log log)
    : settings_(config), db_(std::move(database)), content_(content), now_(std::move(now)), log_(std::move(log))
{
}

void Service::start()
{
    if (!db_->isOpen()) {
        db_->open();
    }
    // A database made by verity-dbtool setup --mysql has the table, and its user lacks the CREATE right, which MariaDB
    // checks before it sees that the table is there (EOSERV_IMPORT.md 9.1): the table is made only when it is missing.
    if (!tableThere(*db_)) {
        db_->exec(kTokensSchema);
    }
    const std::int64_t now = now_();
    if (!settings_.enabled) {
        db_->exec("DELETE FROM endl_resume_tokens");
        return;
    }
    // live when the server stopped without ending them (a crash): the window starts now
    db_->exec("UPDATE endl_resume_tokens SET expires = " + std::to_string(now + settings_.windowSeconds) +
              " WHERE expires IS NULL");
    db_->exec("DELETE FROM endl_resume_tokens WHERE expires < " + std::to_string(now));
}

std::vector<std::string> Service::onText(Key connection, const std::string& line)
{
    Session& session = sessions_[connection];
    const auto message = ParseMessage(line);
    if (!message) {
        return {"error reason=bad_message"};
    }
    try {
        if (message->verb == "hello") {
            session.hello = true;
            return {"hello ext=" + std::to_string(kExtensionVersion) + " compat=" + kCompatibilityId + " resume=" +
                    (settings_.enabled ? "on" : "off") + " window=" + std::to_string(settings_.windowSeconds)};
        }
        if (message->verb == "resume") {
            return {resume(session, connection, *message)};
        }
        if (message->verb == "logout") {
            if (!session.live.empty()) {
                db_->exec("DELETE FROM endl_resume_tokens WHERE token_hash = " + quoted(session.live));
                session.live.clear();
                session.liveAccount = -1;
            }
            return {};
        }
    } catch (const std::exception& e) {
        log_(std::string("resume: ") + e.what());
        return {refused("unavailable")};
    }
    return {"error reason=bad_message"};
}

std::string Service::resume(Session& session, Key connection, const Message& m)
{
    if (!settings_.enabled) {
        return refused("disabled");
    }
    if (shuttingDown_) {
        return refused("shutting_down");
    }
    const auto token = m.fields.find("token");
    const auto compat = m.fields.find("compat");
    const auto item = pubField(m, "item");
    const auto npc = pubField(m, "npc");
    const auto spell = pubField(m, "spell");
    const auto cls = pubField(m, "class");
    const auto mapText = m.fields.find("map");
    std::optional<std::vector<int>> map;
    if (mapText != m.fields.end()) {
        map = toInts(mapText->second, 4);
    }
    if (token == m.fields.end() || compat == m.fields.end() || !item || !npc || !spell || !cls || !map ||
        token->second.empty() || !session.claimed.empty() || session.grantAccount >= 0) {
        return refused("bad_message");
    }
    const std::string hash = HashToken(token->second);
    const auto rows = db_->query("SELECT ident_account, ident_character, expires FROM endl_resume_tokens WHERE "
                                 "token_hash = " +
                                 quoted(hash));
    if (rows->rows.empty()) {
        return refused("invalid");
    }
    const auto& accountCell = rows->rows[0][0];
    const auto& characterCell = rows->rows[0][1];
    if (!accountCell || !characterCell) {
        return refused("invalid");
    }
    const int account = toInt(*accountCell).value_or(-1);
    const int character = toInt(*characterCell).value_or(-1);
    if (const auto& expires = rows->rows[0][2]; expires) {
        long long until = 0;
        const auto [ptr, ec] = std::from_chars(expires->data(), expires->data() + expires->size(), until);
        static_cast<void>(ptr);
        if (ec != std::errc() || until < now_()) {
            db_->exec("DELETE FROM endl_resume_tokens WHERE token_hash = " + quoted(hash));
            return refused("expired");
        }
    }
    if (compat->second != kCompatibilityId) {
        return refused("compat");
    }
    const Content server = content_.pubs();
    if (*item != server.item || *npc != server.npc || *spell != server.spell || *cls != server.cls) {
        return refused("content_changed");
    }
    // the map the character is saved on, as this server has it
    const auto saved = db_->query("SELECT nav_map FROM endl_characters WHERE ident = " + std::to_string(character) +
                                  " AND ident_account = " + std::to_string(account));
    if (saved->rows.empty()) {
        return refused("invalid");
    }
    const auto& savedMap = saved->rows[0][0];
    if (!savedMap) {
        return refused("invalid");
    }
    const int mapId = toInt(*savedMap).value_or(-1);
    const auto serverMap = content_.map(mapId);
    if (!serverMap || (*map)[0] != mapId || MapIds{(*map)[1], (*map)[2], (*map)[3]} != *serverMap) {
        return refused("content_changed");
    }
    if (claimedElsewhere(connection, hash)) {
        return refused("in_use");
    }
    const auto name = db_->query("SELECT account FROM endl_accounts WHERE ident = " + std::to_string(account));
    if (name->rows.empty()) {
        return refused("invalid");
    }
    const auto& accountName = name->rows[0][0];
    if (!accountName) {
        return refused("invalid");
    }
    session.claimed = hash;
    session.grantAccount = account;
    session.grantAt = now_();
    session.grantUsed = false;
    return "resume-result ok account=" + *accountName + " character=" + std::to_string(character);
}

bool Service::claimedElsewhere(Key connection, const std::string& hash) const
{
    for (const auto& [key, s] : sessions_) {
        if (key != connection && s.claimed == hash) {
            return true;
        }
    }
    return false;
}

bool Service::takeGrant(Key connection, int accountIdent)
{
    const auto it = sessions_.find(connection);
    if (it == sessions_.end() || it->second.grantAccount < 0 || it->second.grantUsed) {
        return false;
    }
    Session& s = it->second;
    s.grantUsed = true; // one LOGIN only, right or wrong
    return s.grantAccount == accountIdent && now_() - s.grantAt <= kGrantSeconds;
}

std::optional<std::string> Service::enteredGame(Key connection, int accountIdent, int characterId)
{
    const auto it = sessions_.find(connection);
    if (it == sessions_.end()) {
        return std::nullopt; // never said hello: the original protocol only
    }
    Session& session = it->second;
    try {
        if (!session.claimed.empty()) {
            // replaced now that the resume has completed
            db_->exec("DELETE FROM endl_resume_tokens WHERE token_hash = " + quoted(session.claimed));
            session.claimed.clear();
        }
        session.grantAccount = -1;
        if (!session.hello || !settings_.enabled) {
            return std::nullopt;
        }
        const std::string token = newToken();
        const std::string hash = HashToken(token);
        db_->exec("INSERT INTO endl_resume_tokens (token_hash, ident_account, ident_character, issued, expires) "
                  "VALUES (" +
                  quoted(hash) + ", " + std::to_string(accountIdent) + ", " + std::to_string(characterId) + ", " +
                  std::to_string(now_()) + ", NULL)");
        session.live = hash;
        session.liveAccount = accountIdent;
        return "token value=" + token + " window=" + std::to_string(settings_.windowSeconds);
    } catch (const std::exception& e) {
        log_(std::string("resume: ") + e.what());
        return std::nullopt;
    }
}

std::optional<Held> Service::ended(Key connection)
{
    const auto it = sessions_.find(connection);
    if (it == sessions_.end()) {
        return std::nullopt;
    }
    const std::string live = it->second.live;
    const std::string claimed = it->second.claimed;
    sessions_.erase(it);
    try {
        if (!live.empty()) {
            db_->exec("UPDATE endl_resume_tokens SET expires = " + std::to_string(now_() + settings_.windowSeconds) +
                      " WHERE token_hash = " + quoted(live));
            return Held{live, settings_.windowSeconds};
        }
        if (claimed.empty()) {
            return std::nullopt;
        }
        // Accepted, but the connection ended before it entered the game: the token is not replaced (PROTOCOL-EXT.md,
        // "It is replaced on every resume"), so it stays held, with the window it had, for another resume.
        const auto rows = db_->query("SELECT expires FROM endl_resume_tokens WHERE token_hash = " + quoted(claimed));
        if (rows->rows.empty() || !rows->rows[0][0]) {
            return std::nullopt; // gone, or live on a connection still in the game: that one's end holds it
        }
        std::int64_t until = 0;
        const std::string& text = *rows->rows[0][0];
        const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), until);
        static_cast<void>(ptr);
        if (ec != std::errc() || until < now_()) {
            return std::nullopt;
        }
        return Held{claimed, until - now_()};
    } catch (const std::exception& e) {
        log_(std::string("resume: ") + e.what());
        return std::nullopt;
    }
}

std::vector<HeldAtStart> Service::heldAtStart()
{
    std::vector<HeldAtStart> held;
    if (!settings_.enabled) {
        return held;
    }
    const std::int64_t now = now_();
    const auto rows =
        db_->query("SELECT t.token_hash, t.expires, a.account, c.name FROM endl_resume_tokens t "
                   "LEFT JOIN endl_accounts a ON a.ident = t.ident_account LEFT JOIN endl_characters c ON c.ident = "
                   "t.ident_character WHERE t.expires IS NOT NULL");
    for (const auto& row : rows->rows) {
        if (!row[0] || !row[1]) {
            continue;
        }
        std::int64_t until = 0;
        const auto [ptr, ec] = std::from_chars(row[1]->data(), row[1]->data() + row[1]->size(), until);
        static_cast<void>(ptr);
        if (ec != std::errc() || until < now) {
            continue;
        }
        held.push_back({Held{*row[0], until - now}, row[2].value_or(""), row[3].value_or("")});
    }
    return held;
}

bool Service::stillHeld(const std::string& tokenHash)
{
    for (const auto& [key, s] : sessions_) {
        static_cast<void>(key);
        if (s.claimed == tokenHash) {
            return false;
        }
    }
    return !db_->query("SELECT 1 FROM endl_resume_tokens WHERE token_hash = " + quoted(tokenHash))->rows.empty();
}

void Service::passwordChanged(int accountIdent)
{
    try {
        db_->exec("DELETE FROM endl_resume_tokens WHERE ident_account = " + std::to_string(accountIdent));
    } catch (const std::exception& e) {
        log_(std::string("resume: ") + e.what());
    }
    for (auto& [key, s] : sessions_) {
        static_cast<void>(key);
        if (s.liveAccount == accountIdent) {
            s.live.clear();
            s.liveAccount = -1;
        }
        if (s.grantAccount == accountIdent) {
            s.grantAccount = -1;
            s.claimed.clear();
        }
    }
}

} // namespace verity::resume
