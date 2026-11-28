#include "golden.h"

#include <compat/AnsiString.h>
#include <compat/SysUtils.h>

#include <gtest/gtest.h>

#include <string>

using System::AnsiString;
using verity::test::Golden;

namespace {

std::string sub(int index, int count)
{
    return AnsiString("abcdef").SubString(index, count).str();
}

std::string del(int index, int count)
{
    AnsiString s = "abcdef";
    s.Delete(index, count);
    return s.str();
}

std::string ins(const AnsiString& what, int index)
{
    AnsiString s = "abcdef";
    s.Insert(what, index);
    return s.str();
}

std::string charAt(const AnsiString& s, int i)
{
    try {
        return std::string(1, s[i]);
    } catch (const Sysutils::ERangeError&) {
        return "Exception:";
    }
}

} // namespace

TEST(AnsiString, SubStringMatchesBcb5)
{
    EXPECT_EQ(sub(0, 2), Golden("sub_0_2"));
    EXPECT_EQ(sub(1, 2), Golden("sub_1_2"));
    EXPECT_EQ(sub(3, 100), Golden("sub_3_100"));
    EXPECT_EQ(sub(6, 1), Golden("sub_6_1"));
    EXPECT_EQ(sub(7, 1), Golden("sub_7_1"));
    EXPECT_EQ(sub(2, -1), Golden("sub_2_minus1"));
    EXPECT_EQ(sub(2, 0), Golden("sub_2_0"));
}

TEST(AnsiString, DeleteMatchesBcb5)
{
    EXPECT_EQ(del(0, 1), Golden("del_0_1"));
    EXPECT_EQ(del(3, 2), Golden("del_3_2"));
    EXPECT_EQ(del(6, 10), Golden("del_6_10"));
    EXPECT_EQ(del(7, 1), Golden("del_7_1"));
    EXPECT_EQ(del(2, 0), Golden("del_2_0"));
    EXPECT_EQ(del(2, -3), Golden("del_2_minus3"));
}

TEST(AnsiString, InsertMatchesBcb5)
{
    EXPECT_EQ(ins("X", 0), Golden("ins_0"));
    EXPECT_EQ(ins("X", -5), Golden("ins_minus5"));
    EXPECT_EQ(ins("X", 3), Golden("ins_3"));
    EXPECT_EQ(ins("X", 7), Golden("ins_7"));
    EXPECT_EQ(ins("X", 100), Golden("ins_100"));
    EXPECT_EQ(ins("", 2), Golden("ins_empty"));
    AnsiString self = "abcdef";
    self.Insert(self, 3);
    EXPECT_EQ(self.str(), Golden("ins_self"));
}

TEST(AnsiString, PosMatchesBcb5)
{
    const AnsiString s = "abcdef";
    EXPECT_EQ(std::to_string(s.Pos("cd")), Golden("pos_cd"));
    EXPECT_EQ(std::to_string(s.Pos("")), Golden("pos_empty"));
    EXPECT_EQ(std::to_string(s.Pos("x")), Golden("pos_missing"));
    EXPECT_EQ(std::to_string(AnsiString("").Pos("a")), Golden("pos_in_empty"));
}

TEST(AnsiString, CharConstructorKeepsNul)
{
    EXPECT_EQ(std::to_string(AnsiString('A').Length()), Golden("char_ctor_A_len"));
    EXPECT_EQ(std::to_string(AnsiString(static_cast<char>(0)).Length()), Golden("char_ctor_nul_len"));
}

TEST(AnsiString, IndexIsOneBasedAndRangeChecked)
{
    const AnsiString s = "abcdef";
    EXPECT_EQ(charAt(s, 0), Golden("index_0"));
    EXPECT_EQ(charAt(s, 7), Golden("index_7"));
    EXPECT_EQ(charAt(s, 6), Golden("index_6"));
    EXPECT_EQ(charAt("", 1), Golden("index_empty_1"));
    AnsiString w = "abc";
    w[2] = 'X';
    EXPECT_EQ(w.str(), "aXc");
}

TEST(AnsiString, RangeErrorCarriesTheShippedMessage)
{
    // The golden run printed no message (its resources were not linked); the shipped GameServer.exe carries
    // "Range check error" for this exception.
    try {
        (void)AnsiString("")[1];
        FAIL();
    } catch (const Sysutils::ERangeError& e) {
        EXPECT_EQ(e.Message.str(), "Range check error");
    }
}

TEST(AnsiString, ConcatenationMatchesBcb5)
{
    const AnsiString s = "abcdef";
    EXPECT_EQ((s + 'g').str(), Golden("plus_char"));
    EXPECT_EQ((s + 5).str(), Golden("plus_int"));
    EXPECT_EQ(("x" + s).str(), Golden("cstr_plus"));
}

TEST(AnsiString, FromDoubleMatchesBcb5)
{
    EXPECT_EQ(AnsiString(1.5).str(), Golden("double_1_5"));
    EXPECT_EQ(AnsiString(1e20).str(), Golden("double_1e20"));
    EXPECT_EQ(AnsiString(0.1).str(), Golden("double_0_1"));
    EXPECT_EQ(AnsiString(-2.25e-7).str(), Golden("double_neg"));
    EXPECT_EQ(AnsiString(1.0 / 3.0).str(), Golden("double_third"));
}

TEST(AnsiString, FromUnsignedMatchesBcb5)
{
    constexpr unsigned long kVolumeSerial = 3000000000UL;
    const AnsiString s = kVolumeSerial;
    EXPECT_EQ(s.str(), Golden("string_from_dword"));
}

TEST(AnsiString, SetLengthMatchesBcb5)
{
    AnsiString s = "abcdef";
    s.SetLength(3);
    EXPECT_EQ(s.str(), Golden("setlength_3"));
    s = "abcdef";
    s.SetLength(0);
    EXPECT_EQ(s.str(), Golden("setlength_0"));
    s = "abcdef";
    s.SetLength(-2);
    EXPECT_EQ(s.str(), Golden("setlength_minus2"));
    s = "ab";
    s.SetLength(4);
    EXPECT_EQ(s.Length(), 4);
    EXPECT_EQ(s[4], '\0');
}

TEST(AnsiString, ComparesBytesUnsigned)
{
    const char high[] = {static_cast<char>(0xC0), 0};
    EXPECT_EQ(std::to_string(static_cast<int>(AnsiString("a") < AnsiString(high))), Golden("cmp_lt_high"));
    EXPECT_EQ(std::to_string(static_cast<int>(AnsiString("abc") == "abc")), Golden("cmp_eq"));
    EXPECT_TRUE("abc" == AnsiString("abc"));
}

TEST(AnsiString, EmbeddedNulAndHighBytesSurvive)
{
    const char raw[] = {'a', 0, static_cast<char>(0xFE), 'b'};
    AnsiString s(raw, 4U);
    EXPECT_EQ(s.Length(), 4);
    EXPECT_EQ(s[2], '\0');
    EXPECT_EQ(static_cast<unsigned char>(s[3]), 0xFEU);
    s.Insert(AnsiString(static_cast<char>(0)), 5);
    EXPECT_EQ(s.Length(), 5);
    EXPECT_EQ(std::string(s.c_str()), "a"); // c_str() stops at the first NUL, as a PChar does
}

TEST(AnsiString, NullPointerIsEmpty)
{
    const char* none = nullptr;
    EXPECT_TRUE(AnsiString(none).IsEmpty());
    EXPECT_STREQ(AnsiString().c_str(), "");
}
