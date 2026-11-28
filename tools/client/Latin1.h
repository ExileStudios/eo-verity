// The archived clients' text is Latin-1: one byte is one character. These are the character classes the client's
// tools read it by, for every byte: a word character is a letter or a digit of Latin-1 (ASCII's, and ª ² ³ µ ¹ º
// ¼ ½ ¾ À-Ö Ø-ö ø-ÿ) or '_'; a blank is ASCII white space, the four separators 0x1C-0x1F, NEL (0x85) and the
// no-break space (0xA0).
#pragma once

#include <string>
#include <string_view>

namespace verity::clientdev {

constexpr bool IsWordChar(unsigned char c)
{
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_') {
        return true;
    }
    return c == 0xAA || c == 0xB2 || c == 0xB3 || c == 0xB5 || c == 0xB9 || c == 0xBA || (c >= 0xBC && c <= 0xBE) ||
           (c >= 0xC0 && c != 0xD7 && c != 0xF7);
}

constexpr bool IsWordChar(char c)
{
    return IsWordChar(static_cast<unsigned char>(c));
}

constexpr bool IsBlankChar(char ch)
{
    const auto c = static_cast<unsigned char>(ch);
    return c == ' ' || (c >= '\t' && c <= '\r') || (c >= 0x1C && c <= 0x1F) || c == 0x85 || c == 0xA0;
}

constexpr bool IsDigitChar(char c)
{
    return c >= '0' && c <= '9';
}

constexpr bool IsUpperChar(char ch)
{
    const auto c = static_cast<unsigned char>(ch);
    return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7);
}

constexpr bool IsLowerChar(char ch)
{
    const auto c = static_cast<unsigned char>(ch);
    return (c >= 'a' && c <= 'z') || c == 0xAA || c == 0xB5 || c == 0xBA || (c >= 0xDF && c != 0xF7);
}

// `text` without the blanks at either end.
std::string_view StripBlank(std::string_view text);

// Where the run of word characters starting at `at` ends.
std::size_t WordEnd(std::string_view text, std::size_t at);

// Where the run of blanks starting at `at` ends.
std::size_t BlankEnd(std::string_view text, std::size_t at);

// A word boundary before `at`: one side a word character, the other not (or the text's end).
bool IsBoundary(std::string_view text, std::size_t at);

// The text as lines: CRLF and a lone CR as LF (a text-mode read).
std::string NewlinesAsLf(std::string_view text);

// The number of LFs in text[from, to).
std::size_t CountLines(std::string_view text, std::size_t from, std::size_t to);

// Every byte as its Latin-1 character, in UTF-8.
std::string Utf8(std::string_view latin1);

} // namespace verity::clientdev
