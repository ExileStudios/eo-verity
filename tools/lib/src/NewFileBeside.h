// The name of a new file beside `path` that takes its place once it is whole (WriteFile, WriteOwnerOnlyFile): in the
// same folder, so the move is a rename on one file system. NAME.tmp-<16 random hex digits>.
#pragma once

#include <cstdint>
#include <filesystem>
#include <random>
#include <string>

namespace verity::tools::detail {

inline std::filesystem::path NewFileBeside(const std::filesystem::path& path)
{
    static const char* const digits = "0123456789abcdef";
    std::random_device seed;
    std::mt19937_64 draw((static_cast<std::uint64_t>(seed()) << 32U) ^ seed());
    std::string suffix = ".tmp-";
    std::uint64_t value = draw();
    for (int i = 0; i < 16; ++i, value >>= 4U) {
        suffix += digits[value & 0xFU];
    }
    std::filesystem::path out = path;
    out += suffix;
    return out;
}

} // namespace verity::tools::detail
