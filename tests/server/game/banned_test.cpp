// ADAPTATIONS.md A-BANKEEP: a permanent ban (a ban-list row with permanent = 1, or an HGM's `$>`) holds for good; a
// timed one still ends when its seconds run out, as in the original. The clock behind Now() is stepped by the test.
#include <gtest/gtest.h>

#include <DBTables.hpp>

#include <filesystem>
#include <memory>
#include <string>

#include "Banned.h"
#include "MainForm.h"
#include "Mysqlcontrols.h"
#include "db/Database.h"

extern const char* const kVeritySqliteSchema;

namespace {

constexpr int kSecondsPerHour = 3600;
constexpr int kSecondsPerMinute = 60;
constexpr int kNoon = 12 * kSecondsPerHour;
// The original's loader gives every ban-list row 750 seconds from the server's start (Banned.cpp).
constexpr int kLoadedBanSeconds = 750;

int clock_seconds = 0; // the stepped clock: seconds after noon on one day

void steppedClock(int& year, int& month, int& day, int& hour, int& min, int& sec, int& msec)
{
    const int now = kNoon + clock_seconds;
    year = 2026;
    month = 11;
    day = 28;
    hour = now / kSecondsPerHour;
    min = now / kSecondsPerMinute % kSecondsPerMinute;
    sec = now % kSecondsPerMinute;
    msec = 0;
}

void exec(const std::string& sql)
{
    TQuery query;
    query.DatabaseName = "endless_db";
    query.SQL->Add(sql.c_str());
    query.ExecSQL();
}

TEST(Banned, APermanentRowHoldsPastTheLoadersSecondsAndATimedOneEnds)
{
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "verity_test_banned.sqlite";
    // NOLINTNEXTLINE(readability-redundant-parentheses): the legacy prelude makes remove(path) a macro on POSIX
    (std::filesystem::remove)(path);
    verity::db::CreateSqliteDatabase(path.string(), kVeritySqliteSchema);
    verity::db::Config config;
    config.sqlitePath = path.string();
    verity::db::SetConfig(config);
    GUI = new TGUI(nullptr);
    GUI->mysql = new TDatabase(GUI);
    GUI->mysql->DatabaseName = "endless_db";
    GUI->mysql->Connected = true;
    GUI->myquery = new TQuery(GUI);
    GUI->myquery->DatabaseName = "endless_db";
    exec("INSERT INTO endl_banlist (bandate,permanent,executor,ipaddress,serial_h,reason) "
         "VALUES (NOW(),1,'hgm','10.1.2.3','permanent','perm-ban by HGM')");
    exec("INSERT INTO endl_banlist (bandate,permanent,executor,ipaddress,serial_h,reason) "
         "VALUES (NOW(),0,'hgm','10.9.9.9','timed','')");

    clock_seconds = 0;
    Sysutils::SetLocalClock(steppedClock);
    Banned bans(new mySQLdb());
    EXPECT_TRUE(bans.IsBanned("10.1.2.3", "another"));
    EXPECT_TRUE(bans.IsBanned("10.9.9.9", "another"));

    // Past the loader's 750 s: the permanent row still refuses its address and its hardware id; the timed one ends.
    clock_seconds = kLoadedBanSeconds + 1;
    EXPECT_TRUE(bans.IsBanned("10.1.2.3", "another"));
    EXPECT_EQ(bans.GetBanType(), 1);
    EXPECT_GE(bans.GetBanTime(), 1);
    EXPECT_TRUE(bans.IsBanned("10.200.1.1", "permanent"));
    EXPECT_FALSE(bans.IsBanned("10.9.9.9", "another"));

    // An HGM's `$>` adds the same permanent entry: it holds as well. A timed ban (an admin's kick) still ends.
    bans.AddBan("10.4.4.4", "hgmban", true, kLoadedBanSeconds);
    bans.AddBan("10.5.5.5", "kicked", static_cast<char>(0), 200);
    clock_seconds += kLoadedBanSeconds + 1;
    EXPECT_TRUE(bans.IsBanned("10.4.4.4", "another"));
    EXPECT_FALSE(bans.IsBanned("10.5.5.5", "another"));

    Sysutils::SetLocalClock(nullptr);
    GUI->myquery->Active = false;
    GUI->mysql->Connected = false;
    // NOLINTNEXTLINE(readability-redundant-parentheses): the legacy prelude makes remove(path) a macro on POSIX
    (std::filesystem::remove)(path);
}

} // namespace
