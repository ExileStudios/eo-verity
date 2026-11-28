#include "verity/tools/TextLines.h"

#include "test_folder.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using namespace verity::tools;
using Lines = std::vector<std::string>;

// Octal escapes for the non-ASCII bytes: \205 is NEL (0x85), \240 the no-break space (0xA0).

TEST(TextLines, LineEndsBecomeLf)
{
    EXPECT_EQ(UnixNewlines("a\r\nb\rc\n\r\n"), "a\nb\nc\n\n");
    const test::Folder f;
    EXPECT_EQ(ReadTextFile(f.write("t.txt", "x\r\ny\r")), "x\ny\n");
}

TEST(TextLines, ALineEndsAtLfCrlfOrALoneCr)
{
    EXPECT_EQ(SplitLines(""), Lines{});
    EXPECT_EQ(SplitLines("a\n"), Lines{"a"});
    EXPECT_EQ(SplitLines("a\n\nb"), (Lines{"a", "", "b"}));
    EXPECT_EQ(SplitLines("a\r\nb\rc\r\r\nd"), (Lines{"a", "b", "c", "", "d"}));
    EXPECT_EQ(SplitLines("a\vb\fc\205d"), Lines{"a\vb\fc\205d"}); // VT, FF and NEL are ordinary characters
}

TEST(TextLines, BlanksAreAsciiWhiteSpaceAndWordsCppIdentifiers)
{
    EXPECT_EQ(StripBlanks(" \t\v\fa b\r\n"), "a b");
    EXPECT_EQ(StripBlanks("\240a\205"), "\240a\205");
    EXPECT_EQ(CollapseBlanks("a \t\n b\240c"), "a b\240c");
    for (const int c : {0x5F, 0x30, 0x39, 0x41, 0x5A, 0x61, 0x7A}) {
        EXPECT_TRUE(IsIdentifierChar(static_cast<unsigned char>(c))) << c;
    }
    for (const int c : {0x20, 0x2D, 0x24, 0x7F, 0xAA, 0xC0, 0xE9, 0xFF}) {
        EXPECT_FALSE(IsIdentifierChar(static_cast<unsigned char>(c))) << c;
    }
}

} // namespace
