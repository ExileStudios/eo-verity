#include "tools/world/EoservSettings.h"

#include "verity/tools/Text.h"

#include <cmath>
#include <limits>

namespace verity::tools::world {

namespace {

std::filesystem::path utf8Path(const std::string& utf8)
{
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

} // namespace

EoservSettings::EoservSettings(std::filesystem::path root) : root_(std::move(root)), config_(root_) {}

void EoservSettings::Read(const std::filesystem::path& name)
{
    config_.read(name, true);
}

std::filesystem::path EoservSettings::PathOf(const std::string& value) const
{
    std::filesystem::path path = (root_ / utf8Path(Latin1ToUtf8(value))).lexically_normal();
    if (!path.has_filename() && path.has_relative_path()) {
        path = path.parent_path();
    }
    return path;
}

std::string EoservSettings::Where(const std::string& key) const
{
    return config_.where(key);
}

std::vector<std::string> EoservSettings::Files() const
{
    return config_.files();
}

std::optional<std::string> EoservSettings::Get(const std::string& key) const
{
    const std::string* value = config_.get(key);
    if (value == nullptr) {
        return std::nullopt;
    }
    return *value;
}

std::string EoservSettings::Get(const std::string& key, const std::string& fallback) const
{
    const std::string* value = config_.get(key);
    return value == nullptr ? fallback : *value;
}

double TdParse(const std::string& text)
{
    double ret = 0.0;
    double val = 0.0;
    bool decimal = false;
    double multi = 0.1;
    bool negate = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (c == '-') {
            negate = true;
            continue;
        }
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if (c == 's' || c == 'm' || c == '%' || c == 'k' || c == 'h' || c == 'd') {
            if (c == 'm' && i + 1 < text.size() && text[i + 1] == 's') {
                ret += val / 1000.0;
                ++i;
            } else if (c == '%') {
                ret += val / 100.0;
            } else {
                const double period = c == 's'   ? 1.0
                                      : c == 'm' ? 60.0
                                      : c == 'k' ? 1000.0
                                      : c == 'h' ? 3600.0
                                                 : 86400.0;
                ret += val * period;
            }
            val = 0.0;
            decimal = false;
            multi = 0.1;
        } else if (c >= '0' && c <= '9') {
            if (!decimal) {
                val = val * 10.0 + (c - '0');
            } else {
                val += (c - '0') * multi;
                multi /= 10.0;
            }
        } else if (c == '.') {
            decimal = true;
            multi = 0.1;
        }
    }
    return (ret + val) * (negate ? -1.0 : 1.0);
}

std::int64_t ToInt(const std::string& text)
{
    const double value = std::trunc(TdParse(text));
    constexpr double limit = 9223372036854775807.0; // 2^63
    if (!(value < limit)) {
        return std::numeric_limits<std::int64_t>::max();
    }
    if (!(value >= -limit)) {
        return std::numeric_limits<std::int64_t>::min();
    }
    return static_cast<std::int64_t>(value);
}

std::vector<std::string> Explode(char delimiter, const std::string& text)
{
    std::vector<std::string> pieces;
    std::size_t start = 0;
    for (;;) {
        const std::size_t at = text.find(delimiter, start);
        if (at == std::string::npos) {
            pieces.push_back(text.substr(start));
            return pieces;
        }
        pieces.push_back(text.substr(start, at - start));
        start = at + 1;
    }
}

std::string ShownText(const std::string& latin1)
{
    return Latin1ToUtf8(latin1);
}

} // namespace verity::tools::world
