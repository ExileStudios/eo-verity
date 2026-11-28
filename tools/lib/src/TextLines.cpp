#include "verity/tools/TextLines.h"

#include "verity/tools/Text.h"

#include <cstddef>

namespace verity::tools {

std::string UnixNewlines(std::string_view text)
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

std::string ReadTextFile(const std::filesystem::path& path)
{
    return UnixNewlines(ReadFile(path));
}

bool IsBlank(unsigned char c)
{
    return c == ' ' || (c >= 0x09 && c <= 0x0D);
}

bool IsDigit(unsigned char c)
{
    return c >= '0' && c <= '9';
}

bool IsIdentifierChar(unsigned char c)
{
    return c == '_' || IsDigit(c) || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

std::string StripBlanks(std::string_view text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && IsBlank(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && IsBlank(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string CollapseBlanks(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    bool inBlanks = false;
    for (const char c : text) {
        if (IsBlank(static_cast<unsigned char>(c))) {
            if (!inBlanks) {
                out += ' ';
            }
            inBlanks = true;
        } else {
            out += c;
            inBlanks = false;
        }
    }
    return out;
}

std::vector<std::string> SplitLines(std::string_view text)
{
    std::vector<std::string> lines;
    std::size_t start = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\n' && text[i] != '\r') {
            continue;
        }
        lines.emplace_back(text.substr(start, i - start));
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
            ++i;
        }
        start = i + 1;
    }
    if (start < text.size()) {
        lines.emplace_back(text.substr(start));
    }
    return lines;
}

} // namespace verity::tools
