// A-DBERROR: the log line on its own (server/vcl/PortDbError.cpp): the wording, the redaction of anything a driver
// quotes from the statement, and the spacing that keeps a dead disk from flooding the log; then in the in-process
// world, a character INSERT that fails is logged and answered with the original's bytes.
#include "world/Flows.h"
#include "world/Protocol.h"
#include "world/World.h"

#include "Packets.h"

#include <compat/SysUtils.h>

#include "verity_port.h"

#include <gtest/gtest.h>
#include <sqlite3.h>

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct Capture {
    std::vector<std::string> lines;
    long long now = 0;
};

Capture& capture()
{
    static Capture c;
    return c;
}

void install()
{
    capture() = {};
    verity::port::SetDatabaseErrorLog([](const std::string& line) { capture().lines.push_back(line); },
                                      [] { return capture().now; });
}

// The database thread's catch (...): the exception is the one being handled.
template <typename E> void fail(int queryType, const E& e)
{
    try {
        // NOLINTNEXTLINE(bugprone-exception-copy-constructor-throws): the VCL exception types the thread catches
        throw e;
    } catch (...) {
        verity::port::DatabaseStatementFailed(queryType);
    }
}

TEST(DatabaseError, TheLineNamesTheQueryTypeAndTheError)
{
    install();
    fail(69, Sysutils::Exception("General SQL error.\r\ndatabase or disk is full"));
    ASSERT_EQ(capture().lines.size(), 1U);
    EXPECT_EQ(capture().lines[0],
              "database: CharacterCreate (query type 69) failed: General SQL error. database or disk is full");
    verity::port::SetDatabaseErrorLog({});
}

TEST(DatabaseError, WhatADriverQuotesFromTheStatementIsCut)
{
    install();
    fail(1, std::runtime_error("near \"secret\": syntax error"));
    capture().now += verity::port::kDatabaseErrorLogIntervalMs;
    fail(1, std::runtime_error("UNIQUE constraint failed: 'bob'"));
    ASSERT_EQ(capture().lines.size(), 2U);
    EXPECT_EQ(capture().lines[0], "database: a silent write (query type 1) failed: near [...]");
    EXPECT_EQ(capture().lines[1], "database: a silent write (query type 1) failed: UNIQUE constraint failed: [...]");
    verity::port::SetDatabaseErrorLog({});
}

TEST(DatabaseError, OneLinePerIntervalWithTheFailuresInBetweenCounted)
{
    install();
    for (int i = 0; i < 50; ++i) {
        fail(1, std::runtime_error("disk I/O error"));
        capture().now += 100; // 50 failures in 5 s
    }
    EXPECT_EQ(capture().lines.size(), 1U);
    capture().now = verity::port::kDatabaseErrorLogIntervalMs + 1;
    fail(68, std::runtime_error("disk I/O error"));
    ASSERT_EQ(capture().lines.size(), 2U);
    EXPECT_EQ(capture().lines[1],
              "database: AccountCreate (query type 68) failed: disk I/O error (49 more failed since the last line)");
    verity::port::SetDatabaseErrorLog({});
}

TEST(DatabaseError, AnUnknownTypeIsPrintedAsANumber)
{
    install();
    fail(99, std::runtime_error("x"));
    ASSERT_EQ(capture().lines.size(), 1U);
    EXPECT_EQ(capture().lines[0], "database: a statement (query type 99) failed: x");
    verity::port::SetDatabaseErrorLog({});
}

} // namespace

namespace verity::test {
namespace {

// A-DBERROR: the INSERT of a new character fails (a trigger stands in for a full disk). The reply is the original's,
// CharacterReply_Ok with the list as it stands (no new name), and the server log says which statement failed.
TEST(WorldDatabaseError, AFailedCharacterInsertIsLoggedAndTheReplyIsTheOriginals)
{
    World::Options o;
    o.prepareDatabase = [](const std::filesystem::path& sqlite) {
        // straight through SQLite: the port's connection translates MySQL text, and a trigger is not MySQL text
        sqlite3* db = nullptr;
        ASSERT_EQ(sqlite3_open(sqlite.string().c_str(), &db), SQLITE_OK);
        const int made = sqlite3_exec(db,
                                      "CREATE TRIGGER no_room BEFORE INSERT ON endl_characters "
                                      "BEGIN SELECT RAISE(FAIL, 'disk full'); END",
                                      nullptr, nullptr, nullptr);
        EXPECT_EQ(made, SQLITE_OK) << sqlite3_errmsg(db);
        sqlite3_close(db);
    };
    World world(o);
    Client& c = world.connect();
    c.init();
    ASSERT_EQ(CreateAccount(world, c, {"walkfail"}), AccountReply_Created);
    ASSERT_EQ(Login(c, "walkfail", "secret1").code, LoginReply_Ok);
    const CharacterResult made = CreateCharacter(world, c, {"walkerfail"});
    { // and nothing was stored: the INSERT did fail
        sqlite3* db = nullptr;
        ASSERT_EQ(sqlite3_open(world.database().string().c_str(), &db), SQLITE_OK);
        int rows = -1;
        sqlite3_exec(
            db, "SELECT COUNT(*) FROM endl_characters",
            [](void* out, int, char** v, char**) {
                *static_cast<int*>(out) = static_cast<int>(std::strtol(v[0], nullptr, 10));
                return 0;
            },
            &rows, nullptr);
        sqlite3_close(db);
        EXPECT_EQ(rows, 0);
    }
    if (!made.reply.has_value()) {
        FAIL() << "no reply to the CREATE";
    }
    // CharacterReply_Ok (5), no character (count 0), the list's 0 and break: the original's bytes exactly
    EXPECT_EQ(eo::Hex(made.reply->data), "06fe0101ff");
    EXPECT_FALSE(made.id.has_value());
    const auto& log = world.log();
    const auto line = std::find_if(log.begin(), log.end(), [](const std::string& l) {
        return l.rfind("database: a silent write (query type 1) failed: ", 0) == 0;
    });
    ASSERT_NE(line, log.end()) << "no database line in the log";
    EXPECT_NE(line->find("disk full"), std::string::npos) << *line;
    EXPECT_EQ(line->find("INSERT"), std::string::npos) << "the statement must not be logged: " << *line;
    EXPECT_EQ(line->find("walkerfail"), std::string::npos) << *line;
}

} // namespace
} // namespace verity::test
