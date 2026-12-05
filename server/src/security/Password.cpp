#include "security/Password.h"

#include <sodium.h>

#include <array>
#include <mutex>
#include <stdexcept>

namespace verity::security {

namespace {

// Bounds for the operator's parameters: libsodium's own limits, narrowed so a login (hashed on the game loop) stays
// fast enough: at most 1 GiB and 32 passes.
constexpr std::uint64_t kMinMemoryKib = 8192;
constexpr std::uint64_t kMaxMemoryKib = 1048576;
constexpr std::uint64_t kMaxIterations = 32;

PasswordPolicy& current()
{
    static PasswordPolicy policy;
    return policy;
}

// The Argon2id runs this thread has made (Argon2idRunsOnThisThread).
thread_local std::uint64_t argon2idRuns = 0;

void initSodium()
{
    static std::once_flag once;
    std::call_once(once, [] {
        if (sodium_init() < 0) {
            throw std::runtime_error("libsodium could not initialise");
        }
    });
}

} // namespace

void SetPolicy(const PasswordPolicy& policy)
{
    current() = policy;
}

const PasswordPolicy& Policy()
{
    return current();
}

void ValidatePolicy(const PasswordPolicy& p)
{
    if (p.memoryKib < kMinMemoryKib || p.memoryKib > kMaxMemoryKib) {
        throw std::runtime_error("[security] memory_kib must be from " + std::to_string(kMinMemoryKib) + " to " +
                                 std::to_string(kMaxMemoryKib) + ", got " + std::to_string(p.memoryKib));
    }
    if (p.iterations < 1 || p.iterations > kMaxIterations) {
        throw std::runtime_error("[security] iterations must be from 1 to " + std::to_string(kMaxIterations) +
                                 ", got " + std::to_string(p.iterations));
    }
    if (p.parallelism != 1) {
        throw std::runtime_error("[security] parallelism must be 1 (libsodium's Argon2id uses one lane), got " +
                                 std::to_string(p.parallelism));
    }
}

std::string Hash(const std::string& password, const PasswordPolicy& policy)
{
    initSodium();
    ++argon2idRuns;
    std::array<char, crypto_pwhash_STRBYTES> out{};
    if (crypto_pwhash_str_alg(out.data(), password.data(), password.size(), policy.iterations,
                              static_cast<std::size_t>(policy.memoryKib * 1024U), crypto_pwhash_ALG_ARGON2ID13) != 0) {
        throw std::runtime_error("password hashing failed (out of memory)");
    }
    return std::string(out.data());
}

std::uint64_t Argon2idRunsOnThisThread()
{
    return argon2idRuns;
}

bool Verify(const std::string& stored, const std::string& password)
{
    initSodium();
    if (stored.empty() || stored.size() >= crypto_pwhash_STRBYTES) {
        return false;
    }
    ++argon2idRuns;
    return crypto_pwhash_str_verify(stored.c_str(), password.data(), password.size()) == 0;
}

bool ConstantTimeEquals(const std::string& a, const std::string& b)
{
    initSodium();
    return a.size() == b.size() && (a.empty() || sodium_memcmp(a.data(), b.data(), a.size()) == 0);
}

bool NeedsRehash(const std::string& stored, const PasswordPolicy& policy)
{
    initSodium();
    return crypto_pwhash_str_needs_rehash(stored.c_str(), policy.iterations,
                                          static_cast<std::size_t>(policy.memoryKib * 1024U)) != 0;
}

std::string LegacyMirror(const std::string& value)
{
    std::string result;
    result.reserve(value.size());
    for (auto it = value.rbegin(); it != value.rend(); ++it) {
        const auto c = static_cast<unsigned char>(*it);
        if (c >= '0' && c <= '9') {
            result += static_cast<char>('9' - c + '0');
        } else if (c >= 'a' && c <= 'z') {
            result += static_cast<char>('z' - c + 'a');
        } else {
            result += static_cast<char>(c);
        }
    }
    return result;
}

} // namespace verity::security
