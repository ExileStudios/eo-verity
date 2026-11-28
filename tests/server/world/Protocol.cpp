#include "world/Protocol.h"

#include <cstdio>
#include <vector>

namespace verity::test::eo {

std::string EncodeNumber(unsigned long value, int width)
{
    std::string out;
    for (int i = 0; i < width; ++i) {
        if (value > 0 || out.empty()) {
            out += static_cast<char>(value % 253 + 1);
            value /= 253;
        } else {
            out += static_cast<char>(kEmpty);
        }
    }
    return out;
}

unsigned long DecodeNumber(const std::string& bytes)
{
    unsigned long result = 0;
    unsigned long scale = 1;
    for (std::size_t i = 0; i < bytes.size() && i < 4; ++i) {
        const auto b = static_cast<unsigned char>(bytes[i]);
        if (b == kEmpty || b == 0) {
            break;
        }
        result += (b - 1UL) * scale;
        scale *= 253;
    }
    return result;
}

namespace {

// The bytes divisible by the multiple are held back and put out reversed before the next one that is not.
std::string reverseRuns(int multiple, const std::string& data)
{
    std::string out;
    std::string pending;
    for (char c : data) {
        if (static_cast<unsigned char>(c) % multiple == 0) {
            pending += c;
        } else {
            out.append(pending.rbegin(), pending.rend());
            pending.clear();
            out += c;
        }
    }
    out.append(pending.rbegin(), pending.rend());
    return out;
}

} // namespace

std::string Interleave(int multiple, const std::string& data)
{
    const std::string woven = reverseRuns(multiple, data);
    std::string out;
    std::size_t lo = 0;
    std::size_t hi = woven.size();
    while (lo < hi) {
        out += woven[lo++];
        if (lo < hi) {
            out += woven[--hi];
        }
    }
    return out;
}

std::string Deinterleave(int multiple, const std::string& data)
{
    std::string woven;
    for (std::size_t i = 0; i < data.size(); i += 2) {
        woven += data[i];
    }
    std::string odd;
    for (std::size_t i = 1; i < data.size(); i += 2) {
        odd += data[i];
    }
    woven.append(odd.rbegin(), odd.rend());
    return reverseRuns(multiple, woven);
}

std::string Flip(const std::string& data)
{
    std::string out = data;
    for (char& c : out) {
        const auto b = static_cast<unsigned char>(c);
        if (b != 128) {
            c = static_cast<char>((b + 128) % 256);
        }
    }
    return out;
}

std::string InitPacket(int major, int minor, int patch, const std::string& hdid, unsigned long challenge)
{
    std::string payload = "\xFF\xFF";
    payload += EncodeNumber(challenge, 3);
    payload += EncodeNumber(static_cast<unsigned long>(major), 1);
    payload += EncodeNumber(static_cast<unsigned long>(minor), 1);
    payload += EncodeNumber(static_cast<unsigned long>(patch), 1);
    payload += static_cast<char>(113);
    payload += static_cast<char>(hdid.size() + 1);
    payload += hdid;
    return EncodeNumber(payload.size(), 2) + payload;
}

std::string Fields(std::initializer_list<std::string> values)
{
    std::string out;
    for (const std::string& v : values) {
        out += v;
        out += static_cast<char>(kBreak);
    }
    return out;
}

std::string Hex(const std::string& bytes)
{
    std::string out;
    char two[3];
    for (char c : bytes) {
        std::snprintf(two, sizeof two, "%02x", static_cast<unsigned char>(c));
        out += two;
    }
    return out;
}

} // namespace verity::test::eo
