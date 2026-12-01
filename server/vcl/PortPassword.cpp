// A-PWHASH and A-IMPORTPW: what the units call for passwords (verity_port.h). With [security] password_hash = legacy
// every function is the identity of the original code: the same SQL text, the same comparison.
#include <compat/AnsiString.h>

#include <map>
#include <mutex>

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
    return AnsiString(("'" + security::Hash(bytes(password), security::Policy()) + "',").c_str());
}

AnsiString PasswordHashAssignment(const AnsiString& password)
{
    if (!hashing()) {
        return AnsiString();
    }
    return AnsiString((", password_hash = '" + security::Hash(bytes(password), security::Policy()) + "'").c_str());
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

} // namespace

bool PasswordMatches(const AnsiString& typed, const AnsiString& legacyDecoded, const AnsiString& storedHash,
                     AnsiString& upgradedHash)
{
    upgradedHash = AnsiString();
    const Pending carried = takePending(); // A-IMPORTPW: set only under argon2id, for an account with no hash
    if (!hashing()) {
        return typed == legacyDecoded; // the original's comparison
    }
    const security::PasswordPolicy& policy = security::Policy();
    const std::string stored = bytes(storedHash);
    if (!stored.empty()) {
        if (!security::Verify(stored, bytes(typed))) {
            return false;
        }
        if (policy.upgradeOnLogin && security::NeedsRehash(stored, policy)) {
            upgradedHash = AnsiString(security::Hash(bytes(typed), policy).c_str());
        }
        return true;
    }
    if (carried.matched) {
        upgradedHash = AnsiString(carried.hash.c_str());
        return true;
    }
    // Not yet hashed: the legacy value, which must not be empty (an account made under argon2id has none).
    if (legacyDecoded.Length() == 0 || !security::ConstantTimeEquals(bytes(typed), bytes(legacyDecoded))) {
        return false;
    }
    if (policy.upgradeOnLogin) {
        upgradedHash = AnsiString(security::Hash(bytes(typed), policy).c_str());
    }
    return true;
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
    ImportedPassword carried;
    {
        const std::lock_guard<std::mutex> lock(importedMutex);
        const auto it = imported().find(ident);
        if (it == imported().end()) {
            return;
        }
        carried = it->second;
    }
    // The LOGIN packet as the client sent it: the account, a break, the password (PacketReader_GetBreakString), as
    // the player typed it: before Db_SanitizeString, which lower-cases it and drops characters the source kept.
    const std::string data = bytes(packet);
    const std::size_t accountEnd = data.find('\xFF');
    if (accountEnd == std::string::npos) {
        return;
    }
    const std::size_t passwordEnd = data.find('\xFF', accountEnd + 1);
    const std::string typed = data.substr(
        accountEnd + 1, passwordEnd == std::string::npos ? std::string::npos : passwordEnd - accountEnd - 1);
    if (!security::VerifyImported(carried.scheme, carried.salt, carried.stored, carried.account, typed)) {
        return;
    }
    Pending matched;
    matched.matched = true;
    const std::string rule = bytes(sanitized);
    // A password made only of characters the original drops would get an empty hash, which takes any such password:
    // none is written, and the carried one stays (EOSERV_IMPORT.md 2.4).
    if (!rule.empty()) {
        matched.hash = security::Hash(rule, security::Policy());
    }
    // The carried value stays until the account has its hash: the login may still be refused after the password
    // (banned, online already, a second connection), and then no hash is written. A login that finds the hash drops
    // it (above).
    const std::lock_guard<std::mutex> lock(importedMutex);
    pending() = std::move(matched);
}

} // namespace verity::port
