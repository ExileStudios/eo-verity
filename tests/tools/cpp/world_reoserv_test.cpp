// verity-worldtool's REOSERV reading: eolib's numbers, the JSON pubs' encoding and checksum, config-rs's conversions
// of a setting, Rust's float text, and UTF-8 to Windows-1252.
#include "tools/world/Reoserv.h"
#include "tools/world/ReoservJson.h"
#include "tools/world/ServerPubs.h"

#include <gtest/gtest.h>

namespace world = verity::tools::world;
using verity::tools::TomlSetting;

namespace {

TomlSetting text(const std::string& value)
{
    TomlSetting s;
    s.kind = TomlSetting::Kind::String;
    s.text = value;
    return s;
}

TomlSetting real(double value)
{
    TomlSetting s;
    s.kind = TomlSetting::Kind::Float;
    s.number = value;
    return s;
}

TomlSetting whole(long long value)
{
    TomlSetting s;
    s.kind = TomlSetting::Kind::Integer;
    s.integer = value;
    return s;
}

} // namespace

TEST(WorldReoserv, NumbersReadAsEolibReadsThem)
{
    // Each byte a digit, 0 and 254 both 0; the original's DecodeNumber would stop at the 254.
    EXPECT_EQ(world::DecodeEolibNumber(std::string("\xFE\x05", 2)), 4 * 253);
    EXPECT_EQ(world::DecodeEolibNumber(std::string("\x00", 1)), 0);
    EXPECT_EQ(world::DecodeEolibNumber(""), 0);
    EXPECT_EQ(world::DecodeEolibNumber("\xFF"), 254);
    EXPECT_EQ(world::DecodeEolibNumber("\x02\xFE\xFE"), 1);
    EXPECT_LT(world::DecodeEolibNumber("\xFF\xFF\xFF\xFF"), 0); // i32's wrapping
}

TEST(WorldReoserv, JsonPubNumbersAndChecksum)
{
    EXPECT_EQ(world::Cksum("123456789"), 0x765E7680U);  // CRC-32/CKSUM's check value
    EXPECT_EQ(world::EolibNumber(253, 1, "x"), "\x01"); // the top value keeps its low digit: 0 to the original
    EXPECT_THROW(world::EolibNumber(254, 1, "x"), world::JsonPubError);
    EXPECT_THROW(world::EolibNumber(-1, 2, "x"), world::JsonPubError);
    EXPECT_EQ(world::EolibNumber(-1, 4, "x").size(), 4U); // a negative i32, as encode_number takes it
    const auto rid = world::RidFor("abc");
    if (!rid.has_value()) {
        FAIL() << "abc's checksum makes a rid";
    }
    EXPECT_LT(rid->first, 64009);
}

TEST(WorldReoserv, SettingsConvertAsConfigRsConvertsThem)
{
    EXPECT_EQ(world::SettingAsInt(text("+12")), 12);
    EXPECT_EQ(world::SettingAsInt(text(" 12")), std::nullopt);
    EXPECT_EQ(world::SettingAsInt(text("1_000")), std::nullopt);
    EXPECT_EQ(world::SettingAsInt(text("YES")), 1);
    EXPECT_EQ(world::SettingAsInt(real(2.5)), 3);
    EXPECT_EQ(world::SettingAsInt(real(-2.5)), -3);
    EXPECT_EQ(world::SettingAsBool(whole(2)), true);
    EXPECT_EQ(world::SettingAsBool(text("On")), true);
    EXPECT_EQ(world::SettingAsBool(text("2")), std::nullopt);
    EXPECT_EQ(world::SettingAsString(real(1.0)), "1");
    EXPECT_EQ(world::SettingAsString(whole(-5)), "-5");
}

TEST(WorldReoserv, FloatsAsRustWritesThem)
{
    EXPECT_EQ(world::RustFloat(1.0), "1");
    EXPECT_EQ(world::RustFloat(0.1), "0.1");
    EXPECT_EQ(world::RustFloat(123.456), "123.456");
    EXPECT_EQ(world::RustFloat(1e21), "1000000000000000000000");
    EXPECT_EQ(world::RustFloat(1.5e-7), "0.00000015");
    EXPECT_EQ(world::RustFloat(-0.0), "-0");
}

TEST(WorldReoserv, Utf8BecomesWindows1252)
{
    bool unmappable = false;
    EXPECT_EQ(world::Utf8ToWindows1252("caf\xC3\xA9 \xE2\x82\xAC", unmappable), "caf\xE9 \x80");
    EXPECT_FALSE(unmappable);
    // One '?' for each maximal broken subsequence (Unicode's recommended practice).
    EXPECT_EQ(world::Utf8ToWindows1252("\xE2\x82", unmappable), "?");
    EXPECT_TRUE(unmappable);
    EXPECT_EQ(world::Utf8ToWindows1252("\xED\xA0\x80", unmappable), "???");
    EXPECT_EQ(world::Utf8ToWindows1252("\xC0\xAF", unmappable), "??");
    EXPECT_EQ(world::Utf8ToWindows1252("\xF0\x9F\x98\x80!", unmappable), "?!");
    EXPECT_EQ(world::Windows1252Shown("\x81\x80"), "\xEF\xBF\xBD\xE2\x82\xAC");
}
