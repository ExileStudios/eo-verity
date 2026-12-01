// The import tests' source databases: the stored password, the MySQL literals, and a built source's drawn values,
// pinned (the import goldens were recorded from them).
#include "Flow.h"
#include "ImportSource.h"

#include "verity/tools/Fingerprint.h"
#include "verity/tools/Text.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace verity::flows;

Cell Text(std::string bytes)
{
    Cell cell;
    cell.type = Cell::Type::Text;
    cell.bytes = std::move(bytes);
    return cell;
}

TEST(ImportSource, ThePasswordIsStoredAsEoservStoresIt)
{
    EXPECT_EQ(importsource::EoservValue("alice", "Secret#1"),
              "4042f56dd9c783caa0386583c42529e574b21014b5f4d6fe93d6bc08affa7caa");
}

TEST(ImportSource, LiteralsAreMysqlsWithTheirEscapes)
{
    Cell number;
    number.type = Cell::Type::Integer;
    number.integer = -42;
    EXPECT_EQ(importsource::Literal(Cell{}), "NULL");
    EXPECT_EQ(importsource::Literal(number), "-42");
    EXPECT_EQ(importsource::Literal(Text("it's a\\b\r\nc")), "'it\\'s a\\\\b\\r\\nc'");
    EXPECT_EQ(importsource::Literal(Text("")), "''");
}

TEST(ImportSource, ASourceHoldsTheSeededRowsForItsSchema)
{
    const fs::path folder = fs::temp_directory_path() / "verity-importsource-test";
    fs::create_directories(folder);
    const fs::path sdb = folder / "eoserv-0.5.2.sdb";
    importsource::Build(VERITY_SOURCE_ROOT, sdb, "eoserv-0.5.2");
    {
        Database db(sdb, Database::Mode::ReadOnly);
        const auto accounts = db.Rows("SELECT username, computer, lastip FROM accounts");
        ASSERT_EQ(accounts.size(), 5U);
        EXPECT_EQ(accounts[0].cells[1], Text("PC-369"));
        EXPECT_EQ(accounts[1].cells[1], Text("PC-289"));
        EXPECT_EQ(accounts[1].cells[2], Cell{});
        EXPECT_EQ(accounts[4].cells[1], Text("PC-684"));
        const auto hero = db.Rows("SELECT paperdoll, karma FROM characters WHERE name = 'hero'");
        ASSERT_EQ(hero.size(), 1U);
        EXPECT_EQ(hero[0].cells[0], Text("189,1,179,186,225,106,21,226,159,97,284,190,170,32,60,"));
        EXPECT_EQ(hero[0].cells[1].integer, 1118);
        // 0.5.2 has neither 0.5.3's quest columns nor 0.7.0's
        const auto columns = db.Columns("characters");
        EXPECT_EQ(std::find(columns.begin(), columns.end(), "quest"), columns.end());
        EXPECT_EQ(columns.back(), "guild_rank");
    }
    std::error_code ignored;
    fs::remove_all(folder, ignored);
}

TEST(ImportSource, TheCsvFolderHoldsThePinnedBytesPerTable)
{
    const fs::path folder = fs::temp_directory_path() / "verity-importsource-csv-test";
    importsource::CsvFolder(VERITY_SOURCE_ROOT, folder);
    const std::vector<std::pair<std::string, std::string>> pinned = {
        {"accounts.csv", "0f15a8e8ccc384065a47936683811af8ef46b551f2fa650641325dc71aff6e82"},
        {"bans.csv", "a32ac0cdd6063b71113d0dbf0a53df9c0202b35d95745ff44f23854b53132bd5"},
        {"characters.csv", "b7b68699596b0e320dbff28f526c76cd04a783b3cd0e5990f38e34666df8a0ad"},
        // a table with no rows: the byte order mark alone
        {"command_audit.csv", "f1945cd6c19e56b3c1c78943ef5ec18116907a4ca1efc40a57d48ab1db7adfc5"},
        {"guilds.csv", "c462626f43772a28deeade4d3fc8c655e874204501061ade8c0b37b32f2d76d9"},
        {"reports.csv", "a0f1a155fd335bfd3c0f2b36526a1847b27e3597cbef11ed99bfe049e1ef4354"},
    };
    std::vector<std::string> written;
    for (const auto& entry : fs::directory_iterator(folder)) {
        written.push_back(entry.path().filename().string());
    }
    std::sort(written.begin(), written.end());
    ASSERT_EQ(written.size(), pinned.size());
    for (std::size_t i = 0; i < pinned.size(); ++i) {
        EXPECT_EQ(written[i], pinned[i].first);
        EXPECT_EQ(verity::tools::Sha256Hex(verity::tools::ReadFile(folder / pinned[i].first)), pinned[i].second)
            << pinned[i].first;
    }
    std::error_code ignored;
    fs::remove_all(folder, ignored);
}

TEST(ImportSource, AnUnknownSchemaIsRefused)
{
    EXPECT_THROW(importsource::Build(VERITY_SOURCE_ROOT, fs::temp_directory_path() / "verity-unused.sdb", "eoserv-9"),
                 FlowError);
}

} // namespace
