// Passwords carried from another server (ADAPTATIONS.md A-IMPORTPW, docs/server/EOSERV_IMPORT.md 2.3): the value
// verity-dbtool import-eoserv keeps in endl_import_passwords, and its check at the player's next login against the
// password as typed. Nothing here logs a password, a hash or a salt.
//
// eoserv-sha256: EOSERV and etheos (password_version 1) store hex(SHA-256(PasswordSalt + lower(username) +
//   password)). A bare SHA-256 is too fast to keep, so the import keeps Argon2id(that hex) instead; the check
//   rebuilds the hex from the typed password and verifies it against the Argon2id string.
// etheos-bcrypt: etheos (password_version 2) stores bcrypt(PasswordSalt + lower(username) + password), a $2a$/$2b$/
//   $2y$ string (trusch/libbcrypt, which is crypt_blowfish). It is slow and salted already, so it is kept as it is
//   and checked with the vendored crypt_blowfish. bcrypt reads only the first 72 bytes of its input, so an account
//   whose salt and name fill them was open to any password at the source: it is not carried (BcryptCarries).
// reoserv-argon2id: REOSERV stores Argon2id(name + password) as a PHC string (RustCrypto's argon2, its defaults), the
//   name as REOSERV keeps it and the password as UTF-8. It is kept as it is; `salt` holds that name, so the check does
//   not depend on how the original's CHAR(16) column stores it.
#pragma once

#include "security/Password.h"

#include <cstdint>
#include <string>

namespace verity::security {

inline constexpr const char* kSchemeEoservSha256 = "eoserv-sha256";
inline constexpr const char* kSchemeEtheosBcrypt = "etheos-bcrypt";
inline constexpr const char* kSchemeReoservArgon2id = "reoserv-argon2id";

// bcrypt uses at most this many bytes of its input.
inline constexpr std::size_t kBcryptInputBytes = 72;

// The lower-case hex SHA-256 of `bytes`.
std::string Sha256Hex(const std::string& bytes);

// True when `value` is what EOSERV stores: 64 lower- or upper-case hex digits.
bool IsSha256Hex(const std::string& value);

// What the import stores for an EOSERV SHA-256 value: Argon2id of its lower-case hex, with `policy`'s parameters.
std::string WrapEoservSha256(const std::string& sha256Hex, const PasswordPolicy& policy);

// A value of WrapEoservSha256's form and length under `policy`, made without its cost: its salt and hash are all zero
// bits. It stands in where the rows are never loaded (the import's --dry-run).
std::string EoservSha256Placeholder(const PasswordPolicy& policy);

// True when `value` is a bcrypt string crypt_blowfish checks as libbcrypt made it: $2a$, $2b$ or $2y$, a cost of 04
// to 31, and 53 characters of salt and hash. ($2x$, the marker of a long-fixed bug's hashes, is not one.)
bool IsBcrypt(const std::string& value);

// True when a bcrypt value over salt + lower(name) + password still depends on the password: salt and name leave room
// for at least one of its bytes within bcrypt's 72.
bool BcryptCarries(const std::string& salt, const std::string& name);

// bcrypt(`input`) under `stored`'s settings equals `stored`, compared in constant time.
bool VerifyBcrypt(const std::string& stored, const std::string& input);

// True when `value` is an Argon2id PHC string libsodium reads ($argon2id$v=19$m=...,t=...,p=...$salt$hash).
bool IsArgon2idPhc(const std::string& value);

// The most work a carried value may ask of the login that checks it, on the server's thread: a bcrypt cost of 16 (65536
// rounds), Argon2id 1 GiB of memory and 10 passes. A value asking more could stall or exhaust the server, so the import
// resets it instead.
inline constexpr int kMaxCarriedBcryptCost = 16;
inline constexpr std::uint64_t kMaxCarriedArgon2MemoryKib = 1048576;
inline constexpr std::uint64_t kMaxCarriedArgon2Iterations = 10;

// Why the carried `value` (IsBcrypt or IsArgon2idPhc) asks more than those of a login, or "" when it does not.
std::string CarriedCostTooHigh(const std::string& value);

// True when `typed` (the password as the player typed it, before the original's sanitising) is the one the source
// server stored. `account` is the account name (EOSERV and etheos hash it in lower case). Unknown schemes are false.
bool VerifyImported(const std::string& scheme, const std::string& salt, const std::string& stored,
                    const std::string& account, const std::string& typed);

} // namespace verity::security
