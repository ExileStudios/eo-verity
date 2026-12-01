// ADAPTATIONS.md A-VERSIONS: [game] clients, the verdict on an init packet's version, its raw replies, and the
// mixed server's pub-part check.
#include "versions/Versions.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using verity::versions::BuildRefusal;
using verity::versions::CheckPubParts;
using verity::versions::ClientSet;
using verity::versions::Judge;
using verity::versions::Protocol;
using verity::versions::Verdict;

const ClientSet kDefault{};
const ClientSet kOnly03{false, true};
const ClientSet kMixed{true, true};

std::string bytes(std::initializer_list<int> values)
{
    std::string out;
    for (const int v : values) {
        out += static_cast<char>(v);
    }
    return out;
}

} // namespace

TEST(Versions, ParseAndDescribe)
{
    EXPECT_EQ(verity::versions::ParseClients("0.0.28", "w"), kDefault);
    EXPECT_EQ(verity::versions::ParseClients(" 0.3.29 ", "w"), kOnly03);
    EXPECT_EQ(verity::versions::ParseClients("0.3.29, 0.0.28", "w"), kMixed);
    EXPECT_THROW(verity::versions::ParseClients("0.0.28,", "w"), std::runtime_error);
    EXPECT_THROW(verity::versions::ParseClients("0.3", "w"), std::runtime_error);
    EXPECT_EQ(verity::versions::Describe(kDefault), "0.0.28");
    EXPECT_EQ(verity::versions::Describe(kOnly03), "0.3.29");
    EXPECT_EQ(verity::versions::Describe(kMixed), "0.0.28, 0.3.29");
}

// The default is 1.0.0's for every client but a 0.3 one: the original's check decides (it accepts 0.4.60 and 0.2.29,
// and sends reply 1 to 0.1.0 and 1.0.0); a 0.3 client of any patch gets reply 20 naming 0.
TEST(Versions, TheDefaultServesThe0028Client)
{
    for (const auto& [major, minor, patch] : std::vector<std::tuple<int, int, int>>{{0, 0, 0},
                                                                                    {0, 0, 27},
                                                                                    {0, 0, 28},
                                                                                    {0, 0, 200},
                                                                                    {0, 1, 0},
                                                                                    {0, 2, 29},
                                                                                    {0, 4, 60},
                                                                                    {1, 0, 0},
                                                                                    {10, 0, 28}}) {
        const Verdict v = Judge(kDefault, major, minor, patch);
        EXPECT_EQ(v.kind, Verdict::Kind::Original) << major << "." << minor << "." << patch;
        EXPECT_EQ(v.protocol, Protocol::V0028);
    }
    for (const int patch : {0, 28, 29, 30}) {
        const Verdict v = Judge(kDefault, 0, 3, patch);
        EXPECT_EQ(v.kind, Verdict::Kind::Protocol) << patch;
        EXPECT_EQ(v.protocol, Protocol::V0028);
    }
}

TEST(Versions, A03ServerServesThe0329Client)
{
    Verdict v = Judge(kOnly03, 0, 3, 29);
    EXPECT_EQ(v.kind, Verdict::Kind::Original);
    EXPECT_EQ(v.protocol, Protocol::V0329);
    EXPECT_EQ(Judge(kOnly03, 0, 3, 30).kind, Verdict::Kind::Original);
    for (const auto& [minor, patch] : std::vector<std::pair<int, int>>{{0, 28}, {3, 28}, {3, 0}}) {
        v = Judge(kOnly03, 0, minor, patch);
        EXPECT_EQ(v.kind, Verdict::Kind::Version) << minor << "." << patch;
        EXPECT_EQ(std::tie(v.major, v.minor, v.patch), std::make_tuple(0, 3, 29));
    }
    v = Judge(kOnly03, 0, 2, 0);
    EXPECT_EQ(v.kind, Verdict::Kind::Protocol);
    EXPECT_EQ(v.protocol, Protocol::V0329);
}

TEST(Versions, AMixedServerServesBoth)
{
    EXPECT_EQ(Judge(kMixed, 0, 0, 28).protocol, Protocol::V0028);
    EXPECT_EQ(Judge(kMixed, 0, 0, 28).kind, Verdict::Kind::Original);
    EXPECT_EQ(Judge(kMixed, 0, 0, 27).kind, Verdict::Kind::Original); // the original's own reply 1
    EXPECT_EQ(Judge(kMixed, 0, 3, 29).protocol, Protocol::V0329);
    EXPECT_EQ(Judge(kMixed, 0, 3, 29).kind, Verdict::Kind::Original);
    EXPECT_EQ(Judge(kMixed, 0, 3, 5).kind, Verdict::Kind::Version);
    EXPECT_EQ(Judge(kMixed, 0, 4, 60).kind, Verdict::Kind::Original); // as 1.0.0: the original's check
    EXPECT_EQ(Judge(kMixed, 0, 4, 60).protocol, Protocol::V0028);
    EXPECT_EQ(Judge(kOnly03, 0, 4, 60).kind, Verdict::Kind::Protocol);
}

// The raw replies, as the original builds its init replies: the length (2 EO digits), 255 255, the code, the values.
TEST(Versions, TheRawReplies)
{
    EXPECT_EQ(BuildRefusal(Judge(kDefault, 0, 3, 29)), bytes({5, 254, 255, 255, 20, 1}));
    EXPECT_EQ(BuildRefusal(Judge(kOnly03, 0, 2, 0)), bytes({5, 254, 255, 255, 20, 4}));
    EXPECT_EQ(BuildRefusal(Judge(kOnly03, 0, 0, 28)), bytes({7, 254, 255, 255, 1, 1, 4, 30}));
    EXPECT_EQ(BuildRefusal(Judge(kDefault, 0, 0, 28)), "");
}

namespace {

class PubFolder : public ::testing::Test {
protected:
    void SetUp() override
    {
        folder_ = std::filesystem::temp_directory_path() /
                  ("verity_pub_" + std::string(::testing::UnitTest::GetInstance()->current_test_info()->name()));
        std::filesystem::remove_all(folder_);
        std::filesystem::create_directories(folder_);
    }
    void TearDown() override { std::filesystem::remove_all(folder_); }

    // A part file: the header (its count only on part 1), then `records` records made by `record`.
    void write(const std::string& name, const char* magic, int total, int records,
               const std::function<std::string(int)>& record)
    {
        std::string data = magic;
        data += bytes({1, 1, 1, 1, total % 253 + 1, total / 253 + 1, 1});
        for (int i = 0; i < records; ++i) {
            data += record(i);
        }
        std::ofstream(folder_ / name, std::ios::binary) << data;
    }

    static std::string item(int) { return bytes({4}) + "abc" + std::string(58, '\x01'); }
    static std::string npc(int) { return bytes({3}) + "ab" + std::string(39, '\x01'); }
    static std::string spell(int) { return bytes({3, 2}) + "ab" + "c" + std::string(51, '\x01'); }
    static std::string cls(int) { return bytes({2}) + "a" + std::string(14, '\x01'); }

    std::filesystem::path folder_;
};

} // namespace

TEST_F(PubFolder, The0028PubStudioFilesPass)
{
    write("dat001.eif", "EIF", 1000, 900, item);
    write("dat002.eif", "EIF", 0, 100, item);
    write("dtn001.enf", "ENF", 12, 12, npc);
    write("dsl001.esf", "ESF", 901, 900, spell);
    write("dsl002.esf", "ESF", 0, 1, spell);
    write("dat001.ecf", "ECF", 251, 250, cls);
    write("dat002.ecf", "ECF", 0, 1, cls);
    EXPECT_EQ(CheckPubParts(folder_), std::vector<std::string>{});
}

TEST_F(PubFolder, AnEmptyFolderPasses)
{
    EXPECT_EQ(CheckPubParts(folder_), std::vector<std::string>{});
}

// The 0.3 Pub Studio writes parts of any size; the 0.0.28 client would read 900 records from the first.
TEST_F(PubFolder, A03PubStudioPartFails)
{
    write("dat001.eif", "EIF", 1000, 500, item);
    write("dat002.eif", "EIF", 0, 500, item);
    const auto problems = CheckPubParts(folder_);
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_NE(problems[0].find("dat001.eif: 500 records"), std::string::npos) << problems[0];
}

TEST_F(PubFolder, OnePartOverTheLimitFails)
{
    write("dat001.ecf", "ECF", 300, 300, cls);
    const auto problems = CheckPubParts(folder_);
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_NE(problems[0].find("dat001.ecf: 300 records"), std::string::npos) << problems[0];
}

TEST_F(PubFolder, MissingRecordsAndCutRecordsFail)
{
    write("dtn001.enf", "ENF", 20, 10, npc);
    write("dsl001.esf", "ESF", 2, 1, spell);
    {
        // NOLINTNEXTLINE(bugprone-signed-bitwise): MSVC's std::ios::openmode is a plain int; the flags are positive
        std::ofstream(folder_ / "dsl001.esf", std::ios::binary | std::ios::app) << bytes({3, 2}) << "ab";
    }
    const auto problems = CheckPubParts(folder_);
    ASSERT_EQ(problems.size(), 2U);
    EXPECT_NE(problems[0].find("dtn001.enf: the header counts 20 records, the parts hold 10"), std::string::npos)
        << problems[0];
    EXPECT_NE(problems[1].find("dsl001.esf: record 2 runs past the end of the file"), std::string::npos) << problems[1];
}
