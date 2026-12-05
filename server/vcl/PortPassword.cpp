// A-PWHASH, A-IMPORTPW and A-PWTHREAD: what the units call for passwords (verity_port.h). With [security]
// password_hash = legacy every function is the identity of the original code: the same SQL text, the same comparison,
// and the database thread does nothing more.
#include <compat/AnsiString.h>
#include <compat/SysUtils.h>

#include <map>
#include <mutex>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "game/Mysqltask.h"
#include "security/ImportedPassword.h"
#include "security/Password.h"
#include "verity_port.h"
#include <DBTables.hpp>

namespace verity::port {

namespace {

using security::Scheme;

std::string bytes(const AnsiString& s)
{
    return s.str();
}

bool hashing()
{
    return security::Policy().scheme == Scheme::Argon2id;
}

// --- A-PWTHREAD: the Argon2id work, done ahead on the database thread. ---
//
// Each piece of work is a pure function of its inputs (a hash of a password, any salt; a verify; a carried
// password's check). PreparePasswordWork, on the database thread, runs the same checks the callback will run
// (PasswordMatches, CheckImportedPassword, PasswordHashValue, PasswordHashAssignment) on the result's row and the
// request's packet, and keeps each piece's result. In the callback each piece takes its kept result when its inputs
// are the same, and runs there only when they are not (an input the database thread did not foresee). So every
// decision is still taken in the callback, on the game thread, as before.

struct Prepared {
    std::vector<std::pair<std::string, std::string>> hashes;          // password, a PHC string of it
    std::vector<std::tuple<std::string, std::string, bool>> verifies; // stored, password, matched
    std::vector<std::tuple<std::string, std::string, bool>> carried;  // the carried row's key, typed, matched
};

std::mutex preparedMutex;
Prepared& prepared()
{
    static Prepared p;
    return p;
}

// The work, run (the database thread: `record` keeps each result) or taken from what it kept (a callback).
class Work {
public:
    explicit Work(Prepared* record) : record_(record) {}

    std::string hash(const std::string& password)
    {
        if (record_ == nullptr) {
            const std::lock_guard<std::mutex> lock(preparedMutex);
            auto& kept = prepared().hashes;
            for (auto it = kept.begin(); it != kept.end(); ++it) {
                if (it->first == password) {
                    std::string made = std::move(it->second);
                    kept.erase(it);
                    return made;
                }
            }
        }
        std::string made = security::Hash(password, security::Policy());
        if (record_ != nullptr) {
            record_->hashes.emplace_back(password, made);
        }
        return made;
    }

    bool verify(const std::string& stored, const std::string& password)
    {
        if (const auto kept = take(prepared().verifies, stored, password)) {
            return *kept;
        }
        const bool matched = security::Verify(stored, password);
        if (record_ != nullptr) {
            record_->verifies.emplace_back(stored, password, matched);
        }
        return matched;
    }

    bool verifyCarried(const ImportedPassword& c, const std::string& typed)
    {
        const std::string key = c.scheme + '\n' + c.salt + '\n' + c.stored + '\n' + c.account;
        if (const auto kept = take(prepared().carried, key, typed)) {
            return *kept;
        }
        const bool matched = security::VerifyImported(c.scheme, c.salt, c.stored, c.account, typed);
        if (record_ != nullptr) {
            record_->carried.emplace_back(key, typed, matched);
        }
        return matched;
    }

private:
    std::optional<bool> take(std::vector<std::tuple<std::string, std::string, bool>>& kept, const std::string& a,
                             const std::string& b) const
    {
        if (record_ != nullptr) {
            return std::nullopt;
        }
        const std::lock_guard<std::mutex> lock(preparedMutex);
        for (auto it = kept.begin(); it != kept.end(); ++it) {
            if (std::get<0>(*it) == a && std::get<1>(*it) == b) {
                const bool matched = std::get<2>(*it);
                kept.erase(it);
                return matched;
            }
        }
        return std::nullopt;
    }

    Prepared* record_;
};

// The original's mySQLdb::Db_SanitizeString (Mysqlcontrols.cpp): the characters it drops, then LowerCase.
std::string sanitized(const std::string& value)
{
    std::string kept;
    for (const char c : value) {
        const bool dropped = c == '\'' || c == '%' || c == '[' || c == '*' || c == ']' || c == '(' || c == ',' ||
                             c == ')' || c == '&' || c == '{' || c == '#' || c == '}' || c == '"' || c == ':' ||
                             c == ';' || c == static_cast<char>(-56) || c == '=' || c == '/' || c == '\\' ||
                             c == static_cast<char>(-1);
        if (!dropped) {
            kept += c;
        }
    }
    return bytes(LowerCase(AnsiString(kept.c_str())));
}

// The packet's break-terminated fields (PacketReader_GetBreakString): the `index`th, "" past the last.
std::string field(const std::string& data, int index)
{
    std::size_t start = 0;
    for (int i = 0; i < index; ++i) {
        const std::size_t end = data.find('\xFF', start);
        if (end == std::string::npos) {
            return {};
        }
        start = end + 1;
    }
    const std::size_t end = data.find('\xFF', start);
    return data.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

} // namespace

bool PasswordHashing()
{
    return hashing();
}

AnsiString PasswordHashColumn()
{
    return hashing() ? AnsiString("password_hash, ") : AnsiString();
}

AnsiString LegacyPasswordText(const AnsiString& mirrored)
{
    return hashing() ? AnsiString() : mirrored;
}

AnsiString PasswordHashValue(const AnsiString& password)
{
    if (!hashing()) {
        return AnsiString();
    }
    // A PHC string holds only [A-Za-z0-9$=,+/.-]: safe inside an SQL literal as it is.
    Work work(nullptr);
    return AnsiString(("'" + work.hash(bytes(password)) + "',").c_str());
}

AnsiString PasswordHashAssignment(const AnsiString& password)
{
    if (!hashing()) {
        return AnsiString();
    }
    Work work(nullptr);
    return AnsiString((", password_hash = '" + work.hash(bytes(password)) + "'").c_str());
}

// A-IMPORTPW: the carried passwords, by account ident, read at start-up; and the login being checked, set by
// CheckImportedPassword and taken by the PasswordMatches call that follows it in the same callback.
namespace {

struct Pending {
    bool matched = false;
    std::string hash; // the Argon2id of the sanitised password ("" when it sanitises to nothing)
};

std::mutex importedMutex;
std::map<int, ImportedPassword>& imported()
{
    static std::map<int, ImportedPassword> passwords;
    return passwords;
}
Pending& pending()
{
    static Pending p;
    return p;
}

Pending takePending()
{
    const std::lock_guard<std::mutex> lock(importedMutex);
    Pending p = pending();
    pending() = Pending{};
    return p;
}

// The carried password of the account `ident` (which has no hash yet), checked against the LOGIN packet: matched, and
// the hash to write, when it is the one the source server stored.
Pending checkCarried(Work& work, int ident, const std::string& packet, const std::string& rule)
{
    ImportedPassword carried;
    {
        const std::lock_guard<std::mutex> lock(importedMutex);
        const auto it = imported().find(ident);
        if (it == imported().end()) {
            return {};
        }
        carried = it->second;
    }
    // The LOGIN packet as the client sent it: the account, a break, the password (PacketReader_GetBreakString), as
    // the player typed it: before Db_SanitizeString, which lower-cases it and drops characters the source kept.
    const std::size_t accountEnd = packet.find('\xFF');
    if (accountEnd == std::string::npos) {
        return {};
    }
    const std::size_t passwordEnd = packet.find('\xFF', accountEnd + 1);
    const std::string typed = packet.substr(
        accountEnd + 1, passwordEnd == std::string::npos ? std::string::npos : passwordEnd - accountEnd - 1);
    if (!work.verifyCarried(carried, typed)) {
        return {};
    }
    Pending matched;
    matched.matched = true;
    // A password made only of characters the original drops would get an empty hash, which takes any such password:
    // none is written, and the carried one stays (EOSERV_IMPORT.md 2.4).
    if (!rule.empty()) {
        matched.hash = work.hash(rule);
    }
    return matched;
}

// PasswordMatches under argon2id, with `carried` from CheckImportedPassword.
bool matches(Work& work, const std::string& typed, const std::string& legacyDecoded, const std::string& stored,
             const Pending& carried, std::string& upgradedHash)
{
    const security::PasswordPolicy& policy = security::Policy();
    if (!stored.empty()) {
        if (!work.verify(stored, typed)) {
            return false;
        }
        if (policy.upgradeOnLogin && security::NeedsRehash(stored, policy)) {
            upgradedHash = work.hash(typed);
        }
        return true;
    }
    if (carried.matched) {
        upgradedHash = carried.hash;
        return true;
    }
    // Not yet hashed: the legacy value, which must not be empty (an account made under argon2id has none).
    if (legacyDecoded.empty() || !security::ConstantTimeEquals(typed, legacyDecoded)) {
        return false;
    }
    if (policy.upgradeOnLogin) {
        upgradedHash = work.hash(typed);
    }
    return true;
}

} // namespace

bool PasswordMatches(const AnsiString& typed, const AnsiString& legacyDecoded, const AnsiString& storedHash,
                     AnsiString& upgradedHash)
{
    upgradedHash = AnsiString();
    const Pending carried = takePending(); // A-IMPORTPW: set only under argon2id, for an account with no hash
    if (!hashing()) {
        return typed == legacyDecoded; // the original's comparison
    }
    Work work(nullptr);
    std::string upgraded;
    const bool matched = matches(work, bytes(typed), bytes(legacyDecoded), bytes(storedHash), carried, upgraded);
    upgradedHash = AnsiString(upgraded.c_str());
    return matched;
}

void SetImportedPasswords(const std::vector<ImportedPassword>& passwords)
{
    const std::lock_guard<std::mutex> lock(importedMutex);
    imported().clear();
    pending() = Pending{};
    for (const auto& p : passwords) {
        imported()[p.ident] = p;
    }
}

std::size_t ImportedPasswordCount()
{
    const std::lock_guard<std::mutex> lock(importedMutex);
    return imported().size();
}

void CheckImportedPassword(Dbtables::TQuery* query, const AnsiString& packet, const AnsiString& sanitized)
{
    takePending(); // never one left from an earlier login
    if (!hashing() || query == nullptr || query->RecordCount < 1) {
        return;
    }
    const int ident = query->FieldByName("ident")->AsInteger;
    if (!bytes(query->FieldByName("password_hash")->AsString).empty()) {
        // its first login is done and wrote the hash: the carried password is never checked again
        const std::lock_guard<std::mutex> lock(importedMutex);
        imported().erase(ident);
        return;
    }
    Work work(nullptr);
    Pending matched = checkCarried(work, ident, bytes(packet), bytes(sanitized));
    if (!matched.matched) {
        return;
    }
    // The carried value stays until the account has its hash: the login may still be refused after the password
    // (banned, online already, a second connection), and then no hash is written. A login that finds the hash drops
    // it (above).
    const std::lock_guard<std::mutex> lock(importedMutex);
    pending() = std::move(matched);
}

void PreparePasswordWork(int queryType, const AnsiString& packet, Dbtables::TQuery* query)
{
    Prepared made;
    if (hashing() && query != nullptr) {
        // What the callback of this query type reads: Packets.cpp MysqlCallback_Dispatch, DbQueryType_Login,
        // DbQueryType_AccountCreate and DbQueryType_AccountChangePassword.
        try {
            Work work(&made);
            const std::string data = bytes(packet);
            if (queryType == DbQueryType_AccountCreate && query->RecordCount == 0) {
                work.hash(sanitized(field(data, 2))); // PasswordHashValue: the name is free
            } else if ((queryType == DbQueryType_Login || queryType == DbQueryType_AccountChangePassword) &&
                       query->RecordCount >= 1) {
                const std::string stored = bytes(query->FieldByName("password_hash")->AsString);
                const std::string legacy = security::LegacyMirror(bytes(query->FieldByName("password")->AsString));
                const std::string typed = sanitized(field(data, 1));
                Pending carried;
                if (queryType == DbQueryType_Login && stored.empty()) {
                    carried = checkCarried(work, query->FieldByName("ident")->AsInteger, data, typed);
                }
                std::string upgraded;
                if (matches(work, typed, legacy, stored, carried, upgraded) &&
                    queryType == DbQueryType_AccountChangePassword) {
                    work.hash(sanitized(field(data, 2))); // PasswordHashAssignment: the new password
                }
            }
        } catch (...) {
            // what was not done here is done in the callback, as before
        }
    }
    const std::lock_guard<std::mutex> lock(preparedMutex);
    prepared() = std::move(made);
}

} // namespace verity::port
