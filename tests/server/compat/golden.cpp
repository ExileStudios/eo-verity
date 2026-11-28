#include "golden.h"

#include <gtest/gtest.h>

#include <fstream>
#include <map>
#include <string>

namespace verity::test {

namespace {

constexpr int kHexBase = 16;

std::map<std::string, std::string> load()
{
    std::map<std::string, std::string> values;
    std::ifstream in(VERITY_GOLDEN_FILE, std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos || line.empty() || line.back() != '|') {
            continue;
        }
        const std::string raw = line.substr(eq + 1, line.size() - eq - 2);
        std::string value;
        for (std::size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '%' && i + 2 < raw.size() + 1) {
                value += static_cast<char>(std::stoi(raw.substr(i + 1, 2), nullptr, kHexBase));
                i += 2;
            } else {
                value += raw[i];
            }
        }
        values[line.substr(0, eq)] = value;
    }
    return values;
}

} // namespace

std::string Golden(const std::string& key)
{
    static const std::map<std::string, std::string> values = load();
    const auto it = values.find(key);
    if (it == values.end()) {
        ADD_FAILURE() << "no golden value for " << key;
        return {};
    }
    return it->second;
}

} // namespace verity::test
