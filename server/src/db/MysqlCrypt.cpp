#include "db/MysqlCrypt.h"

#include <array>
#include <cstdint>

namespace verity::db {

namespace {

// hash_password: the low 31 bits of two running sums over the key, skipping spaces and tabs. The C code used `ulong`
// (32 or 64 bits); only + ^ * << feed the low 31 bits, so the width does not change the result.
void hashPassword(std::string_view key, std::uint32_t& seed1, std::uint32_t& seed2)
{
    std::uint32_t nr = 1345345333U;
    std::uint32_t add = 7U;
    std::uint32_t nr2 = 0x12345671U;
    for (const char c : key) {
        if (c == ' ' || c == '\t') {
            continue;
        }
        const auto tmp = static_cast<std::uint32_t>(static_cast<unsigned char>(c));
        nr ^= (((nr & 63U) + add) * tmp) + (nr << 8U);
        nr2 += (nr2 << 8U) ^ nr;
        add += tmp;
    }
    seed1 = nr & 0x7FFFFFFFU;
    seed2 = nr2 & 0x7FFFFFFFU;
}

// randominit / my_rnd.
class MysqlRandom {
public:
    MysqlRandom(std::uint32_t s1, std::uint32_t s2) : seed1_(s1 % kMax), seed2_(s2 % kMax) {}

    double next()
    {
        seed1_ = static_cast<std::uint32_t>((std::uint64_t{seed1_} * 3U + seed2_) % kMax);
        seed2_ = static_cast<std::uint32_t>((std::uint64_t{seed1_} + seed2_ + 33U) % kMax);
        return static_cast<double>(seed1_) / static_cast<double>(kMax);
    }

private:
    static constexpr std::uint32_t kMax = 0x3FFFFFFFU;
    std::uint32_t seed1_;
    std::uint32_t seed2_;
};

// SQL_CRYPT: a byte permutation shuffled by the generator, then a running xor.
class SqlCrypt {
public:
    explicit SqlCrypt(std::string_view key) : rand_(seeds(key))
    {
        for (unsigned i = 0; i <= 255U; ++i) {
            decode_[i] = static_cast<unsigned char>(i);
        }
        for (unsigned i = 0; i <= 255U; ++i) {
            const auto idx = static_cast<unsigned>(rand_.next() * 255.0);
            const unsigned char a = decode_[idx];
            decode_[idx] = decode_[i];
            decode_[i] = a;
        }
        for (unsigned i = 0; i <= 255U; ++i) {
            encode_[decode_[i]] = static_cast<unsigned char>(i);
        }
    }

    std::string encode(std::string_view in)
    {
        std::string out(in);
        unsigned shift = 0;
        for (char& c : out) {
            shift ^= static_cast<unsigned>(rand_.next() * 255.0);
            const auto idx = static_cast<unsigned char>(c);
            c = static_cast<char>(static_cast<unsigned char>(encode_[idx] ^ shift));
            shift ^= idx;
        }
        return out;
    }

    std::string decode(std::string_view in)
    {
        std::string out(in);
        unsigned shift = 0;
        for (char& c : out) {
            shift ^= static_cast<unsigned>(rand_.next() * 255.0);
            const auto idx = static_cast<unsigned char>(static_cast<unsigned char>(c) ^ shift);
            c = static_cast<char>(decode_[idx]);
            shift ^= static_cast<unsigned char>(c);
        }
        return out;
    }

private:
    static MysqlRandom seeds(std::string_view key)
    {
        std::uint32_t s1 = 0;
        std::uint32_t s2 = 0;
        hashPassword(key, s1, s2);
        return {s1, s2};
    }

    MysqlRandom rand_;
    std::array<unsigned char, 256> decode_{};
    std::array<unsigned char, 256> encode_{};
};

} // namespace

std::string MysqlEncode(std::string_view plain, std::string_view key)
{
    return SqlCrypt(key).encode(plain);
}

std::string MysqlDecode(std::string_view crypt, std::string_view key)
{
    return SqlCrypt(key).decode(crypt);
}

} // namespace verity::db
