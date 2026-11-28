// Text as lines, for the developer tools that read the archive's sources and the repository's documents: a line
// ends at LF, CRLF or a lone CR; a blank is ASCII white space; a word character is one of a C++ identifier's, ASCII
// letters, digits and '_'. Every other byte, a non-ASCII one included, is an ordinary character.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace verity::tools {

// `text` with every CRLF and every lone CR as LF.
std::string UnixNewlines(std::string_view text);

// The bytes of the file at `path` with UnixNewlines; throws as ReadFile does.
std::string ReadTextFile(const std::filesystem::path& path);

// ASCII white space: space, tab, LF, VT, FF and CR.
bool IsBlank(unsigned char c);

// An ASCII letter, digit or '_': a character of a C++ identifier.
bool IsIdentifierChar(unsigned char c);

// An ASCII digit.
bool IsDigit(unsigned char c);

// `text` without the blanks at either end.
std::string StripBlanks(std::string_view text);

// `text` with every run of blanks as one space.
std::string CollapseBlanks(std::string_view text);

// The lines of `text`, without their ends (LF, CRLF or a lone CR). An end at the very end of the text starts no
// further line; empty text has none.
std::vector<std::string> SplitLines(std::string_view text);

} // namespace verity::tools
