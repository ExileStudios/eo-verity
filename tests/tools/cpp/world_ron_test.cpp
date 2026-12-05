// The world import's RON reader (server/src/tools/world/Ron.h): REOSERV's own Arenas.ron read whole, every form the
// reader takes, and every form it refuses named by line and column, never half read.
#include "tools/world/Ron.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace verity::tools::world {
namespace {

// What ParseRon refuses `text` with ("" when it reads it).
std::string refusal(const std::string& text)
{
    try {
        ParseRon(text);
    } catch (const RonError& e) {
        return e.what();
    }
    return {};
}

// REOSERV's config/Arenas.ron as it ships, its first two arenas ([R] config/Arenas.ron), with its spacing and
// trailing commas.
constexpr const char* kShipped = "(\n"
                                 "  arenas: [\n"
                                 "    (\n"
                                 "      map: 46,\n"
                                 "      rate: 90,\n"
                                 "      block: 4,\n"
                                 "      spawns: [\n"
                                 "        ( from: ( x: 11, y: 44 ), to: ( x: 12, y: 24 ) ), \n"
                                 "        ( from: ( x: 13, y: 44 ), to: ( x: 12, y: 17 ) ), \n"
                                 "      ]\n"
                                 "    ),\n"
                                 "    (\n"
                                 "      map: 137,\n"
                                 "      rate: 90,\n"
                                 "      block: 2,\n"
                                 "      spawns: [\n"
                                 "        ( from: ( x: 17, y: 9 ), to: ( x: 14, y: 10 ) ), \n"
                                 "      ]\n"
                                 "    )\n"
                                 "  ]\n"
                                 ")\n";

TEST(Ron, ReoservsArenasRon)
{
    const RonValue root = ParseRon(kShipped);
    ASSERT_EQ(root.kind, RonValue::Kind::Struct);
    ASSERT_EQ(root.fields.size(), 1u);
    const RonValue* arenas = root.Field("arenas");
    ASSERT_NE(arenas, nullptr);
    ASSERT_EQ(arenas->kind, RonValue::Kind::List);
    ASSERT_EQ(arenas->items.size(), 2u);
    const RonValue& first = arenas->items[0];
    EXPECT_EQ(first.Field("map")->integer, 46);
    EXPECT_EQ(first.Field("rate")->integer, 90);
    EXPECT_EQ(first.Field("block")->integer, 4);
    const RonValue& spawns = *first.Field("spawns");
    ASSERT_EQ(spawns.items.size(), 2u);
    EXPECT_EQ(spawns.items[1].Field("from")->Field("x")->integer, 13);
    EXPECT_EQ(spawns.items[1].Field("to")->Field("y")->integer, 17);
    EXPECT_EQ(spawns.items[1].Where(), "line 9, column 9");
    EXPECT_EQ(arenas->items[1].Field("block")->integer, 2);
}

TEST(Ron, EveryFormItReads)
{
    const RonValue root =
        ParseRon("// a comment\nArenas( /* a /* nested */ comment */ a: -12, b: +3, c: 1.5, "
                 "d: 2e3, e: \"t\\\"x\\n\", f: true, g: false, h: [], i: [1, 2,], j: -9223372036854775808)");
    EXPECT_EQ(root.Field("a")->integer, -12);
    EXPECT_EQ(root.Field("b")->integer, 3);
    EXPECT_EQ(root.Field("c")->kind, RonValue::Kind::Float);
    EXPECT_DOUBLE_EQ(root.Field("c")->number, 1.5);
    EXPECT_DOUBLE_EQ(root.Field("d")->number, 2000.0);
    EXPECT_EQ(root.Field("e")->text, "t\"x\n");
    EXPECT_TRUE(root.Field("f")->boolean);
    EXPECT_FALSE(root.Field("g")->boolean);
    EXPECT_TRUE(root.Field("h")->items.empty());
    EXPECT_EQ(root.Field("i")->items.size(), 2u);
    EXPECT_EQ(root.Field("j")->integer, INT64_MIN);
    EXPECT_EQ(root.Field("missing"), nullptr);
}

TEST(Ron, WhatItRefusesIsNamedNeverHalfRead)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"(a: 1", "line 1, column 6: a struct is not closed: the file ends"},
        {"(a: [1, 2)", "line 1, column 10: a list's items must be separated by commas"},
        {"(a: 1 b: 2)", "line 1, column 7: a struct's fields must be separated by commas"},
        {"(1, 2)", "line 1, column 2: a struct's field must start with its name (a tuple is not read)"},
        {"(a: 1, a: 2)", "line 1, column 8: the field \"a\" is given twice"},
        {"()", "line 1, column 2: a unit () is not read"},
        {"(a: Some(1))", "line 1, column 5: an Option (Some) is not read"},
        {"(a: None)", "line 1, column 5: an Option (None) is not read"},
        {"(a: 'c')", "line 1, column 5: a char is not read"},
        {"(a: {\"k\": 1})", "line 1, column 5: a map is not read"},
        {"(a: r\"raw\")", "line 1, column 5: raw and byte strings are not read"},
        {"(a: 0x10)", "line 1, column 5: hexadecimal, octal and binary numbers are not read"},
        {"(a: 1_000)", "line 1, column 6: digit separators and number suffixes are not read"},
        {"(a: 5u8)", "line 1, column 6: digit separators and number suffixes are not read"},
        {"(a: 9223372036854775808)", "line 1, column 5: the integer 9223372036854775808 does not fit in 64 bits"},
        {"(a: 1e999)", "line 1, column 5: the float 1e999 is out of range"},
        {"(a: \"\\u{41}\")", "line 1, column 7: the escape \\u is not read"},
        {"(a: \"open)", "line 1, column 5: a string is not closed"},
        {"(a: Thing)", "line 1, column 5: \"Thing\" is not a value (a unit struct or an enum is not read)"},
        {"(a: 1)\n(b: 2)", "line 2, column 1: something follows the value"},
        {"#![enable(implicit_some)]\n(a: 1)", "line 1, column 1: the #![enable(...)] extensions are not read"},
        {"(a: 1) /* open", "line 1, column 8: a /* comment is not closed"},
        {"", "line 1, column 1: a value is missing: the file ends"},
        {"(a: inf)", "line 1, column 5: inf is not read"},
        {"\xEF\xBB\xBF(a: 1)", "line 1, column 1: the file starts with a byte order mark"},
        {"(a: \"\xff\")", "line 1, column 1: the file is not UTF-8"},
    };
    for (const auto& [text, message] : cases) {
        EXPECT_EQ(refusal(text), message) << text;
    }
}

} // namespace
} // namespace verity::tools::world
