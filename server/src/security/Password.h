// Password storage (ADAPTATIONS.md A-PWHASH, docs/server/CONFIG.md [security]).
//
// legacy (the default): the original's way, unchanged. The units store ENCODE(mirror(password), 'eoeokeyendl') in
//   endl_accounts.password and compare the decoded text. ENCODE is reversible obfuscation, not hashing.
// argon2id: the password is hashed with libsodium's crypto_pwhash (Argon2id, PHC string) into
//   endl_accounts.password_hash, and checked in server code in constant time; endl_accounts.password is left empty.
//   An account that still holds a legacy value is checked the legacy way and, with upgrade_on_login, rewritten.
//
// Nothing here logs a password or a hash.
#pragma once

#include <cstdint>
#include <string>

namespace verity::security {

enum class Scheme { Legacy, Argon2id };

struct PasswordPolicy {
    Scheme scheme = Scheme::Legacy;
    // OWASP's minimum for Argon2id: 19 MiB, 2 passes, 1 lane.
    std::uint64_t memoryKib = 19456;
    std::uint64_t iterations = 2;
    std::uint32_t parallelism = 1;
    bool upgradeOnLogin = true;
};

// The policy the server runs with (set once at start-up, before the game starts).
void SetPolicy(const PasswordPolicy& policy);
const PasswordPolicy& Policy();

// Throws std::runtime_error naming the [security] key when a parameter is out of range.
void ValidatePolicy(const PasswordPolicy& policy);

// A new Argon2id PHC string ("$argon2id$v=19$m=...,t=...,p=1$salt$hash") for `password`. Throws std::runtime_error
// when libsodium cannot (out of memory).
std::string Hash(const std::string& password, const PasswordPolicy& policy);

// True when `password` matches the PHC string `stored` (constant time in the password).
bool Verify(const std::string& stored, const std::string& password);

// How many Argon2id hashes and verifies (Hash, Verify) the calling thread has run. A-PWTHREAD's test reads it on the
// game thread: a database result's callback that did the work itself would count there.
std::uint64_t Argon2idRunsOnThisThread();

// True when the two byte strings are equal; the time taken depends on their lengths only, not on their bytes.
bool ConstantTimeEquals(const std::string& a, const std::string& b);

// True when `stored` was made with other parameters than `policy`'s (a rehash on the next login brings it up).
bool NeedsRehash(const std::string& stored, const PasswordPolicy& policy);

// The original's Account_EncodePassword / Account_DecodePassword (the same mirror both ways): reversed, digits and
// lower case letters mirrored. Used by verity-dbtool migrate-passwords to read legacy values offline.
std::string LegacyMirror(const std::string& value);

} // namespace verity::security
