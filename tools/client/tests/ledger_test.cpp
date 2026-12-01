// verity-clientdev ledger: the game tree against its archive, by adaptations.json and ADAPTATIONS.md's rows.
#include "ClientLedger.h"

#include "test_folder.h"

#include "verity/tools/Process.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace verity::clientdev::ledger;

constexpr const char* kOriginal = "int main()\r\n{\r\n    return 0;\r\n}\r\n";
constexpr const char* kPorted = "int main()\n{\n    return 1;\n}\n";

class ClientDevLedger : public ::testing::Test {
protected:
    ClientDevLedger()
    {
        fs::create_directories(repo() / "client" / "game");
        fs::create_directories(repo() / "docs" / "client");
        folder_.write("archive/Unit.cpp", kOriginal);
    }

    fs::path archive() const { return folder_.path() / "archive"; }
    fs::path repo() const { return folder_.path() / "repo"; }

    void port(const std::string& text) const { folder_.write("repo/client/game/Unit.cpp", text); }

    static std::string EntryJson(const std::string& id = "A001", const std::string& file = "Unit.cpp")
    {
        return "{\"id\": \"" + id + "\", \"file\": \"" + file + "\", \"removed_sha256\": \"" +
               Digest({"    return 0;"}) + "\", \"added_sha256\": \"" + Digest({"    return 1;"}) + "\"}";
    }

    void ledger(const std::vector<std::string>& entries, const std::string& tree = "game") const
    {
        std::string list;
        for (const std::string& entry : entries) {
            list += (list.empty() ? "" : ", ") + entry;
        }
        folder_.write("repo/client/" + tree + "/adaptations.json", "{\"hunks\": [" + list + "]}");
    }

    void doc(const std::vector<std::string>& ids) const
    {
        std::string rows;
        for (const std::string& id : ids) {
            rows += "| " + id + " | Unit.cpp | x | y | z |\n";
        }
        folder_.write("repo/docs/client/ADAPTATIONS.md", rows);
    }

    std::vector<std::string> check(const std::string& tree = "client/game") const
    {
        return Check(archive(), repo(), tree);
    }

    bool gitAddUnit() const
    {
        const auto git = [&](const std::vector<std::string>& args) {
            std::vector<std::string> command = {"git", "-C", repo().string()};
            command.insert(command.end(), args.begin(), args.end());
            return verity::tools::CaptureProcess(command).code == 0;
        };
        return git({"init", "-q"}) && git({"add", (repo() / "client" / "game" / "Unit.cpp").string()});
    }

    static bool Any(const std::vector<std::string>& errors, const std::string& a, const std::string& b = {})
    {
        return std::any_of(errors.begin(), errors.end(), [&](const std::string& error) {
            return error.find(a) != std::string::npos && error.find(b) != std::string::npos;
        });
    }

    verity::tools::test::Folder folder_;
};

TEST_F(ClientDevLedger, IdenticalCopyPassesLineEndingsIgnored)
{
    std::string unix = kOriginal;
    std::erase(unix, '\r');
    port(unix);
    EXPECT_EQ(check(), std::vector<std::string>{});
}

TEST_F(ClientDevLedger, UnrecordedHunkFails)
{
    port(kPorted);
    const auto errors = check();
    ASSERT_EQ(errors.size(), 1U);
    EXPECT_TRUE(Any(errors, "unrecorded hunk")) << errors[0];
}

TEST_F(ClientDevLedger, RecordedAndDocumentedHunkPasses)
{
    port(kPorted);
    ledger({EntryJson()});
    doc({"A001"});
    EXPECT_EQ(check(), std::vector<std::string>{});
}

TEST_F(ClientDevLedger, RecordedButUndocumentedHunkFails)
{
    port(kPorted);
    ledger({EntryJson()});
    doc({});
    EXPECT_TRUE(Any(check(), "no row"));
}

TEST_F(ClientDevLedger, StaleEntryFails)
{
    port(kOriginal);
    ledger({EntryJson()});
    doc({"A001"});
    EXPECT_TRUE(Any(check(), "stale"));
}

TEST_F(ClientDevLedger, ACountThatDiffersFails)
{
    folder_.write("archive/Unit.cpp", std::string(kOriginal) + "    return 0;\r\nx\r\n");
    port("int main()\n{\n    return 1;\n}\n    return 1;\nx\n");
    ledger({EntryJson()});
    doc({"A001"});
    EXPECT_TRUE(Any(check(), "occurs 2 times, the ledger says 1"));
}

TEST_F(ClientDevLedger, LedgerSpellingMustMatchGitCase)
{
    // The committed file is Unit.cpp; an entry spelled UNIT.cpp fails even where the file system ignores case.
    port(kPorted);
    ASSERT_TRUE(gitAddUnit());
    ledger({EntryJson("A001", "UNIT.cpp")});
    doc({"A001"});
    const auto errors = check();
    EXPECT_TRUE(Any(errors, "Unit.cpp", "unrecorded hunk"));
    EXPECT_TRUE(Any(errors, "UNIT.cpp", "stale"));
}

TEST_F(ClientDevLedger, ArchiveOriginalFoundIgnoringCase)
{
    fs::rename(archive() / "Unit.cpp", archive() / "unit.tmp");
    fs::rename(archive() / "unit.tmp", archive() / "UNIT.cpp");
    port(kPorted);
    ASSERT_TRUE(gitAddUnit());
    ledger({EntryJson()});
    doc({"A001"});
    EXPECT_EQ(check(), std::vector<std::string>{});
}

TEST_F(ClientDevLedger, FileWithoutOriginalFails)
{
    folder_.write("repo/client/game/New.cpp", "x\n");
    EXPECT_TRUE(Any(check(), "no archive original"));
}

TEST_F(ClientDevLedger, EachTreeHasItsOwnLedger)
{
    // The 0.3.29K tree is checked against its own archive with its own adaptations.json; the shared doc's ids.
    folder_.write("repo/client/game-0.3.29k/Unit.cpp", kPorted);
    port(kOriginal);
    doc({"A001"});
    EXPECT_TRUE(Any(check("client/game-0.3.29k"), "unrecorded hunk"));
    ledger({EntryJson()}, "game-0.3.29k");
    EXPECT_EQ(check("client/game-0.3.29k"), std::vector<std::string>{});
    // The 0.0.28 tree's ledger is untouched by it: its copy is identical, so it has no hunk.
    EXPECT_EQ(check(), std::vector<std::string>{});
}

TEST_F(ClientDevLedger, RecordWritesTheEntriesSortedAndCounted)
{
    port(kPorted);
    doc({"A001"});
    std::string printed;
    EXPECT_EQ(
        Record(archive(), repo(), "A001=Unit.cpp", "client/game", [&](std::string_view text) { printed += text; }), 0);
    EXPECT_EQ(printed, "ledger: 1 hunk entries recorded under A001\n");
    EXPECT_EQ(check(), std::vector<std::string>{});
    std::ifstream in(repo() / "client" / "game" / "adaptations.json", std::ios::binary);
    const std::string written((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(written, "{\n  \"hunks\": [\n    {\n      \"id\": \"A001\",\n      \"file\": \"Unit.cpp\",\n"
                       "      \"removed_sha256\": \"" +
                           Digest({"    return 0;"}) + "\",\n      \"added_sha256\": \"" + Digest({"    return 1;"}) +
                           "\",\n      \"count\": 1\n    }\n  ]\n}\n");
    EXPECT_EQ(Record(archive(), repo(), "B1=Unit.cpp", "client/game", [](std::string_view) {}), 2);
    EXPECT_EQ(Record(archive(), repo(), "A001=", "client/game", [](std::string_view) {}), 2);
}

} // namespace
