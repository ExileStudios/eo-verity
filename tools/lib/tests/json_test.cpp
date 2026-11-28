#include "verity/tools/Json.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>

namespace {

using verity::tools::JsonError;
using verity::tools::JsonReading;
using verity::tools::JsonString;
using verity::tools::JsonValue;
using verity::tools::JsonWriting;
using verity::tools::ParseJson;
using verity::tools::WriteJson;

TEST(Json, AnObjectWithEveryKindIsRead)
{
    const JsonValue v = ParseJson(R"({"n": -12, "s": "a\"b\u00e9", "t": true, "z": null, "list": [1, "x", {}]})");
    ASSERT_EQ(v.kind, JsonValue::Kind::Object);
    EXPECT_EQ(v.find("n")->number, -12);
    EXPECT_EQ(v.find("s")->text, "a\"b\xC3\xA9");
    EXPECT_TRUE(v.find("t")->boolean);
    EXPECT_EQ(v.find("z")->kind, JsonValue::Kind::Null);
    ASSERT_EQ(v.find("list")->items.size(), 3U);
    EXPECT_EQ(v.find("list")->items[2].kind, JsonValue::Kind::Object);
    EXPECT_EQ(v.find("missing"), nullptr);
}

TEST(Json, BrokenTextIsRefused)
{
    for (const char* bad : {"", "{", "{\"a\": }", "[1,]", "{\"a\": 1} x", "\"open"}) {
        EXPECT_THROW(ParseJson(bad), JsonError) << bad;
    }
}

// A report is always valid UTF-8: text that is not (a path in the command line's code page) is read as Windows-1252
TEST(Json, TextThatIsNotUtf8IsReadAsWindows1252)
{
    EXPECT_EQ(JsonString("j\xC3\xB6s\xC3\xA9"), "\"j\xC3\xB6s\xC3\xA9\"");
    EXPECT_EQ(JsonString("j\xF6s\xE9 \x80"), "\"j\xC3\xB6s\xC3\xA9 \xE2\x82\xAC\"");
}

TEST(Json, AStringIsQuotedAndEscaped)
{
    EXPECT_EQ(JsonString("plain"), "\"plain\"");
    EXPECT_EQ(JsonString("q\"b\\n\n"), "\"q\\\"b\\\\n\\n\"");
    EXPECT_EQ(JsonString(std::string("\x01", 1)), "\"\\u0001\"");
}

// ---- the writer's layouts and the lenient reading ------------------------------------------------------------------

// The value every writer test writes: each kind, text to escape, and numbers in each of the writer's forms
JsonValue everyKind()
{
    JsonValue v = JsonValue::Object();
    v.set("name", JsonValue::String("caf\xC3\xA9 \xF0\x9F\x98\x80"));
    v.set("ctl", JsonValue::String("a\"b\\c\n\t\x01\x7F"));
    JsonValue& n = v.set("n", JsonValue::Array());
    n.push(JsonValue::Integer(1));
    n.push(JsonValue::BigInteger("-0"));
    n.push(JsonValue::BigInteger("12345678901234567890"));
    for (const double d : {1.0, 1.5, 1e16, 1e15, 0.0001, 1e-05, -2.5e-7, 1e100, 0.1, 123.456, -0.0,
                           std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()}) {
        n.push(JsonValue::Real(d));
    }
    v.set("empty", JsonValue::Array());
    v.set("obj", JsonValue::Object());
    v.set("t", JsonValue::Bool(true));
    v.set("f", JsonValue::Bool(false));
    v.set("z", JsonValue::Null());
    JsonValue& nested = v.set("nested", JsonValue::Object());
    nested.set("b", JsonValue::Integer(1));
    nested.set("a", JsonValue::Array()).push(JsonValue::Object()).set("x", JsonValue::Integer(1));
    return v;
}

std::string replaced(std::string s, const std::string& from, const std::string& to)
{
    for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) {
        s.replace(at, from.size(), to);
    }
    return s;
}

// The writer's text for everyKind() with an indent of 2
const char* const kIndent2 = R"({
  "name": "caf\u00e9 \ud83d\ude00",
  "ctl": "a\"b\\c\n\t\u0001\u007f",
  "n": [
    1,
    0,
    12345678901234567890,
    1.0,
    1.5,
    1e+16,
    1000000000000000.0,
    0.0001,
    1e-05,
    -2.5e-07,
    1e+100,
    0.1,
    123.456,
    -0.0,
    Infinity,
    -Infinity
  ],
  "empty": [],
  "obj": {},
  "t": true,
  "f": false,
  "z": null,
  "nested": {
    "b": 1,
    "a": [
      {
        "x": 1
      }
    ]
  }
})";

TEST(Json, TheWriterLaysOutEachKindByteForByte)
{
    const JsonValue v = everyKind();
    JsonWriting indent2;
    indent2.indent = 2;
    EXPECT_EQ(WriteJson(v, indent2), kIndent2);
    // ensure_ascii=False: the text as it is, and DEL too; the controls still escaped
    indent2.ensureAscii = false;
    EXPECT_EQ(WriteJson(v, indent2),
              replaced(replaced(replaced(kIndent2, "\\u00e9", "\xC3\xA9"), "\\ud83d\\ude00", "\xF0\x9F\x98\x80"),
                       "\\u007f", "\x7F"));
    // no indent: one line, ", " and ": " (the default), or "," and ":"
    const std::string oneLine = WriteJson(v);
    EXPECT_EQ(oneLine.rfind(R"({"name": "caf\u00e9 \ud83d\ude00", "ctl": "a\"b\\c\n\t\u0001\u007f", )", 0), 0U)
        << oneLine;
    EXPECT_NE(oneLine.find(R"("n": [1, 0, 12345678901234567890, 1.0, 1.5, 1e+16, 1000000000000000.0, 0.0001, )"
                           R"(1e-05, -2.5e-07, 1e+100, 0.1, 123.456, -0.0, Infinity, -Infinity], "empty": [], )"
                           R"("obj": {}, "t": true, "f": false, "z": null, "nested": {"b": 1, "a": [{"x": 1}]}})"),
              std::string::npos)
        << oneLine;
    JsonWriting compact;
    compact.item = ",";
    compact.key = ":";
    EXPECT_NE(WriteJson(v, compact).find(R"("nested":{"b":1,"a":[{"x":1}]}})"), std::string::npos);
    // sort_keys=True, indent=0
    JsonWriting sorted;
    sorted.indent = 0;
    sorted.sortKeys = true;
    EXPECT_EQ(WriteJson(*v.find("nested"), sorted), "{\n\"a\": [\n{\n\"x\": 1\n}\n],\n\"b\": 1\n}");
    EXPECT_EQ(WriteJson(JsonValue::Real(std::numeric_limits<double>::quiet_NaN())), "NaN");
}

// The lenient reading, as REOSERV's pubs are read with it (server/src/tools/world/ReoservJson.cpp): a real stays a
// real, a whole number of any size keeps its digits, a member named twice keeps its last value in its first place
TEST(Json, TheLenientReadingKeepsEveryNumberAndTheLastOfARepeatedMember)
{
    const JsonValue v =
        ParseJson(R"({"a": 1, "b": 1.50, "a": 2, "c": 1e400, "d": 18446744073709551615, "e": "\ud83d\ude00", "f": -0, )"
                  R"("g": 18446744073709551616, "h": true})",
                  JsonReading::Lenient());
    ASSERT_EQ(v.members.size(), 8U);
    EXPECT_EQ(v.members[0].first, "a");
    EXPECT_EQ(v.find("a")->number, 2);
    EXPECT_FALSE(v.find("b")->integral);
    EXPECT_EQ(v.find("b")->real, 1.5);
    EXPECT_FALSE(v.find("b")->asU64().has_value()); // as_u64: a float is none
    EXPECT_TRUE(std::isinf(v.find("c")->real));
    EXPECT_EQ(v.find("d")->asU64(), std::optional<std::uint64_t>(18446744073709551615ULL));
    EXPECT_EQ(v.find("e")->text, "\xF0\x9F\x98\x80");
    EXPECT_EQ(v.find("f")->numberText, "0");
    EXPECT_FALSE(v.find("g")->asU64().has_value());
    EXPECT_EQ(v.find("g")->numberText, "18446744073709551616");
    EXPECT_FALSE(v.find("h")->asU64().has_value()); // a bool is no number
    // what neither reading takes
    for (const char* bad : {"NaN", "Infinity", "[01]", "[1.]", "[1e]", R"(["\ud800"])", R"(["\udc00x"])"}) {
        EXPECT_THROW(ParseJson(bad, JsonReading::Lenient()), JsonError) << bad;
    }
    // the strict reading of the tools' own files is unchanged
    EXPECT_THROW(ParseJson("[1.5]"), JsonError);
    EXPECT_THROW(ParseJson(R"({"a": 1, "a": 2})"), JsonError);
    EXPECT_THROW(ParseJson("[9223372036854775808]"), JsonError);
    EXPECT_EQ(ParseJson("[9223372036854775807]").items[0].number, std::numeric_limits<std::int64_t>::max());
    // what is read is written back in the writer's forms
    JsonWriting oneLine;
    EXPECT_EQ(WriteJson(v, oneLine), R"({"a": 2, "b": 1.5, "c": Infinity, "d": 18446744073709551615, )"
                                     R"("e": "\ud83d\ude00", "f": 0, "g": 18446744073709551616, "h": true})");
}

} // namespace
