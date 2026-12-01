// A tar written header by header for the release's tests: the entries WriteTar never makes (links, devices, owners
// and permissions of one's own), as GNU tar writes a root file system.
#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace verity::release::test {

struct TarItem {
    std::string name;
    char type = '0'; // '0' file, '5' folder, '2' symbolic link, '1' hard link, '3' character device
    unsigned mode = 0644;
    std::uint64_t uid = 0;
    std::string data;
    std::string target;
};

inline std::string TarOf(const std::vector<TarItem>& items)
{
    auto octal = [](std::string& block, std::size_t at, std::size_t width, std::uint64_t value) {
        std::array<char, 24> digits{};
        std::snprintf(digits.data(), digits.size(), "%0*llo", static_cast<int>(width - 1),
                      static_cast<unsigned long long>(value));
        block.replace(at, width - 1, digits.data(), width - 1);
    };
    std::string out;
    for (const TarItem& item : items) {
        std::string block(512, '\0');
        block.replace(0, item.name.size(), item.name);
        octal(block, 100, 8, item.mode);
        octal(block, 108, 8, item.uid);
        octal(block, 116, 8, item.uid);
        octal(block, 124, 12, item.type == '0' ? item.data.size() : 0);
        octal(block, 136, 12, 1'700'000'000);
        block[156] = item.type;
        block.replace(157, item.target.size(), item.target);
        block.replace(257, 8, std::string("ustar  \0", 8));
        block.replace(148, 8, 8, ' ');
        unsigned sum = 0;
        for (const char c : block) {
            sum += static_cast<unsigned char>(c);
        }
        octal(block, 148, 7, sum);
        out += block;
        if (item.type == '0') {
            out += item.data;
            out.append((512 - item.data.size() % 512) % 512, '\0');
        }
    }
    out.append(1024, '\0');
    return out;
}

} // namespace verity::release::test
