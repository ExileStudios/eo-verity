#include "security/ImportedPassword.h"

#include "security/Password.h"
#include "verity/tools/Text.h"

extern "C" {
#include "crypt_blowfish.h"
}

#include <sodium.h>

#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <sstream>

namespace verity::security {

std::string Sha256Hex(const std::string& bytes)
{
    static const char* const hex = "0123456789abcdef";
    std::array<unsigned char, crypto_hash_sha256_BYTES> digest{};
    crypto_hash_sha256(digest.data(), reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size());
    std::string out;
    out.reserve(digest.size() * 2);
    for (const unsigned char b : digest) {
        out += hex[b >> 4U];
        out += hex[b & 0x0FU];
    }
    return out;
}

bool IsSha256Hex(const std::string& value)
{
    if (value.size() != 64) {
        return false;
    }
    for (const char c : value) {
        if (std::isxdigit(static_cast<unsigned char>(c)) == 0) {
            return false;
        }
    }
    return true;
}

std::string WrapEoservSha256(const std::string& sha256Hex, const PasswordPolicy& policy)
{
    return Hash(tools::Lower(sha256Hex), policy);
}

std::string EoservSha256Placeholder(const PasswordPolicy& policy)
{
    // libsodium's PHC string: one lane always, then 16 bytes of salt and 32 of hash in unpadded base64 (22 and 43)
    return "$argon2id$v=19$m=" + std::to_string(policy.memoryKib) + ",t=" + std::to_string(policy.iterations) +
           ",p=1$" + std::string(22, 'A') + "$" + std::string(43, 'A');
}

bool IsBcrypt(const std::string& value)
{
    // $2?$NN$ and 53 characters of bcrypt's base64 (22 of salt, 31 of hash): 60 in all.
    if (value.size() != 60 || value.compare(0, 2, "$2") != 0 || value[3] != '$' || value[6] != '$') {
        return false;
    }
    if (value[2] != 'a' && value[2] != 'b' && value[2] != 'y') {
        return false;
    }
    if (std::isdigit(static_cast<unsigned char>(value[4])) == 0 ||
        std::isdigit(static_cast<unsigned char>(value[5])) == 0) {
        return false;
    }
    const int cost = ((value[4] - '0') * 10) + (value[5] - '0');
    if (cost < 4 || cost > 31) {
        return false;
    }
    for (std::size_t i = 7; i < value.size(); ++i) {
        const char c = value[i];
        if (std::isalnum(static_cast<unsigned char>(c)) == 0 && c != '.' && c != '/') {
            return false;
        }
    }
    return true;
}

bool BcryptCarries(const std::string& salt, const std::string& name)
{
    return salt.size() + name.size() < kBcryptInputBytes;
}

bool VerifyBcrypt(const std::string& stored, const std::string& input)
{
    if (!IsBcrypt(stored)) {
        return false;
    }
    // libbcrypt's bcrypt_checkpw: crypt_blowfish over the input as a C string, compared with the stored value. The
    // input is read up to its first NUL, as the source server read it.
    std::array<char, 64> out{};
    if (_crypt_blowfish_rn(input.c_str(), stored.c_str(), out.data(), static_cast<int>(out.size())) == nullptr) {
        return false;
    }
    const std::string made(out.data(), ::strnlen(out.data(), out.size()));
    const bool same = ConstantTimeEquals(made, stored);
    sodium_memzero(out.data(), out.size());
    return same;
}

bool IsArgon2idPhc(const std::string& value)
{
    // $argon2id$v=19$m=M,t=T,p=P$salt$hash: libsodium reads version 19 only, and checks the parameters itself.
    static const std::string prefix = "$argon2id$v=19$m=";
    if (value.compare(0, prefix.size(), prefix) != 0) {
        return false;
    }
    std::size_t dollars = 0;
    for (const char c : value) {
        dollars += c == '$' ? 1U : 0U;
    }
    return dollars == 5 && value.back() != '$';
}

std::string CarriedCostTooHigh(const std::string& value)
{
    if (IsBcrypt(value)) {
        const int cost = ((value[4] - '0') * 10) + (value[5] - '0');
        return cost > kMaxCarriedBcryptCost ? "its bcrypt cost is " + std::to_string(cost) + ", past the " +
                                                  std::to_string(kMaxCarriedBcryptCost) + " a login may spend"
                                            : std::string();
    }
    if (!IsArgon2idPhc(value)) {
        return "";
    }
    // $argon2id$v=19$m=M,t=T,p=P$...: the parameters between the third and the fourth '$'
    const std::size_t start = value.find('$', 10) + 1;
    const std::string parameters = value.substr(start, value.find('$', start) - start);
    std::uint64_t memoryKib = 0;
    std::uint64_t iterations = 0;
    std::istringstream in(parameters);
    std::string part;
    while (std::getline(in, part, ',')) {
        const std::size_t equals = part.find('=');
        const std::string digits = equals == std::string::npos ? std::string() : part.substr(equals + 1);
        if (digits.empty() || digits.size() > 12 || digits.find_first_not_of("0123456789") != std::string::npos) {
            return "its Argon2id parameters (" + parameters + ") cannot be read";
        }
        const std::uint64_t n = std::stoull(digits);
        if (part.compare(0, equals, "m") == 0) {
            memoryKib = n;
        } else if (part.compare(0, equals, "t") == 0) {
            iterations = n;
        }
    }
    if (memoryKib > kMaxCarriedArgon2MemoryKib) {
        return "its Argon2id memory is " + std::to_string(memoryKib) + " KiB, past the " +
               std::to_string(kMaxCarriedArgon2MemoryKib) + " a login may spend";
    }
    if (iterations > kMaxCarriedArgon2Iterations) {
        return "its Argon2id passes are " + std::to_string(iterations) + ", past the " +
               std::to_string(kMaxCarriedArgon2Iterations) + " a login may spend";
    }
    return "";
}

bool VerifyImported(const std::string& scheme, const std::string& salt, const std::string& stored,
                    const std::string& account, const std::string& typed)
{
    if (scheme == kSchemeEoservSha256) {
        // EOSERV World::LoginCheck: sha256(PasswordSalt + username + password), the username in lower case.
        return Verify(stored, Sha256Hex(salt + tools::Lower(account) + typed));
    }
    if (scheme == kSchemeEtheosBcrypt) {
        // etheos LoginManager::CheckLoginAsync: bcrypt over Hasher::SaltPassword(PasswordSalt, username, password),
        // the username in lower case as the login handler passes it.
        return VerifyBcrypt(stored, salt + tools::Lower(account) + typed);
    }
    if (scheme == kSchemeReoservArgon2id) {
        // REOSERV validate_password: Argon2id over username + password, the username as REOSERV stored it (`salt`),
        // the password as eolib decoded the client's bytes (Windows-1252) into a Rust string, so UTF-8.
        return IsArgon2idPhc(stored) && Verify(stored, salt + tools::Cp1252ToUtf8(typed));
    }
    return false;
}

} // namespace verity::security
