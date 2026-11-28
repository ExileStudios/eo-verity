#include "verity/tools/EoPacket.h"

#include <deque>
#include <vector>

namespace verity::tools {

namespace {

bool IsMultiple(char byte, int multiple)
{
    return static_cast<unsigned char>(byte) % multiple == 0;
}

// The runs of bytes divisible by `multiple` reversed in place, each run ending at the next byte that is not one (both
// coders' first or last step).
std::string ReverseMultipleRuns(int multiple, std::string_view bytes)
{
    std::string out;
    out.reserve(bytes.size());
    std::vector<char> pending;
    auto flush = [&] {
        out.append(pending.rbegin(), pending.rend());
        pending.clear();
    };
    for (const char byte : bytes) {
        if (IsMultiple(byte, multiple)) {
            pending.push_back(byte);
        } else {
            flush();
            out.push_back(byte);
        }
    }
    flush();
    return out;
}

} // namespace

std::string FlipEoBytes(std::string_view bytes)
{
    std::string out(bytes);
    for (char& byte : out) {
        const auto value = static_cast<unsigned char>(byte);
        if (value != 128) {
            byte = static_cast<char>(static_cast<unsigned char>(value + 128U));
        }
    }
    return out;
}

std::string InterleaveEo(int multiple, std::string_view bytes)
{
    if (multiple <= 0) {
        return {};
    }
    std::deque<char> woven;
    for (const char byte : ReverseMultipleRuns(multiple, bytes)) {
        woven.push_back(byte);
    }
    std::string out;
    out.reserve(woven.size());
    while (!woven.empty()) {
        out.push_back(woven.front());
        woven.pop_front();
        if (!woven.empty()) {
            out.push_back(woven.back());
            woven.pop_back();
        }
    }
    return out;
}

std::string DeinterleaveEo(int multiple, std::string_view bytes)
{
    if (multiple <= 0) {
        return {};
    }
    std::string woven;
    woven.reserve(bytes.size());
    for (std::size_t i = 0; i < bytes.size(); i += 2) {
        woven.push_back(bytes[i]);
    }
    std::string odd;
    for (std::size_t i = 1; i < bytes.size(); i += 2) {
        odd.push_back(bytes[i]);
    }
    woven.append(odd.rbegin(), odd.rend());
    return ReverseMultipleRuns(multiple, woven);
}

} // namespace verity::tools
