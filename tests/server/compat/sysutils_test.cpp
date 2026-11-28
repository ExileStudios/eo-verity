#include "golden.h"

#include <compat/SysUtils.h>

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <string>

using System::AnsiString;
using verity::test::Golden;

namespace {

std::string tryStrToInt(const AnsiString& s)
{
    try {
        return Sysutils::IntToStr(Sysutils::StrToInt(s)).str();
    } catch (const Sysutils::EConvertError& e) {
        return "EConvertError:" + e.Message.str();
    }
}

} // namespace

TEST(SysUtils, StrToIntMatchesBcb5)
{
    const std::array<const char*, 25> inputs = {
        "12",         " 12",        "12 ",         "+5",          "-5",         "-",         "",
        "0",          "00",         "007",         "0x10",        "$ff",        "X1F",       "-$10",
        "2147483647", "2147483648", "-2147483648", "-2147483649", "4294967295", "$FFFFFFFF", "$100000000",
        "1e3",        "  -0",       "0 ",          "12a"};
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        const std::string expected = Golden("strtoint_" + std::to_string(i));
        EXPECT_EQ(std::string(inputs[i]) + "->" + tryStrToInt(inputs[i]), expected) << "input " << i;
    }
    EXPECT_EQ(Sysutils::IntToStr(Sysutils::StrToIntDef("x", 99)).str(), Golden("strtointdef_bad"));
}

TEST(SysUtils, IntToStrOfDwordIsSigned)
{
    constexpr int kMinusOne = -1;
    EXPECT_EQ(Sysutils::IntToStr(static_cast<std::uint32_t>(kMinusOne)).str(), Golden("inttostr_dword_minus1"));
    EXPECT_EQ(Sysutils::IntToStr(static_cast<unsigned long>(static_cast<std::uint32_t>(kMinusOne))).str(),
              Golden("inttostr_dword_minus1"));
    EXPECT_EQ(Sysutils::IntToStr(kMinusOne).str(), Golden("inttostr_int_minus1"));
}

TEST(SysUtils, IntToHexMatchesBcb5)
{
    constexpr int kByte = 255;
    constexpr int kTen = 10;
    constexpr int kBig = 4160 * 1234;
    EXPECT_EQ(Sysutils::IntToHex(kByte, 2).str(), Golden("inttohex_255_2"));
    EXPECT_EQ(Sysutils::IntToHex(-1, 3).str(), Golden("inttohex_minus1_3"));
    EXPECT_EQ(Sysutils::IntToHex(kTen, 4).str(), Golden("inttohex_10_4"));
    EXPECT_EQ(Sysutils::IntToHex(kBig, 2).str(), Golden("inttohex_big_2"));
}

TEST(SysUtils, CaseMappingMatchesBcb5)
{
    const char upper[] = {static_cast<char>(0xC0),
                          static_cast<char>(0xC9),
                          static_cast<char>(0xD7),
                          static_cast<char>(0xDE),
                          static_cast<char>(0xDF),
                          static_cast<char>(0x8A),
                          static_cast<char>(0x9F),
                          'Q',
                          0};
    const char lower[] = {static_cast<char>(0xE0),
                          static_cast<char>(0xE9),
                          static_cast<char>(0xF7),
                          static_cast<char>(0xFE),
                          static_cast<char>(0xFF),
                          static_cast<char>(0x9A),
                          static_cast<char>(0xDF),
                          'q',
                          0};
    EXPECT_EQ(Sysutils::LowerCase(upper).str(), Golden("lowercase_sysutils"));
    EXPECT_EQ(Sysutils::AnsiLowerCase(upper).str(), Golden("lowercase_ansi"));
    EXPECT_EQ(AnsiString(upper).LowerCase().str(), Golden("lowercase_member"));
    EXPECT_EQ(Sysutils::UpperCase(lower).str(), Golden("uppercase_sysutils"));
    EXPECT_EQ(Sysutils::AnsiUpperCase(lower).str(), Golden("uppercase_ansi"));
}

TEST(SysUtils, TrimMatchesBcb5)
{
    EXPECT_EQ(Sysutils::Trim("  a b \t\r\n").str(), Golden("trim"));
    EXPECT_EQ(Sysutils::Trim("   ").str(), "");
    EXPECT_EQ(Sysutils::TrimLeft("  x ").str(), "x ");
    EXPECT_EQ(Sysutils::TrimRight("  x ").str(), "  x");
}

TEST(SysUtils, ExceptionsCarryTheirMessage)
{
    try {
        (void)Sysutils::StrToInt("abc");
        FAIL();
    } catch (const Sysutils::Exception& e) {
        EXPECT_EQ(e.Message.str(), "'abc' is not a valid integer value");
        EXPECT_STREQ(e.what(), "'abc' is not a valid integer value");
    }
}
