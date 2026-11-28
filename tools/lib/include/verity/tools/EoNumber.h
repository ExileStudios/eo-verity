// The original's numbers in its files and packets: base 253, each digit + 1, lowest first, the unused digits 254
// (Constants.h EncodeNumber), and read back as DecodeNumber reads them.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace verity::tools {

constexpr std::uint64_t kEoNumberBase = 253;
constexpr unsigned char kEoNumberEmpty = 254;

// The largest value `width` bytes hold (1 to 4): every digit 252.
std::uint64_t EoNumberMax(int width);

// EncodeNumber(value, width); throws std::out_of_range for a width outside 1 to 4 or a value it does not hold.
std::string EncodeEoNumber(std::uint64_t value, int width);

// DecodeNumber: the digits in order; a 254, or a 0, ends the number.
std::uint64_t DecodeEoNumber(std::string_view bytes);

} // namespace verity::tools
