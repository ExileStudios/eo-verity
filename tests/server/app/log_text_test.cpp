// ADAPTATIONS.md A-LOGTEXT: a client's text in a line-based log has each control character as \xNN, and every other
// byte as it is.
#include <vcl.h>

#include "verity_port.h"

#include <gtest/gtest.h>

#include <string>

namespace {

using verity::port::LogText;

TEST(LogText, EscapesTheControlCharactersOnly)
{
    EXPECT_EQ(LogText(std::string("hello, world: [ok] 100%")), "hello, world: [ok] 100%"); // unchanged
    EXPECT_EQ(LogText(std::string("a\n[forged] admin: x")), "a\\x0A[forged] admin: x");
    EXPECT_EQ(LogText(std::string("\r\t\x1B[2J")), "\\x0D\\x09\\x1B[2J");
    EXPECT_EQ(LogText(std::string("a\0b", 3)), "a\\x00b");
    EXPECT_EQ(LogText(std::string("\x1F\x7F")), "\\x1F\\x7F");
    EXPECT_EQ(LogText(std::string(" ~")), " ~");                                     // 0x20 and 0x7E: printable
    EXPECT_EQ(LogText(std::string("name\xFFtext\x80\xE9")), "name\xFFtext\x80\xE9"); // the whisper's 0xFF, high bytes
    EXPECT_EQ(LogText(std::string("a\\x0Ab")), "a\\x0Ab"); // a backslash is a byte like any other
    EXPECT_EQ(LogText(std::string()), "");
}

TEST(LogText, TheAnsiStringFormIsTheSame)
{
    EXPECT_EQ(LogText(AnsiString("plain text")), AnsiString("plain text"));
    EXPECT_EQ(LogText(AnsiString("who\xFFhi\nthere")), AnsiString("who\xFFhi\\x0Athere"));
    EXPECT_EQ(LogText(AnsiString(std::string_view("a\0b", 3))), AnsiString("a\\x00b"));
}

} // namespace
