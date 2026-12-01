// An EOSERV database for the import tests, made in the test from EOSERV's own schema (install.sql and its
// upgrades, zlib licence, THIRD_PARTY_NOTICES.md), with rows the test writes; nothing comes from a real server.
#pragma once

#include "security/ImportedPassword.h"
#include "tools/import/Source.h"

#include <sqlite3.h>

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <random>
#include <string>

namespace verity::test {

namespace fs = std::filesystem;

constexpr long long kNow = 1800000000; // the conversion's clock in these tests

inline std::atomic<int> eoservSourceCounter{0};

// EOSERV 0.7.0's tables (install.sql at 7025373, the accounts to reports of it), as SQLite takes them.
inline const char* const kEoservSchema = R"sql(
CREATE TABLE accounts (username VARCHAR(16) NOT NULL, password CHAR(64) NOT NULL, fullname VARCHAR(64) NOT NULL,
  location VARCHAR(64) NOT NULL, email VARCHAR(64) NOT NULL, computer VARCHAR(64) NOT NULL, hdid INTEGER NOT NULL,
  regip VARCHAR(15) NOT NULL, lastip VARCHAR(15) DEFAULT NULL, created INTEGER NOT NULL, lastused INTEGER DEFAULT NULL,
  PRIMARY KEY (username));
CREATE TABLE characters (name VARCHAR(16) NOT NULL, account VARCHAR(16) DEFAULT NULL, title VARCHAR(32) DEFAULT NULL,
  home VARCHAR(32) DEFAULT NULL, fiance VARCHAR(16) DEFAULT NULL, partner VARCHAR(16) DEFAULT NULL,
  admin INTEGER NOT NULL DEFAULT 0, class INTEGER NOT NULL DEFAULT 0, gender INTEGER NOT NULL DEFAULT 0,
  race INTEGER NOT NULL DEFAULT 0, hairstyle INTEGER NOT NULL DEFAULT 0, haircolor INTEGER NOT NULL DEFAULT 0,
  map INTEGER NOT NULL DEFAULT 192, x INTEGER NOT NULL DEFAULT 7, y INTEGER NOT NULL DEFAULT 6,
  direction INTEGER NOT NULL DEFAULT 2, level INTEGER NOT NULL DEFAULT 0, exp INTEGER NOT NULL DEFAULT 0,
  hp INTEGER NOT NULL DEFAULT 10, tp INTEGER NOT NULL DEFAULT 10, str INTEGER NOT NULL DEFAULT 0,
  int INTEGER NOT NULL DEFAULT 0, wis INTEGER NOT NULL DEFAULT 0, agi INTEGER NOT NULL DEFAULT 0,
  con INTEGER NOT NULL DEFAULT 0, cha INTEGER NOT NULL DEFAULT 0, statpoints INTEGER NOT NULL DEFAULT 0,
  skillpoints INTEGER NOT NULL DEFAULT 0, karma INTEGER NOT NULL DEFAULT 1000, sitting INTEGER NOT NULL DEFAULT 0,
  hidden INTEGER NOT NULL DEFAULT 0, nointeract INTEGER NOT NULL DEFAULT 0, bankmax INTEGER NOT NULL DEFAULT 0,
  goldbank INTEGER NOT NULL DEFAULT 0, usage INTEGER NOT NULL DEFAULT 0, inventory TEXT, bank TEXT, paperdoll TEXT,
  spells TEXT, guild CHAR(3) DEFAULT NULL, guild_rank INTEGER DEFAULT NULL, guild_rank_string VARCHAR(16) DEFAULT NULL,
  quest TEXT, vars TEXT, PRIMARY KEY (name));
CREATE TABLE guilds (tag CHAR(3) NOT NULL, name VARCHAR(32) NOT NULL, description TEXT, created INTEGER NOT NULL,
  ranks TEXT, bank INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (tag), UNIQUE (name));
CREATE TABLE bans (ip INTEGER DEFAULT NULL, hdid INTEGER DEFAULT NULL, username VARCHAR(16) DEFAULT NULL,
  setter VARCHAR(16) DEFAULT NULL, expires INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (ip, hdid, username, expires));
CREATE TABLE reports (reporter VARCHAR(16) NOT NULL, reported VARCHAR(16) NOT NULL, reason TEXT,
  time INTEGER NOT NULL, chat_log TEXT NOT NULL, PRIMARY KEY (reporter, reported, time));
)sql";

class EoservSource {
public:
    EoservSource()
    {
        // a name no other test process takes (ctest runs each test in a process of its own, several at once)
        std::random_device random;
        dir_ = fs::temp_directory_path() /
               ("verity-import-test-" + std::to_string(random()) + "-" + std::to_string(eoservSourceCounter++));
        fs::remove_all(dir_);
        fs::create_directories(dir_);
        path_ = dir_ / "database.sdb";
        exec(kEoservSchema);
    }
    ~EoservSource()
    {
        std::error_code ignored;
        fs::remove_all(dir_, ignored);
    }
    EoservSource(const EoservSource&) = delete;
    EoservSource& operator=(const EoservSource&) = delete;
    EoservSource(EoservSource&&) = delete;
    EoservSource& operator=(EoservSource&&) = delete;

    void exec(const std::string& sql)
    {
        sqlite3* db = nullptr;
        ASSERT_EQ(sqlite3_open(path_.string().c_str(), &db), SQLITE_OK);
        char* message = nullptr;
        const int rc = sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &message);
        const std::string why = message != nullptr ? message : "";
        sqlite3_free(message);
        sqlite3_close(db);
        ASSERT_EQ(rc, SQLITE_OK) << why;
    }

    // An account with EOSERV's value for `password` under the salt "pepper".
    void account(const std::string& name, const std::string& password = "Secret#1", long long hdid = 111)
    {
        exec("INSERT INTO accounts (username, password, fullname, location, email, computer, hdid, regip, lastip, "
             "created, lastused) VALUES ('" +
             name + "', '" + verity::security::Sha256Hex("pepper" + name + password) +
             "', 'Real Name', 'Home Town', '" + name + "@example.com', 'PC', " + std::to_string(hdid) +
             ", '10.0.0.1', '10.0.0.2', 1700000000, 1700086400)");
    }

    // A character with EOSERV's defaults, then `sets` ("level = 5, karma = 1500").
    void character(const std::string& name, const std::string& account, const std::string& sets = "")
    {
        exec("INSERT INTO characters (name, account) VALUES ('" + name + "', '" + account + "')");
        if (!sets.empty()) {
            exec("UPDATE characters SET " + sets + " WHERE name = '" + name + "'");
        }
    }

    import::Source read() const { return import::ReadSqliteSource(path_.string()); }
    const fs::path& dir() const { return dir_; }

private:
    fs::path dir_;
    fs::path path_;
};

} // namespace verity::test
