#include "Latin1.h"

#include <algorithm>

namespace verity::clientdev {

std::string_view StripBlank(std::string_view text)
{
    while (!text.empty() && IsBlankChar(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && IsBlankChar(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

std::size_t WordEnd(std::string_view text, std::size_t at)
{
    while (at < text.size() && IsWordChar(text[at])) {
        ++at;
    }
    return at;
}

std::size_t BlankEnd(std::string_view text, std::size_t at)
{
    while (at < text.size() && IsBlankChar(text[at])) {
        ++at;
    }
    return at;
}

bool IsBoundary(std::string_view text, std::size_t at)
{
    const bool before = at > 0 && IsWordChar(text[at - 1]);
    const bool after = at < text.size() && IsWordChar(text[at]);
    return before != after;
}

std::string NewlinesAsLf(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            out += '\n';
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
        } else {
            out += text[i];
        }
    }
    return out;
}

std::size_t CountLines(std::string_view text, std::size_t from, std::size_t to)
{
    to = std::min(to, text.size());
    return from >= to ? 0
                      : static_cast<std::size_t>(std::count(text.begin() + static_cast<std::ptrdiff_t>(from),
                                                            text.begin() + static_cast<std::ptrdiff_t>(to), '\n'));
}

std::string Utf8(std::string_view latin1)
{
    std::string out;
    out.reserve(latin1.size());
    for (const char ch : latin1) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x80) {
            out += ch;
        } else {
            out += static_cast<char>(0xC0U | (static_cast<unsigned>(c) >> 6U));
            out += static_cast<char>(0x80U | (c & 0x3FU));
        }
    }
    return out;
}

} // namespace verity::clientdev
