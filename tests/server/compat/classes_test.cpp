#include "golden.h"

#include <compat/Classes.h>

#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <string>

using System::AnsiString;
using verity::test::Golden;

TEST(TStringList, SortMatchesBcb5)
{
    Classes::TStringList list;
    for (const char* s : {"banana", "Apple", "apple", "co-op", "coop", "_under", "10", "9", "Zed", "ecole"}) {
        list.Add(s);
    }
    list.Add(AnsiString(static_cast<char>(0xE9)) + "cole");
    for (const char* s : {"[x]", "~tilde", "a b", "ab"}) {
        list.Add(s);
    }
    list.Sort();
    std::string joined;
    for (int i = 0; i < list.Count; ++i) {
        joined += list.Strings[i].str() + ",";
    }
    EXPECT_EQ(joined, Golden("sort_order"));
}

TEST(TStringList, TextSplitsAndJoinsLikeBcb5)
{
    Classes::TStringList list;
    list.Text = "one\r\ntwo\nthree\rfour\r\n\r\nsix";
    EXPECT_EQ(std::to_string(static_cast<int>(list.Count)), Golden("text_count"));
    EXPECT_EQ(static_cast<AnsiString>(list.Text).str(), Golden("text_roundtrip"));
    EXPECT_EQ(std::to_string(list.IndexOf("TWO")), Golden("indexof_TWO"));
    EXPECT_EQ(list.Text.SubString(1, 3).str(), "one");
}

TEST(TStringList, IndexOutOfRangeThrows)
{
    Classes::TStringList list;
    list.Add("a");
    EXPECT_THROW((void)list.Strings[1], Classes::EStringListError);
    EXPECT_THROW(list.Delete(-1), Classes::EStringListError);
    list.Strings[0] = "b";
    EXPECT_EQ(list.Strings[0].str(), "b");
}

TEST(TStringList, FileRoundTripWritesCrLf)
{
    const auto path = std::filesystem::temp_directory_path() / "verity_tstringlist_test.txt";
    Classes::TStringList out;
    out.Add("x");
    out.Add("y");
    out.SaveToFile(AnsiString(std::string_view(path.string())));
    EXPECT_EQ(std::filesystem::file_size(path), 6U);
    Classes::TStringList in;
    in.LoadFromFile(AnsiString(std::string_view(path.string())));
    EXPECT_EQ(static_cast<int>(in.Count), 2);
    EXPECT_EQ(in.Strings[1].str(), "y");
    std::filesystem::remove(path);
    EXPECT_THROW(in.LoadFromFile("no/such/file.txt"), Classes::EFOpenError);
}

TEST(TList, AddDeleteAndItems)
{
    Classes::TList list;
    int a = 1;
    int b = 2;
    list.Add(&a);
    list.Add(&b);
    EXPECT_EQ(static_cast<int>(list.Count), 2);
    EXPECT_EQ(list.Items[1], &b);
    list.Delete(0);
    EXPECT_EQ(list.Items[0], &b);
    EXPECT_THROW((void)list.Items[1], Classes::EListError);
}
