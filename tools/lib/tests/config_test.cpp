#include "verity/tools/Config.h"

#include "test_folder.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

using verity::tools::ConfigError;
using verity::tools::EoservConfig;
using verity::tools::ReadEoservConfig;
using verity::tools::ReadReoservSettings;
using verity::tools::TomlSetting;
using verity::tools::test::Folder;

TEST(EoservConfig, IncludesAreReadInOrderAndALaterKeyWins)
{
    Folder f;
    f.write("config.ini", "# EOSERV\nINCLUDE = ./config/server.ini\nINCLUDE_NOWARN = ./config_local/server.ini\n"
                          "INCLUDE_NOWARN = ./missing.ini\nServerName = main\n");
    f.write("config/server.ini", "PasswordSalt = ChangeMe\r\nSeoseCompat = no\r\nno equals sign\n");
    f.write("config_local/server.ini", "  PasswordSalt   =   a\\tsalt\\\\ \\x  \n");
    const EoservConfig config = ReadEoservConfig(f.path().string());
    EXPECT_EQ(*config.get("PasswordSalt"), "a\tsalt\\ \\x");
    EXPECT_EQ(*config.get("SeoseCompat"), "no");
    EXPECT_EQ(config.get("no equals sign"), nullptr);
    EXPECT_EQ(config.files(), (std::vector<std::string>{"config.ini", "config/server.ini", "config_local/server.ini"}));
    EXPECT_EQ(config.where("PasswordSalt"), "config_local/server.ini");
    EXPECT_EQ(config.where("ServerName"), "config.ini");
    EXPECT_EQ(config.keys(), (std::vector<std::string>{"PasswordSalt", "SeoseCompat", "ServerName"}));
}

TEST(EoservConfig, AFolderWithoutConfigIniHasNoSettings)
{
    Folder f;
    const EoservConfig config = ReadEoservConfig(f.path().string());
    EXPECT_TRUE(config.values().empty());
    EXPECT_TRUE(config.files().empty());
}

TEST(EoservConfig, RequireAndIncludeNeedTheirFile)
{
    Folder f;
    f.write("a.ini", "REQUIRE = missing.ini\n");
    f.write("b.ini", "INCLUDE = missing.ini\nKey = 1\n");
    EoservConfig a(f.path().string());
    EXPECT_THROW(a.read("a.ini"), ConfigError);
    EoservConfig b(f.path().string());
    EXPECT_THROW(b.read("b.ini"), ConfigError);
    EoservConfig c(f.path().string());
    EXPECT_FALSE(c.read("missing.ini", false));
}

TEST(EoservConfig, AFileThatIncludesItselfIsRefused)
{
    Folder f;
    f.write("config.ini", "INCLUDE = other.ini\n");
    f.write("other.ini", "INCLUDE = ./config.ini\n");
    EXPECT_THROW(ReadEoservConfig(f.path().string()), ConfigError);
}

// Another name for a file being read is the same file: another case of its letters (Windows), or a link to it.
TEST(EoservConfig, AnotherNameForAFileBeingReadIsRefused)
{
    Folder f;
#ifdef _WIN32
    f.write("config.ini", "INCLUDE = CONFIG.INI\n");
    try {
        ReadEoservConfig(f.path().string());
        ADD_FAILURE() << "CONFIG.INI was read as another file";
    } catch (const ConfigError& error) {
        EXPECT_NE(std::string(error.what()).find("includes itself"), std::string::npos) << error.what();
    }
#endif
    f.write("config.ini", "INCLUDE = ./sub/link.ini\n");
    std::filesystem::create_directories(f.path() / "sub");
    std::error_code ec;
    std::filesystem::create_symlink(f.path() / "config.ini", f.path() / "sub" / "link.ini", ec);
    if (ec) {
        GTEST_SKIP() << "no symbolic link here (" << ec.message() << ")";
    }
    try {
        ReadEoservConfig(f.path().string());
        ADD_FAILURE() << "the link was read as another file";
    } catch (const ConfigError& error) {
        EXPECT_NE(std::string(error.what()).find("includes itself"), std::string::npos) << error.what();
    }
}

// Files that include each other 64 deep are read; one more is refused, with the depth in the message.
TEST(EoservConfig, IncludesStopAt64Deep)
{
    Folder f;
    const auto chain = [&](int files) {
        f.write("config.ini", "INCLUDE = f1.ini\n");
        for (int i = 1; i < files; ++i) {
            f.write("f" + std::to_string(i) + ".ini",
                    i + 1 < files ? "INCLUDE = f" + std::to_string(i + 1) + ".ini\n" : std::string("Last = yes\n"));
        }
    };
    chain(64);
    EXPECT_EQ(*ReadEoservConfig(f.path().string()).get("Last"), "yes");
    chain(65);
    try {
        ReadEoservConfig(f.path().string());
        ADD_FAILURE() << "65 files deep were read";
    } catch (const ConfigError& error) {
        EXPECT_NE(std::string(error.what()).find("more than 64 files deep"), std::string::npos) << error.what();
    }
}

TEST(EoservConfig, ALongLineIsReadInPiecesAsFgetsReadsIt)
{
    Folder f;
    const std::string value(5000, 'v');
    f.write("config.ini", "Long = " + value + "\n");
    const EoservConfig config = ReadEoservConfig(f.path().string());
    EXPECT_EQ(config.get("Long")->size(), 4095U - 7U);
}

TEST(TomlSettings, ConfigLocalTomlIsLaidOverConfigTomlKeyByKey)
{
    Folder f;
    f.write("config/Config.toml", "[server]\nport = \"8078\"\nmax_players = 200\n\n[board]\nadmin_board = 5\n"
                                  "[[npcs]]\nname = 'a'\n[[npcs]]\nname = 'b'\n");
    f.write("config/Config.local.toml", "[board]\nadmin_board = 3 # local\n");
    const auto settings = ReadReoservSettings(f.path().string());
    EXPECT_EQ(settings.files, (std::vector<std::string>{"config/Config.toml", "config/Config.local.toml"}));
    const TomlSetting* board = settings.find("board.admin_board");
    ASSERT_NE(board, nullptr);
    EXPECT_EQ(board->kind, TomlSetting::Kind::Integer);
    EXPECT_EQ(board->integer, 3);
    EXPECT_EQ(board->file, "config/Config.local.toml");
    EXPECT_EQ(settings.find("server.port")->text, "8078");
    EXPECT_EQ(settings.find("server.max_players")->file, "config/Config.toml");
    const TomlSetting* npcs = settings.find("npcs");
    ASSERT_NE(npcs, nullptr);
    EXPECT_EQ(npcs->kind, TomlSetting::Kind::Array);
    EXPECT_EQ(settings.find("npcs.name"), nullptr);
}

TEST(TomlSettings, WhatTomlAllowsIsRead)
{
    Folder f;
    f.write("config/Config.toml", "a.b.c = 1\nflags = [1, 2,\n  3, ] # trailing comma\n"
                                  "point = { x = 1, y = -2.5 }\ntext = \"\"\"\nline one\\\n   two\"\"\"\n"
                                  "raw = '''C:\\path'''\nwhen = 1979-05-27 07:32:00Z\nok = true\n");
    const auto settings = ReadReoservSettings(f.path().string());
    EXPECT_EQ(settings.find("a.b.c")->integer, 1);
    EXPECT_EQ(settings.find("flags")->kind, TomlSetting::Kind::Array);
    EXPECT_EQ(settings.find("point.x")->integer, 1);
    EXPECT_DOUBLE_EQ(settings.find("point.y")->number, -2.5);
    EXPECT_EQ(settings.find("text")->text, "line onetwo");
    EXPECT_EQ(settings.find("raw")->text, "C:\\path");
    EXPECT_EQ(settings.find("when")->kind, TomlSetting::Kind::DateTime);
    EXPECT_TRUE(settings.find("ok")->boolean);
}

TEST(TomlSettings, ADocumentThatIsNotTomlNamesItsFileAndLine)
{
    Folder f;
    f.write("config/Config.toml", "[board]\nadmin_board = \n");
    try {
        ReadReoservSettings(f.path().string());
        FAIL() << "read";
    } catch (const ConfigError& e) {
        EXPECT_EQ(std::string(e.what()).rfind("config/Config.toml: line 2, column", 0), 0U) << e.what();
    }
    f.write("config/Config.toml", "a = 1\na = 2\n");
    EXPECT_THROW(ReadReoservSettings(f.path().string()), ConfigError);
    f.write("config/Config.toml", "name = \"\xFF\"\n");
    EXPECT_THROW(ReadReoservSettings(f.path().string()), ConfigError);
}

TEST(TomlSettings, NoFilesNoSettings)
{
    Folder f;
    const auto settings = ReadReoservSettings(f.path().string());
    EXPECT_TRUE(settings.files.empty());
    EXPECT_TRUE(settings.values.empty());
}

// A source folder whose name the narrow (ANSI) encoding cannot hold: the paths are std::filesystem::path throughout.
TEST(EoservConfig, AFolderWithANonAsciiNameIsRead)
{
    Folder f;
    const std::filesystem::path folder = f.path() / std::filesystem::path(u8"сервер");
    std::filesystem::create_directories(folder / "config");
    std::ofstream(folder / "config.ini", std::ios::binary) << "INCLUDE = ./config/server.ini\nServerName = main\n";
    std::ofstream(folder / "config" / "server.ini", std::ios::binary) << "PasswordSalt = s\n";
    const EoservConfig config = ReadEoservConfig(folder);
    EXPECT_EQ(*config.get("ServerName"), "main");
    EXPECT_EQ(*config.get("PasswordSalt"), "s");
    EXPECT_EQ(config.files(), (std::vector<std::string>{"config.ini", "config/server.ini"}));

    std::filesystem::create_directories(folder / "reoserv" / "config");
    std::ofstream(folder / "reoserv" / "config" / "Config.toml", std::ios::binary) << "[server]\nport = 9000\n";
    const auto settings = ReadReoservSettings(folder / "reoserv");
    ASSERT_NE(settings.find("server.port"), nullptr);
    EXPECT_EQ(settings.find("server.port")->integer, 9000);
}

} // namespace
