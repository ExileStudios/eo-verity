#include "Inventory.h"

#include "verity/tools/Text.h"

#include "test_folder.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using verity::inventory::Source;
using verity::tools::test::Folder;

constexpr const char* kPackets =
    "// Packets\r\n"
    "bool Packets::Player_HandlePacket(int family, int action)\r\n"
    "{\r\n"
    "    // .. the walk\r\n"
    "    if (family == OP_WALK)\r\n"
    "    {\r\n"
    "        // . a step\r\n"
    "        if (action == AC_PLAYER || action == AC_SPEC)\r\n"
    "        {\r\n"
    "        }\r\n"
    "    }\r\n"
    "    // the ping\r\n"
    "    if (family == OP_PING)\r\n"
    "    {\r\n"
    "    }\r\n"
    "    if (family == OP_ITEM && action == AC_USE)\r\n"
    "    {\r\n"
    "    }\r\n"
    "}\r\n"
    "void Packets::Chat(String data)\r\n"
    "{\r\n"
    "    // .. warps a player\r\n"
    "    if (data[2] == 'w' || data[2] == 'W' && admin > 1)\r\n"
    "    if (data == \"#find\" || data == \"#nowall\")\r\n"
    "    // the result\r\n"
    "    if (query_result->query_type == DbQueryType_Login)\r\n"
    "    query = \"UPDATE endl_accounts SET \"\r\n"
    "        \"banned = 1, lastvisit = '' WHERE account = 'x'\";\r\n"
    "    q->SQL->Add(\"SELECT account, password as pw FROM endl_accounts\"); "
    "q->SQL->Add(\"SELECT * FROM endl_star\");\r\n"
    "    save_query = save_query + \", level = \" + IntToStr(level);\r\n"
    "    x = Db_GetString(\"realname\") + Db_GetInt(\"level\");\r\n"
    "    Log(\"./logs/chat.log\"); Load(\".\\\\pub\\\\dat001.eif\"); Load(\"nothing\");\r\n"
    "    TForm1* f; TFormX* g; Application->Run(); Sleep(5); StrToIntDef(s, 0);\r\n"
    "}\r\n";

class Inventory : public ::testing::Test {
protected:
    Folder folder;
    void SetUp() override
    {
        folder.write("src/Packets.cpp", kPackets);
        folder.write("src/Packets.h", "#include <vector.h>\r\n// The packets\r\n");
        folder.write("src/Settings.cpp", "ReadIniInt(\"port\", Port); ReadIniString(\"host\", Host);\r\n");
        folder.write("QUIRKS.md", "# Quirks\n\n## One\ntext\n## Two\n");
    }
};

TEST_F(Inventory, HandlersAreTheBranchesOfThePacketDispatch)
{
    const auto handlers = Source(folder.path()).handlers();
    ASSERT_EQ(handlers.size(), 3U);
    EXPECT_EQ(handlers[0].family, "OP_WALK");
    EXPECT_EQ(handlers[0].action, "AC_PLAYER / AC_SPEC");
    EXPECT_EQ(handlers[0].line, 8U);
    EXPECT_EQ(handlers[0].description, "a step");
    EXPECT_EQ(handlers[1].action, "(any)");
    EXPECT_EQ(handlers[1].description, "the ping");
    EXPECT_EQ(handlers[2].action, "AC_USE");
}

TEST_F(Inventory, CommandsAndCallbacksAreFoundWithTheirComments)
{
    const Source source(folder.path());
    const auto commands = source.commands();
    ASSERT_EQ(commands.size(), 2U);
    EXPECT_EQ(commands[0].command, "$w/$W");
    EXPECT_EQ(commands[0].description, "warps a player");
    EXPECT_EQ(commands[1].command, "#find/#nowall");
    const auto callbacks = source.callbacks();
    ASSERT_EQ(callbacks.size(), 1U);
    EXPECT_EQ(callbacks[0].queryType, "DbQueryType_Login");
    EXPECT_EQ(callbacks[0].description, "the result");
}

TEST_F(Inventory, ColumnsComeFromTheStatementsAndTheLabels)
{
    const auto columns = Source(folder.path()).columns();
    EXPECT_EQ(columns.at("endl_accounts"), (std::set<std::string>{"account", "banned", "lastvisit", "password"}));
    EXPECT_EQ(columns.count("endl_star"), 0U); // no plain column: not listed
    EXPECT_EQ(columns.at("(UPDATE builders)"), (std::set<std::string>{"level"}));
    EXPECT_EQ(columns.at("(Db_Get*/FieldByName labels)"), (std::set<std::string>{"level", "realname"}));
}

TEST_F(Inventory, TheOtherSectionsAreMarkdownRows)
{
    const Source source(folder.path());
    EXPECT_EQ(source.section("units"),
              (std::vector<std::string>{"| unit | .cpp lines | .h lines | first comment |", "|---|---:|---:|---|",
                                        "| Packets | 34 | 2 | The packets |", "| Settings | 1 | 0 |  |"}));
    EXPECT_EQ(source.section("config"),
              (std::vector<std::string>{"| key (lower case) | type | field |", "|---|---|---|", "| port | Int | Port |",
                                        "| host | String | Host |"}));
    EXPECT_EQ(source.section("files"),
              (std::vector<std::string>{"| path literal | unit |", "|---|---|", "| ./logs/chat.log | Packets.cpp |",
                                        "| .\\\\pub\\\\dat001.eif | Packets.cpp |"}));
    EXPECT_EQ(source.section("quirks"), (std::vector<std::string>{"- One", "- Two"}));
    const auto borland = source.section("borland");
    EXPECT_EQ(borland[2], "| VCL form/app | 1 | 1 | Packets.cpp |");  // Application->: TForm1 and TFormX are not TForm
    EXPECT_EQ(borland[9], "| SysUtils conv | 1 | 2 | Packets.cpp |"); // IntToStr, and StrToIntDef once
    EXPECT_EQ(borland[12], "| Borland STL headers | 1 | 1 | Packets.h |");
    EXPECT_THROW((void)source.section("nope"), std::runtime_error);
}

} // namespace
