#include "verity/tools/EoNumber.h"

#include <stdexcept>

namespace verity::tools {

std::uint64_t EoNumberMax(int width)
{
    if (width < 1 || width > 4) {
        throw std::out_of_range("an EO number is 1 to 4 bytes, not " + std::to_string(width));
    }
    std::uint64_t max = 1;
    for (int i = 0; i < width; ++i) {
        max *= kEoNumberBase;
    }
    return max - 1;
}

std::string EncodeEoNumber(std::uint64_t value, int width)
{
    if (value > EoNumberMax(width)) {
        throw std::out_of_range(std::to_string(value) + " does not fit " + std::to_string(width) + " byte(s)");
    }
    std::string out;
    for (int i = 0; i < width; ++i) {
        if (value > 0 || i == 0) {
            out += static_cast<char>(value % kEoNumberBase + 1);
            value /= kEoNumberBase;
        } else {
            out += static_cast<char>(kEoNumberEmpty);
        }
    }
    return out;
}

std::uint64_t DecodeEoNumber(std::string_view bytes)
{
    std::uint64_t value = 0;
    std::uint64_t scale = 1;
    for (const char c : bytes) {
        const auto digit = static_cast<unsigned char>(c);
        if (digit == kEoNumberEmpty || digit == 0) {
            break;
        }
        value += (digit - 1U) * scale;
        scale *= kEoNumberBase;
    }
    return value;
}

} // namespace verity::tools
