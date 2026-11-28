// SHA-256 (FIPS 180-4), on the standard library alone, so the bootstrap's tools have it too.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace verity::tools {

// SHA-256, fed piece by piece.
class Sha256 {
public:
    Sha256();

    void update(std::string_view bytes);
    // The digest as 64 lowercase hex digits; the hash takes no more input after it (std::logic_error).
    std::string hex();

private:
    void block(const unsigned char* data);

    std::array<std::uint32_t, 8> state_;
    std::array<unsigned char, 64> pending_{};
    std::size_t pendingSize_ = 0;
    std::uint64_t length_ = 0; // bytes fed
    bool done_ = false;
};

std::string Sha256Hex(std::string_view bytes);

} // namespace verity::tools
