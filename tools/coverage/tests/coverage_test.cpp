#include "ReplayCoverage.h"

#include "test_folder.h"
#include "verity/tools/EoNumber.h"
#include "verity/tools/EoPacket.h"
#include "verity/tools/Text.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace verity::coverage;
using verity::tools::test::Folder;
using Keys = std::set<std::string>;
using Rows = std::vector<std::string>;

constexpr int kMultiple = 6;

std::string Hex(const std::string& bytes)
{
    std::string out;
    for (const char c : bytes) {
        char two[3];
        std::snprintf(two, sizeof two, "%02x", static_cast<unsigned char>(c));
        out += two;
    }
    return out;
}

std::string Framed(const std::string& packet)
{
    return verity::tools::EncodeEoNumber(packet.size(), 2) + packet;
}

// Trace lines, each a JSON object.
std::string Connect(int sock, const std::string& addr = "127.0.0.1")
{
    return R"({"ev":"connect","sock":)" + std::to_string(sock) + R"(,"addr":")" + addr + "\"}\n";
}
std::string InitReply(int sock, int multiple = kMultiple)
{
    const std::string reply = std::string("\xff\xff\x01\x02\x03\x04", 6) + static_cast<char>(multiple) + "\x05";
    return R"({"ev":"out","sock":)" + std::to_string(sock) + R"(,"ms":0,"hex":")" + Hex(Framed(reply)) + "\"}\n";
}
// A client packet: action, family, the sequence byte, then `data`, scrambled as the client sends it.
std::string ClientSends(int sock, double ms, int family, int action, const std::string& data)
{
    const std::string plain = std::string{static_cast<char>(action), static_cast<char>(family), '\x01'} + data;
    const std::string wire = verity::tools::FlipEoBytes(verity::tools::InterleaveEo(kMultiple, plain));
    return R"({"ev":"in","sock":)" + std::to_string(sock) + ",\"ms\":" + std::to_string(ms) + R"(,"hex":")" +
           Hex(Framed(wire)) + "\"}\n";
}

Names TheNames()
{
    Names n;
    n.families = {{4, "OP_MOVE"}, {9, "OP_TALK"}, {17, "OP_ATTACK"}};
    n.actions = {{1, "AC_REQUEST"}, {2, "AC_REPORT"}, {3, "AC_PLAYER"}};
    n.queries = {{7, "DbQueryType_Login"}};
    return n;
}

TEST(CoverageEnum, NamesByValueTheLastNameWins)
{
    const std::string header = "enum { OP_A = 1, OP_B = 2,\n  OP_C = 2, XOP_D = 3, OP_E= 4, OP_ = 5, OP_F = x };";
    EXPECT_EQ(ReadEnum(header, "OP_"), (EnumNames{{1, "OP_A"}, {2, "OP_C"}}));
}

TEST(CoverageRows, TheTableKeysUpToTheirCell)
{
    const std::string features = "| H:OP_TALK:AC_REPORT | a |\r\n| C:#kill/#kills | b |\n|  T:No | c |\n"
                                 "| X:no | d |\n| D:DbQueryType_Login  | two spaces |\n| L: |\n| L:Init|\n";
    EXPECT_EQ(FeatureRows(features), (Rows{"H:OP_TALK:AC_REPORT", "C:#kill/#kills", "D:DbQueryType_Login "}));
}

TEST(CoverageStatus, ReadAndWrittenInKeyOrder)
{
    const Statuses s = ReadStatuses("# header\nb\treplay:r1\na\tdone\textra\n\n");
    EXPECT_EQ(s, (Statuses{{"a", "done\textra"}, {"b", "replay:r1"}}));
    EXPECT_EQ(WriteStatuses(s), "# key<TAB>status. Keys come from FEATURES.md. Missing key = untested.\n"
                                "a\tdone\textra\nb\treplay:r1\n");
    EXPECT_THROW((void)ReadStatuses("no tab here\n"), std::runtime_error);
}

TEST(CoveragePackets, DecodedWithTheMultipleOfTheirConnection)
{
    const std::string trace = Connect(3) + InitReply(3) + ClientSends(3, 10, 9, 2, "#kill bob\xffrest") +
                              ClientSends(5, 11, 9, 2, "no init on this socket") + Connect(3) +
                              ClientSends(3, 12, 9, 2, "the connection is new: no multiple yet");
    const std::vector<ClientPacket> packets = ClientPackets(trace);
    ASSERT_EQ(packets.size(), 1U);
    EXPECT_EQ(packets[0].family, 9);
    EXPECT_EQ(packets[0].action, 2);
    EXPECT_EQ(packets[0].data, "#kill bob\xffrest");
    EXPECT_EQ(packets[0].socket, 3);
    EXPECT_EQ(packets[0].ms, 10);
}

TEST(CoveragePackets, AnInitReplyWithMultipleZeroDecodesNothing)
{
    EXPECT_TRUE(ClientPackets(Connect(1) + InitReply(1, 0) + ClientSends(1, 1, 9, 2, "x")).empty());
}

TEST(CoverageReached, HandlersCommandsAndEvents)
{
    const Folder f;
    const std::string trace = Connect(3, "10.0.0.2") + InitReply(3) + ClientSends(3, 0, 9, 2, "#KILLS now") +
                              ClientSends(3, 100, 4, 1, "") + ClientSends(3, 350, 4, 1, "") +
                              R"({"ev":"dbresult","query_type":7})"
                              "\n"
                              R"({"ev":"tick","rng":[1]})"
                              "\n"
                              R"({"ev":"mapload"})"
                              "\n"
                              R"({"ev":"out","sock":3,"hex":")" +
                              Hex(std::string("\x00\x00", 2) + verity::tools::FlipEoBytes("r\x0e#")) + "\"}\n";
    const auto path = f.write("runs/r/full_trace.jsonl", trace);
    const Rows rows{"H:OP_TALK:AC_REQUEST+AC_REPORT",
                    "H:OP_MOVE:(any)",
                    "H:OP_ATTACK:(any)",
                    "C:#kill/ #Kills ",
                    "D:DbQueryType_Login",
                    "L:Startup",
                    "L:Init",
                    "L:Disconnect",
                    "T:Npc_Tick",
                    "T:Game_Tick",
                    "T:Logins_Tick",
                    "T:Players_Tick",
                    "L:Shutdown",
                    "L:ChatLog",
                    "T:Door_Tick"};
    EXPECT_EQ(Reached(path, rows, TheNames()),
              (Keys{"C:#kill/ #Kills ", "D:DbQueryType_Login", "H:OP_MOVE:(any)", "H:OP_TALK:AC_REQUEST+AC_REPORT",
                    "L:Init", "L:Shutdown", "L:Startup", "T:Logins_Tick", "T:Npc_Tick", "T:Players_Tick"}));
}

TEST(CoverageReached, TheRunFolderSessionsAndLogs)
{
    const Folder f;
    const auto path = f.write("full_trace.jsonl", Connect(1));
    const Rows rows{"T:Door_Tick", "T:Chest_Tick", "T:Wedding_Tick", "L:ChatLog", "T:Status_Tick"};
    EXPECT_EQ(Reached(path, rows, TheNames()), Keys{});
    f.write("s2x_chest_door_board_jukebox.jsonl", "");
    f.write("sx_marriage_wedding.jsonl", ""); // no digit after the s
    f.write("server_logs/chat_2024.log", "");
    f.write("server_logs/server.ini_used", "");
    EXPECT_EQ(Reached(path, rows, TheNames()), (Keys{"L:ChatLog", "T:Chest_Tick", "T:Door_Tick"}));
    f.write("endl_server_at_end.tsv", "");
    EXPECT_EQ(Reached(path, rows, TheNames()).count("T:Status_Tick"), 1U);
}

TEST(CoverageOptions, RunsOracleAndReport)
{
    const Options o = ParseOptions({"--report", "a", "--oracle", "/o", "b"}, "/r/repo");
    EXPECT_TRUE(o.report);
    EXPECT_EQ(o.oracle, std::filesystem::path("/o"));
    EXPECT_EQ(o.runs, (Rows{"a", "b"}));
    EXPECT_EQ(ParseOptions({"x"}, "/r/repo").oracle, std::filesystem::path("/r/oracle-out"));
    EXPECT_EQ(ParseOptions({"--oracle=/p", "--", "--x"}, "/r").runs, Rows{"--x"});
    EXPECT_THROW((void)ParseOptions({}, "/r"), std::invalid_argument);
    EXPECT_THROW((void)ParseOptions({"--bogus", "a"}, "/r"), std::invalid_argument);
    EXPECT_THROW((void)ParseOptions({"a", "--oracle"}, "/r"), std::invalid_argument);
    EXPECT_TRUE(ParseOptions({"--help"}, "/r").help);
}

TEST(CoverageCover, TheFirstRunNamedMarksARowAndMarkedRowsKeepTheirs)
{
    const Folder f;
    const auto repo = f.path() / "repo";
    f.write("repo/server/src/game/Playercommand.h", "OP_TALK = 9,\nOP_MOVE = 4,");
    f.write("repo/server/src/game/Packets.h", "AC_REPORT = 2,");
    f.write("repo/server/src/game/Mysqltask.h", "DbQueryType_Login = 7,");
    f.write("repo/docs/server/FEATURES.md", "| H:OP_TALK:AC_REPORT | x |\n| L:Init | x |\n| L:Startup | x |\n"
                                            "| H:OP_MOVE:(any) | x |\n");
    f.write("repo/docs/server/features_status.tsv", "# old header\nL:Init\tmanual\n");
    f.write("oracle-out/runs/r1/full_trace.jsonl", Connect(1) + InitReply(1) + ClientSends(1, 0, 9, 2, "hi"));
    f.write("oracle-out/runs/r2/full_trace.jsonl", Connect(1) + InitReply(1) + ClientSends(1, 0, 9, 2, "") +
                                                       R"({"ev":"mapload"})"
                                                       "\n");
    Options o = ParseOptions({"r1", "r2"}, repo);
    o.report = true;
    EXPECT_EQ(Cover(o, repo), "r1: +1\n  H:OP_TALK:AC_REPORT\nr2: +1\n  L:Startup\nnot reached: 1 of 4\n"
                              "  H:OP_MOVE:(any)\n");
    o.report = false;
    EXPECT_EQ(Cover(o, repo), "3 of 4 rows have a status\n");
    EXPECT_EQ(verity::tools::ReadFile(repo / "docs/server/features_status.tsv"),
              "# key<TAB>status. Keys come from FEATURES.md. Missing key = untested.\n"
              "H:OP_TALK:AC_REPORT\treplay:r1\nL:Init\tmanual\nL:Startup\treplay:r2\n");
}

} // namespace
