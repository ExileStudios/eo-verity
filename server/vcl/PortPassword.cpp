// A-PWHASH: what the units call for passwords (verity_port.h). With [security] password_hash = legacy every function
// is the identity of the original code: the same SQL text, the same comparison.
#include <compat/AnsiString.h>

#include "security/Password.h"
#include "verity_port.h"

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

bool PasswordMatches(const AnsiString& typed, const AnsiString& legacyDecoded, const AnsiString& storedHash,
                     AnsiString& upgradedHash)
{
    upgradedHash = AnsiString();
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
    // Not yet hashed: the legacy value, which must not be empty (an account made under argon2id has none).
    if (legacyDecoded.Length() == 0 || !security::ConstantTimeEquals(bytes(typed), bytes(legacyDecoded))) {
        return false;
    }
    if (policy.upgradeOnLogin) {
        upgradedHash = AnsiString(security::Hash(bytes(typed), policy).c_str());
    }
    return true;
}

} // namespace verity::port
