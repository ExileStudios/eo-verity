// docs/server/EOSERV_IMPORT.md 1, 2, 3, 6.3 and 7.2: a REOSERV database into the original's rows. The source is made
// in the test from REOSERV's own migrations (tests/fixtures/import/db/reoserv-*.sql, MIT, THIRD_PARTY_NOTICES.md), with
// rows the test writes; nothing comes from a real server.
#include "db/Database.h"
#include "db/ImportTables.h"
#include "security/ImportedPassword.h"
#include "tools/Setup.h"
#include "tools/import/Boards.h"
#include "tools/import/Command.h"
#include "tools/import/Eoserv.h"
#include "tools/import/Source.h"
#include "verity/tools/Json.h"
#include "verity/tools/Text.h"

#include <sqlite3.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <random>
#include <sstream>
#include <string>
#include <vector>

extern const char* const kVeritySqliteSchema;

namespace {

namespace fs = std::filesystem;
namespace imp = verity::import;
namespace security = verity::security;

constexpr long long kNow = 1800000000; // 2027-01-15 08:00:00 UTC: the conversion's clock in these tests

// RustCrypto argon2 0.6.0, Argon2::default(), over "alice" + "Secret#1" with the salt "reoservfixture01": what
// REOSERV's generate_password_hash stores (made outside this code base, by a scratch cargo program).
constexpr const char* kAliceHash =
    "$argon2id$v=19$m=19456,t=2,p=1$cmVvc2VydmZpeHR1cmUwMQ$/I8S3CBmv2t/b2I14kkCPjGJhsjnJh2yHj0G0hBeLeo";
// The same over "erin" + "x(y)z=w" with the salt "reoservfixture02".
constexpr const char* kErinHash =
    "$argon2id$v=19$m=19456,t=2,p=1$cmVvc2VydmZpeHR1cmUwMg$x1/JD7YulNIp4KLnxgA/H2U1Ja51NCBXphMPr2EfM74";

std::atomic<int> counter{0};

std::string fixture(const char* name)
{
    std::ifstream in(fs::path(VERITY_IMPORT_FIXTURES) / name, std::ios::binary);
    EXPECT_TRUE(in.good()) << name;
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

class ReoservSource {
public:
    ReoservSource()
    {
        std::random_device random;
        dir_ = fs::temp_directory_path() /
               ("verity-reoserv-test-" + std::to_string(random()) + "-" + std::to_string(counter++));
        fs::remove_all(dir_);
        fs::create_directories(dir_);
        path_ = dir_ / "reoserv.db";
        exec(fixture("reoserv-0001-bootstrap.sqlite.sql"));
        exec(fixture("reoserv-0003-unique-character-name.sql"));
    }
    ~ReoservSource()
    {
        try {
            std::error_code ignored;
            fs::remove_all(dir_, ignored);
        } catch (const std::exception&) { // NOLINT(bugprone-empty-catch): a folder left behind is only clutter
        }
    }
    ReoservSource(const ReoservSource&) = delete;
    ReoservSource& operator=(const ReoservSource&) = delete;
    ReoservSource(ReoservSource&&) = delete;
    ReoservSource& operator=(ReoservSource&&) = delete;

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

    void account(int id, const std::string& name, const std::string& hash = kAliceHash)
    {
        exec("INSERT INTO accounts (id, name, password_hash, email, real_name, location, computer, hdid, created_at) "
             "VALUES (" +
             std::to_string(id) + ", '" + name + "', '" + hash + "', '" + name +
             "@example.com', 'Real Name', 'Home Town', 'PC', 111, '2025-03-04 05:06:07')");
    }

    void character(int id, int account, const std::string& name, const std::string& sets = "")
    {
        exec("INSERT INTO characters (id, account_id, name) VALUES (" + std::to_string(id) + ", " +
             std::to_string(account) + ", '" + name + "')");
        if (!sets.empty()) {
            exec("UPDATE characters SET " + sets + " WHERE id = " + std::to_string(id));
        }
    }

    imp::Source read() const { return imp::ReadSqliteSource(path_.string()); }
    const fs::path& dir() const { return dir_; }

private:
    fs::path dir_;
    fs::path path_;
};

imp::Options options()
{
    imp::Options o;
    o.now = kNow;
    return o;
}

// NOLINTNEXTLINE(bugprone-exception-escape): only MSVC's noexcept std::map() allocating its sentinel can throw here
struct Result {
    imp::Report report;
    imp::Converted rows;
};

Result convert(const ReoservSource& source, const imp::Options& o = options())
{
    Result r;
    const imp::Source s = source.read();
    EXPECT_TRUE(imp::DetectSchema(s, "", r.report)) << r.report.note;
    r.rows = imp::Convert(s, o, r.report);
    return r;
}

std::string field(const imp::TargetRow& row, const std::string& column)
{
    for (const auto& [c, v] : row) {
        if (c == column) {
            return v ? *v : std::string("NULL");
        }
    }
    ADD_FAILURE() << "no column " << column;
    return "";
}

std::vector<imp::Issue> issues(const imp::Report& report, const std::string& code)
{
    std::vector<imp::Issue> found;
    for (const auto& i : report.issues) {
        if (i.code == code) {
            found.push_back(i);
        }
    }
    return found;
}

// world-map.json's quest 7 (REOSERV quest id), translated as quest 34: the source states in file order and their
// indexes in the translated quest, which puts begin first (lane B's translator).
imp::WorldMap worldWithQuest(bool sourceStates = true)
{
    imp::WorldMap world;
    world.given = true;
    world.homes["aeven"] = 2;
    imp::WorldQuest q;
    q.id = 34;
    q.version = 3;
    q.states = {{"begin", 0}, {"intro", 1}, {"killrats", 2}, {"finish", 3}};
    q.counters = {{"killrats", 1}};
    q.hasSourceStates = sourceStates;
    if (sourceStates) {
        q.sourceStates = {"intro", "begin", "killrats", "finish"};
    }
    world.questMap[7] = q;
    world.quests = 1;
    return world;
}

// -- the schema (1.1)

TEST(ImportReoserv, ADatabaseFromReoservsMigrationsIsTakenAsOne)
{
    ReoservSource source;
    imp::Report report;
    EXPECT_TRUE(imp::DetectSchema(source.read(), "", report)) << report.note;
    EXPECT_EQ(report.sourceKind, "reoserv");
    EXPECT_EQ(report.sourceSchema, "reoserv");
    source.exec("CREATE TABLE migrations (migration_name VARCHAR(255) PRIMARY KEY, applied_at DATETIME);"
                "INSERT INTO migrations VALUES ('0001-bootstrap', '2025-01-01'), "
                "('0003-unique-character-name', '2025-01-02'), ('0002-legacy-migrate', '2025-01-02')");
    imp::Report named;
    EXPECT_TRUE(imp::DetectSchema(source.read(), "reoserv", named));
    EXPECT_EQ(named.sourceSchema, "reoserv-0003-unique-character-name");
}

TEST(ImportReoserv, ALegacyDatabaseOrAnotherSourceIsRefused)
{
    ReoservSource source;
    imp::Report eoserv;
    EXPECT_FALSE(imp::DetectSchema(source.read(), "eoserv", eoserv));
    EXPECT_NE(eoserv.note.find("--source eoserv was given"), std::string::npos);

    const fs::path legacy = source.dir() / "legacy.db";
    sqlite3* db = nullptr;
    ASSERT_EQ(sqlite3_open(legacy.string().c_str(), &db), SQLITE_OK);
    ASSERT_EQ(sqlite3_exec(db, "CREATE TABLE \"Account\" (id INTEGER, name TEXT)", nullptr, nullptr, nullptr),
              SQLITE_OK);
    sqlite3_close(db);
    imp::Report report;
    EXPECT_FALSE(imp::DetectSchema(imp::ReadSqliteSource(legacy.string()), "", report));
    EXPECT_EQ(report.sourceKind, "reoserv");
    EXPECT_NE(report.note.find("legacy REOSERV database"), std::string::npos);
}

TEST(ImportReoserv, AMissingColumnIsAnUnknownSchema)
{
    ReoservSource source;
    source.exec("ALTER TABLE characters DROP COLUMN bracer2");
    imp::Report report;
    EXPECT_FALSE(imp::DetectSchema(source.read(), "", report));
    ASSERT_EQ(issues(report, "schema_unknown").size(), 1U);
    EXPECT_EQ(issues(report, "schema_unknown")[0].field, "bracer2");
}

// -- accounts (1.2), text (3.1) and passwords (2.3)

TEST(ImportReoserv, AnAccountKeepsItsIdAndTakesTheOriginalsColumns)
{
    ReoservSource source;
    source.account(5, "alice");
    const Result r = convert(source);
    ASSERT_EQ(r.rows.accounts.size(), 1U);
    const auto& a = r.rows.accounts[0];
    EXPECT_EQ(field(a, "ident"), "5");
    EXPECT_EQ(field(a, "account"), "alice");
    EXPECT_EQ(field(a, "password"), "");
    EXPECT_EQ(field(a, "realname"), "real name");
    EXPECT_EQ(field(a, "email"), "alice@example.com");
    EXPECT_EQ(field(a, "signup"), "2025-03-04");
    EXPECT_EQ(field(a, "lastvisit"), "2025-03-04");
    EXPECT_EQ(field(a, "serial_h"), "111");
    EXPECT_EQ(field(a, "banned"), "0");
    EXPECT_EQ(r.report.counts.at("accounts").written, 1U);
}

TEST(ImportReoserv, Utf8TextBecomesTheClientsCodePage)
{
    ReoservSource source;
    source.account(1, "alice");
    // "Zoë" and "€" have Windows-1252 forms; "日" has none
    source.exec("UPDATE accounts SET real_name = 'Zo\xC3\xAB \xE2\x82\xAC', location = '\xE6\x97\xA5'");
    const Result r = convert(source);
    ASSERT_EQ(r.rows.accounts.size(), 1U);
    EXPECT_EQ(field(r.rows.accounts[0], "realname"), "zo\xEB \x80");
    EXPECT_EQ(field(r.rows.accounts[0], "location"), "?");
    EXPECT_EQ(issues(r.report, "text_unmappable").size(), 1U);
}

// An Argon2id value asking more than 1 GiB or 10 passes of the login that checks it is not carried
TEST(ImportReoserv, AHashTooCostlyToCheckNeedsAReset)
{
    ReoservSource source;
    source.account(1, "alice",
                   "$argon2id$v=19$m=2097152,t=2,p=1$cmVvc2VydmZpeHR1cmUwMQ$"
                   "/I8S3CBmv2t/b2I14kkCPjGJhsjnJh2y");
    source.account(2, "erin",
                   "$argon2id$v=19$m=19456,t=11,p=1$cmVvc2VydmZpeHR1cmUwMg$"
                   "x1/JD7YulNIp4KLnxgA/H2U1Ja51NCBX");
    const Result r = convert(source);
    EXPECT_TRUE(r.rows.passwords.empty());
    const auto reset = issues(r.report, "password_reset_required");
    ASSERT_EQ(reset.size(), 2U);
    EXPECT_NE(reset[0].detail.find("memory is 2097152 KiB"), std::string::npos) << reset[0].detail;
    EXPECT_NE(reset[1].detail.find("passes are 11"), std::string::npos) << reset[1].detail;
}

TEST(ImportReoserv, ARustCryptoHashIsCarriedAndChecksAsTyped)
{
    ReoservSource source;
    source.account(1, "alice", kAliceHash);
    source.account(2, "erin", kErinHash);
    source.account(3, "carol", "not-a-hash");
    const Result r = convert(source);
    ASSERT_EQ(r.rows.passwords.size(), 2U);
    const auto& p = r.rows.passwords[0];
    EXPECT_EQ(p.ident, 1);
    EXPECT_EQ(p.scheme, "reoserv-argon2id");
    EXPECT_EQ(p.salt, "alice");
    EXPECT_EQ(p.stored, kAliceHash);
    // libsodium checks RustCrypto's PHC strings (EOSERV_IMPORT.md 2.3: the vector that proves it)
    EXPECT_TRUE(security::VerifyImported(p.scheme, p.salt, p.stored, "alice", "Secret#1"));
    EXPECT_FALSE(security::VerifyImported(p.scheme, p.salt, p.stored, "alice", "secret#1"));
    const auto& e = r.rows.passwords[1];
    EXPECT_TRUE(security::VerifyImported(e.scheme, e.salt, e.stored, "erin", "x(y)z=w"));
    EXPECT_EQ(r.report.passwords.at("reoserv-argon2id"), 2U);
    EXPECT_EQ(r.report.passwords.at("reset_required"), 1U);
    ASSERT_EQ(issues(r.report, "password_reset_required").size(), 1U);
    EXPECT_EQ(issues(r.report, "password_reset_required")[0].key, "name=carol");
}

TEST(ImportReoserv, ThePasswordIsCheckedAsReoservDecodedTheClientsBytes)
{
    // eolib reads the client's Windows-1252 into a Rust string, so REOSERV hashed the password's UTF-8
    security::PasswordPolicy fast;
    fast.scheme = security::Scheme::Argon2id;
    fast.memoryKib = 8192;
    fast.iterations = 1;
    const std::string stored = security::Hash("alice" + std::string("S\xE2\x82\xAC"
                                                                    "cr\xC3\xA9t"),
                                              fast);
    EXPECT_TRUE(security::VerifyImported("reoserv-argon2id", "alice", stored, "alice",
                                         "S\x80"
                                         "cr\xE9t"));
    EXPECT_EQ(verity::tools::Cp1252ToUtf8("\x81\x9F\xFF"), "\xC2\x81\xC5\xB8\xC3\xBF");
}

TEST(ImportReoserv, TwoNamesTheOriginalWouldMergeAreAnError)
{
    ReoservSource source;
    source.account(1, "alice");
    source.account(2, "alice ");
    const Result r = convert(source);
    EXPECT_EQ(r.rows.accounts.size(), 1U);
    EXPECT_EQ(issues(r.report, "duplicate_name").size(), 1U);
}

// -- characters (1.3) and guilds (1.4)

TEST(ImportReoserv, ACharacterTakesTheOriginalsColumns)
{
    ReoservSource source;
    source.account(1, "alice");
    source.exec("INSERT INTO guilds (id, tag, name, description, bank, created_at) "
                "VALUES (4, 'ABC', 'The Guild', 'about', 500, '2025-01-02 00:00:00')");
    source.exec("INSERT INTO guild_ranks (guild_id, `index`, `rank`) VALUES (4, 0, 'Leader'), (4, 1, 'Recruiter'), "
                "(4, 8, 'New')");
    source.character(9, 1, "hero",
                     "map = 5, x = 10, y = 11, direction = 1, sitting = 2, title = 'brave', home = 'Aeven', "
                     "partner = 'Someone', admin_level = 2, class = 3, gender = 1, race = 2, hair_style = 4, "
                     "hair_color = 5, bank_level = 3, gold_bank = 900, guild_id = 4, guild_rank = 1, "
                     "guild_rank_string = 'Leader', level = 10, experience = 5000, hp = 40, tp = 30, strength = 1, "
                     "intelligence = 2, wisdom = 3, agility = 4, constitution = 5, charisma = 6, stat_points = 7, "
                     "skill_points = 8, karma = 1500, usage = 99, boots = 11, accessory = 12, weapon = 19, "
                     "bracer2 = 25, created_at = '2024-02-03 04:05:06'");
    source.exec("INSERT INTO character_inventory VALUES (9, 1, 3000000), (9, 20, 2)");
    source.exec("INSERT INTO character_bank VALUES (9, 30, 4)");
    source.exec("INSERT INTO character_spells VALUES (9, 1, 0), (9, 2, 3)");
    imp::Options o = options();
    o.world = worldWithQuest();
    const Result r = convert(source, o);
    ASSERT_EQ(r.rows.characters.size(), 1U);
    const auto& c = r.rows.characters[0];
    EXPECT_EQ(field(c, "ident"), "9");
    EXPECT_EQ(field(c, "ident_account"), "1");
    EXPECT_EQ(field(c, "name"), "hero");
    EXPECT_EQ(field(c, "nav_map"), "5");
    EXPECT_EQ(field(c, "nav_x"), "10");
    EXPECT_EQ(field(c, "nav_direction"), "1");
    EXPECT_EQ(field(c, "sitting"), "2");
    EXPECT_EQ(field(c, "title"), "brave");
    EXPECT_EQ(field(c, "citizenship"), "2");
    EXPECT_EQ(field(c, "partner"), "someone");
    EXPECT_EQ(field(c, "privilege"), "2");
    EXPECT_EQ(field(c, "ident_class"), "3");
    EXPECT_EQ(field(c, "skincolor"), "2");
    EXPECT_EQ(field(c, "hairmodal"), "4");
    EXPECT_EQ(field(c, "locker_bank"), "3");
    EXPECT_EQ(field(c, "money_bank"), "900");
    EXPECT_EQ(field(c, "ident_guild"), "ABC");
    EXPECT_EQ(field(c, "guild"), "The Guild");
    EXPECT_EQ(field(c, "ident_rank"), "1");
    EXPECT_EQ(field(c, "rank"), "Leader");
    EXPECT_EQ(field(c, "alignment_good"), "500");
    EXPECT_EQ(field(c, "stat_strenght"), "1");
    EXPECT_EQ(field(c, "stat_charisma"), "6");
    EXPECT_EQ(field(c, "clientusge"), "99");
    EXPECT_EQ(field(c, "eq_boots"), "11");
    EXPECT_EQ(field(c, "eq_pants"), "12");
    EXPECT_EQ(field(c, "eq_weapon"), "19");
    EXPECT_EQ(field(c, "eq_bracer_r"), "25");
    EXPECT_EQ(field(c, "invblob"), "1:2000000:20:2:EOF");
    EXPECT_EQ(field(c, "invblob3"), "30:4:EOF");
    EXPECT_EQ(field(c, "skillblob"), "1:0:2:3:EOF");
    EXPECT_EQ(field(c, "questcache"), "EOF");
    EXPECT_EQ(field(c, "signup"), "2024-02-03");
    ASSERT_EQ(r.rows.guilds.size(), 1U);
    const auto& g = r.rows.guilds[0];
    EXPECT_EQ(field(g, "ident"), "4");
    EXPECT_EQ(field(g, "money"), "500");
    EXPECT_EQ(field(g, "signup"), "2025-01-02");
    EXPECT_EQ(field(g, "rank1"), "Leader");
    EXPECT_EQ(field(g, "rank2"), "Recruiter");
    EXPECT_EQ(field(g, "rank9"), "New");
    EXPECT_EQ(issues(r.report, "value_clamped").size(), 1U); // the gold
    EXPECT_EQ(issues(r.report, "base_stats_estimated").size(), 1U);
}

TEST(ImportReoserv, WhatTheOriginalHasNoPlaceForIsReported)
{
    ReoservSource source;
    source.account(1, "alice");
    source.character(1, 1, "hero", "fiance = 'x', hidden = 1, home = 'nowhere'");
    source.character(2, 7, "orphan");
    source.exec("INSERT INTO board_posts (board_id, character_id, subject, body) VALUES (1, 1, 's', 'b')");
    source.exec("INSERT INTO character_auto_pickup VALUES (1, 5)");
    const Result r = convert(source);
    EXPECT_EQ(r.rows.characters.size(), 1U);
    EXPECT_EQ(issues(r.report, "field_dropped").size(), 2U);
    EXPECT_EQ(issues(r.report, "home_unknown").size(), 1U);
    EXPECT_EQ(issues(r.report, "character_orphaned").size(), 1U);
    std::vector<std::string> tables;
    for (const auto& i : issues(r.report, "table_not_carried")) {
        tables.push_back(i.key);
    }
    EXPECT_EQ(tables, (std::vector<std::string>{"table=board_posts", "table=character_auto_pickup"}));
}

// -- boards (1.7, D4): board_posts into the original's eight boards, with --boards-to
TEST(ImportReoserv, BoardPostsGoToTheOriginalsBoardsNewestFirst)
{
    ReoservSource source;
    source.account(1, "alice");
    source.character(1, 1, "hero");
    source.character(2, 7, "orphan"); // not written: its posts keep its name
    auto post = [&](int board, int character, const std::string& subject, const std::string& body) {
        source.exec("INSERT INTO board_posts (board_id, character_id, subject, body) VALUES (" + std::to_string(board) +
                    ", " + std::to_string(character) + ", '" + subject + "', '" + body + "')");
    };
    post(1, 1, "older", "first");
    post(1, 2, "newer", "second");
    post(2, 1, std::string(40, 's'), std::string(1300, 'b')); // past the original's 32 and 1200
    post(2, 1, "J\xC3\xBCrgen", "\xC3\xBF");                  // UTF-8 for the Windows-1252 bytes FC and FF
    post(5, 1, "report", "a player report");                  // REOSERV's admin board
    post(9, 1, "nowhere", "board 9");
    for (int i = 0; i < 30; ++i) {
        post(3, 1, "p" + std::to_string(i), "x");
    }
    imp::Options o = options();
    const Result without = convert(source, o);
    EXPECT_TRUE(
        std::all_of(without.rows.boards.begin(), without.rows.boards.end(), [](const auto& b) { return b.empty(); }));
    EXPECT_EQ(issues(without.report, "table_not_carried")[0].key, "table=board_posts");
    o.boards = true;
    const Result r = convert(source, o);
    ASSERT_EQ(r.rows.boards[0].size(), 2U);
    EXPECT_EQ(r.rows.boards[0][0].subject, "newer");
    EXPECT_EQ(r.rows.boards[0][0].poster, "orphan");
    EXPECT_EQ(r.rows.boards[0][1].poster, "hero");
    EXPECT_EQ(r.rows.boards[0][1].message, "first");
    ASSERT_EQ(r.rows.boards[1].size(), 2U);
    EXPECT_EQ(r.rows.boards[1][0].subject, "J\xFCrgen");
    EXPECT_EQ(r.rows.boards[1][0].message, "?"); // a 255 would break the original's lists
    EXPECT_EQ(r.rows.boards[1][1].subject.size(), 32U);
    EXPECT_EQ(r.rows.boards[1][1].message.size(), 1200U);
    ASSERT_EQ(r.rows.boards[2].size(), 28U);
    EXPECT_EQ(r.rows.boards[2][0].subject, "p29");
    EXPECT_TRUE(r.rows.boards[4].empty());
    EXPECT_EQ(issues(r.report, "text_truncated").size(), 2U);
    EXPECT_EQ(issues(r.report, "text_unmappable").size(), 1U);
    std::vector<std::string> dropped;
    for (const auto& i : issues(r.report, "board_post_dropped")) {
        dropped.push_back(i.key + ": " + i.detail);
    }
    ASSERT_EQ(dropped.size(), 3U);
    EXPECT_EQ(dropped[0], "board=9: 1 post(s): the original has boards 1 to 8 only");
    EXPECT_NE(dropped[1].find("board=5: 1 post(s) on REOSERV's admin board (REOSERV's default 5; no --source-dir)"),
              std::string::npos)
        << dropped[1];
    EXPECT_NE(dropped[1].find("for privacy"), std::string::npos);
    EXPECT_EQ(dropped[2], "board=3: 2 older post(s): the original keeps a board's newest 28");
    EXPECT_EQ(r.report.counts.at("board_posts").read, 36U);
    EXPECT_EQ(r.report.counts.at("board_posts").written, 32U);
    for (const auto& i : issues(r.report, "table_not_carried")) {
        EXPECT_NE(i.key, "table=board_posts");
    }
}

// -- bans (1.6)

TEST(ImportReoserv, OnlyAPermanentBanInForceIsCarried)
{
    ReoservSource source;
    source.account(1, "alice");
    source.account(2, "bob");
    source.account(3, "carol");
    source.account(4, "dave");
    // alice: permanent (NULL); bob: permanent (0, as REOSERV reads NULL); carol: a ban still running (kNow is
    // 2027-01-15 08:00 UTC); dave: a permanent ban replaced by a newer one that has run out
    source.exec("INSERT INTO bans (account_id, ip, duration, created_at) VALUES "
                "(1, '10.0.0.1', NULL, '2026-01-01 00:00:00'), (2, '10.0.0.2', 0, '2026-01-01 00:00:00'), "
                "(3, '10.0.0.3', 60, '2027-01-15 07:30:00'), (4, '10.0.0.4', NULL, '2026-01-01 00:00:00'), "
                "(4, '10.0.0.4', 60, '2026-06-01 00:00:00')");
    const Result r = convert(source);
    std::vector<std::string> banned;
    for (const auto& a : r.rows.accounts) {
        if (field(a, "banned") == "1") {
            banned.push_back(field(a, "account"));
        }
    }
    EXPECT_EQ(banned, (std::vector<std::string>{"alice", "bob"}));
    ASSERT_EQ(r.rows.banlist.size(), 2U);
    EXPECT_EQ(field(r.rows.banlist[0], "ipaddress"), "10.0.0.1");
    EXPECT_EQ(field(r.rows.banlist[0], "permanent"), "1");
    EXPECT_EQ(field(r.rows.banlist[1], "ipaddress"), "10.0.0.2");
    ASSERT_EQ(issues(r.report, "ban_timed_not_carried").size(), 1U);
    EXPECT_EQ(issues(r.report, "ban_timed_not_carried")[0].key, "account=carol ip=10.0.0.3");
    EXPECT_EQ(issues(r.report, "ban_expired_skipped").size(), 2U);
    EXPECT_EQ(r.report.counts.at("bans").written, 2U);
    EXPECT_EQ(r.report.counts.at("bans").skipped, 3U);
}

// The original's columns: 16 characters of an account's or a character's name, 3 of a guild's tag
TEST(ImportReoserv, TwoNamesTheOriginalsColumnCutsToOneAreAnError)
{
    ReoservSource source;
    source.account(1, "abcdefghijklmnop1");
    source.account(2, "abcdefghijklmnop2");
    source.exec(
        "INSERT INTO guilds (id, tag, name, description, bank, created_at) VALUES "
        "(1, 'ABCD', 'First', '', 0, '2025-03-04 05:06:07'), (2, 'ABCE', 'Second', '', 0, '2025-03-04 05:06:07')");
    const Result r = convert(source);
    EXPECT_EQ(r.rows.accounts.size(), 1U);
    EXPECT_EQ(r.rows.guilds.size(), 1U);
    const auto dup = issues(r.report, "duplicate_name");
    ASSERT_EQ(dup.size(), 2U);
    EXPECT_EQ(dup[0].key, "tag=ABCE");
    EXPECT_EQ(dup[1].key, "name=abcdefghijklmnop2");
}

// REOSERV's text is UTF-8: an issue's key names the account as the source does, in UTF-8, not in the client's code
// page the account is written in
TEST(ImportReoserv, AnIssueNamesTheAccountInUtf8)
{
    ReoservSource source;
    source.account(1, "j\xC3\xB6s\xC3\xA9");
    source.exec("INSERT INTO bans (account_id, ip, duration, created_at) VALUES (1, '10.0.0.9', 60, "
                "'2027-01-15 07:30:00')");
    const Result r = convert(source);
    ASSERT_EQ(issues(r.report, "ban_timed_not_carried").size(), 1U);
    EXPECT_EQ(issues(r.report, "ban_timed_not_carried")[0].key, "account=j\xC3\xB6s\xC3\xA9 ip=10.0.0.9");
    EXPECT_EQ(field(r.rows.accounts[0], "account"), "j\xF6s\xE9"); // written in Windows-1252
}

// -- quest progress (6.3)

TEST(ImportReoserv, AnActiveQuestTakesItsTranslatedStateAndCounter)
{
    ReoservSource source;
    source.account(1, "alice");
    source.character(1, 1, "hero");
    // source index 2 is killrats, the translated quest's state 2, whose one KilledNpcs rule counts in slot 1
    source.exec("INSERT INTO character_quest_progress VALUES (1, 7, 2, '{\"12\":3}', 0, NULL, 0)");
    imp::Options o = options();
    o.world = worldWithQuest();
    const Result r = convert(source, o);
    ASSERT_EQ(r.rows.characters.size(), 1U);
    EXPECT_EQ(field(r.rows.characters[0], "questcache"), "34:2:3:0:3:0:0:0:EOF");
    EXPECT_EQ(field(r.rows.characters[0], "questblob"), "EOF");
    EXPECT_TRUE(issues(r.report, "quest_progress_dropped").empty());
}

TEST(ImportReoserv, ReoservsSourceIndexIsNamedThroughSourceStates)
{
    ReoservSource source;
    source.account(1, "alice");
    source.character(1, 1, "hero");
    // source index 0 is "intro", which the translator moved to index 1 (begin goes first); no counter there
    source.exec("INSERT INTO character_quest_progress VALUES (1, 7, 0, '{\"12\":2}', 1, NULL, 0)");
    imp::Options o = options();
    o.world = worldWithQuest();
    const Result r = convert(source, o);
    EXPECT_EQ(field(r.rows.characters[0], "questcache"), "34:1:3:0:0:0:0:0:EOF");
    EXPECT_EQ(issues(r.report, "quest_counter_reset").size(), 2U); // the NPC kills and the player kill
}

TEST(ImportReoserv, AnEndedQuestGoesToTheHistoryAndADailyOneStartsAgain)
{
    ReoservSource source;
    source.account(1, "alice");
    source.character(1, 1, "hero");
    source.character(2, 1, "other");
    source.character(3, 1, "third");
    // hero: End ran (done_at, the state left where it was); other: ResetDaily ran (done_at, a completion, state 0);
    // third: End ran and then Reset (done_at, state 0, no completion)
    source.exec("INSERT INTO character_quest_progress VALUES (1, 7, 3, '{}', 0, '2026-12-01 00:00:00', 0), "
                "(2, 7, 0, '{}', 0, '2026-12-01 00:00:00', 1), (3, 7, 0, '{}', 0, '2026-12-01 00:00:00', 0)");
    imp::Options o = options();
    o.world = worldWithQuest();
    const Result r = convert(source, o);
    ASSERT_EQ(r.rows.characters.size(), 3U);
    // the original puts a quest in its history at End, and never starts a quest from its history again
    EXPECT_EQ(field(r.rows.characters[0], "questblob"), "34:EOF");
    EXPECT_EQ(field(r.rows.characters[0], "questcache"), "EOF");
    // ResetDaily drops the quest in the original, which starts it at state 0 when its NPC is next spoken to: no
    // entry in either list
    EXPECT_EQ(field(r.rows.characters[1], "questblob"), "EOF");
    EXPECT_EQ(field(r.rows.characters[1], "questcache"), "EOF");
    EXPECT_EQ(field(r.rows.characters[2], "questblob"), "34:EOF");
    EXPECT_EQ(field(r.rows.characters[2], "questcache"), "EOF");
}

TEST(ImportReoserv, ProgressItCannotPlaceIsDroppedWithItsReason)
{
    ReoservSource source;
    source.account(1, "alice");
    source.character(1, 1, "hero");
    source.exec("INSERT INTO character_quest_progress VALUES (1, 7, 1, '{}', 0, NULL, 0), "
                "(1, 8, 0, '{}', 0, NULL, 0)");
    imp::Options o = options();
    o.world = worldWithQuest(false); // a world-map.json without source_states
    const Result r = convert(source, o);
    EXPECT_EQ(field(r.rows.characters[0], "questcache"), "EOF");
    const auto dropped = issues(r.report, "quest_progress_dropped");
    ASSERT_EQ(dropped.size(), 2U);
    EXPECT_NE(dropped[0].detail.find("no source_states"), std::string::npos);
    EXPECT_NE(dropped[1].detail.find("quest 8 was not translated"), std::string::npos);
    o.world = worldWithQuest();
    source.exec("UPDATE character_quest_progress SET state = 9 WHERE quest_id = 7");
    const Result past = convert(source, o);
    EXPECT_NE(issues(past.report, "quest_progress_dropped")[0].detail.find("past the source quest's 4 states"),
              std::string::npos);
}

// -- the command (8.2)

std::string fixtureBytes(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

int run(const std::function<int(const std::vector<std::string>&, const imp::Context&)>& command,
        const std::vector<std::string>& args, std::string& out)
{
    std::ostringstream o;
    std::ostringstream e;
    std::istringstream in;
    const imp::Context context{"test", kVeritySqliteSchema, &o, &e, &in, {}, {}, {}};
    const int code = command(args, context);
    out = o.str();
    if (code != imp::kExitDone) {
        out += e.str();
    }
    return code;
}

// --boards-to: the boards file, written only where it holds no posts already and only by an import
TEST(ImportReoserv, BoardsToWritesTheBoardsFileAndNeverOverPosts)
{
    ReoservSource source;
    source.account(1, "alice");
    source.character(1, 1, "hero");
    source.exec("INSERT INTO board_posts (board_id, character_id, subject, body) VALUES (2, 1, 'hello', 'world')");
    source.exec("INSERT INTO board_posts (board_id, character_id, subject, body) VALUES (7, 1, 'staff', 'only')");
    const fs::path target = source.dir() / "endless_db.sqlite";
    std::string out;
    ASSERT_EQ(run(verity::tools::Setup, {"--sqlite", target.string()}, out), imp::kExitDone) << out;
    const fs::path folder = source.dir() / "new";
    fs::create_directories(folder / "pub");
    fs::create_directories(source.dir() / "config");
    std::ofstream(source.dir() / "config" / "Config.toml") << "[board]\nmax_posts = 20\nadmin_board = 5\n";
    std::ofstream(source.dir() / "config" / "Config.local.toml")
        << "[chest]\nslots = 5\n[board] # staff\nadmin_board = 7\n";
    const fs::path boards = folder / "pub" / "dbb001.ebf";
    int backups = 0;
    auto import = [&](std::vector<std::string> more) {
        std::vector<std::string> args = {
            "--from",       "sqlite:" + (source.dir() / "reoserv.db").string(),
            "--to",         target.string(),
            "--backup",     (source.dir() / ("backup-" + std::to_string(backups++) + ".sqlite")).string(),
            "--source-dir", source.dir().string(),
            "--boards-to",  boards.string()};
        args.insert(args.end(), more.begin(), more.end());
        return run(imp::ImportEoserv, args, out);
    };
    // a file with posts of its own stays as it is
    std::ofstream(boards, std::ios::binary) << "EBF the base's own boards";
    EXPECT_EQ(import({"--accept-loss"}), imp::kExitTargetNotReady) << out;
    EXPECT_NE(out.find("holds boards already"), std::string::npos) << out;
    // the original's empty boards are replaced; --check writes nothing
    imp::Boards none;
    // NOLINTNEXTLINE(bugprone-signed-bitwise): MSVC's std::ios::openmode is a plain int; the flags are positive
    std::ofstream(boards, std::ios::binary | std::ios::trunc) << imp::BoardsFileBytes(none);
    EXPECT_EQ(import({"--check"}), imp::kExitLoss) << out;
    EXPECT_TRUE(imp::IsEmptyBoardsFile(fixtureBytes(boards)));
    ASSERT_EQ(import({"--accept-loss"}), imp::kExitDone) << out;
    imp::Boards want;
    want[1] = {{"hero", "hello", "world"}};
    EXPECT_EQ(fixtureBytes(boards), imp::BoardsFileBytes(want)); // board 7, the admin board here, is not carried
    EXPECT_FALSE(fs::exists(boards.string() + ".partial"));
    // the same import again: --boards-to cannot write, so it says so
    EXPECT_EQ(import({"--accept-loss"}), imp::kExitTargetNotReady) << out;
    EXPECT_NE(out.find("--boards-to wrote nothing"), std::string::npos) << out;
}

TEST(ImportReoserv, TheCommandImportsAReoservDatabaseWithNoSalt)
{
    ReoservSource source;
    source.account(1, "alice");
    source.character(1, 1, "hero");
    const fs::path target = source.dir() / "endless_db.sqlite";
    std::string out;
    ASSERT_EQ(run(verity::tools::Setup, {"--sqlite", target.string()}, out), imp::kExitDone) << out;
    const std::vector<std::string> args = {
        "--from",   "sqlite:" + (source.dir() / "reoserv.db").string(), "--to",     target.string(),
        "--backup", (source.dir() / "backup.sqlite").string(),          "--report", "json"};
    ASSERT_EQ(run(imp::ImportEoserv, args, out), imp::kExitDone) << out;
    const verity::tools::JsonValue report = verity::tools::ParseJson(out.substr(0, out.rfind('}') + 1));
    EXPECT_EQ(report.find("source")->find("kind")->text, "reoserv");
    auto db = verity::db::MakeSqliteConnection(target.string());
    db->open();
    EXPECT_EQ(db->query("SELECT account FROM endl_accounts WHERE ident = 1")->rows[0][0].value_or(""), "alice");
    EXPECT_EQ(db->query("SELECT name FROM endl_characters WHERE ident = 1")->rows[0][0].value_or(""), "hero");
    const auto carried = verity::db::TakeImportedPasswords(*db);
    ASSERT_EQ(carried.size(), 1U);
    EXPECT_EQ(carried[0].scheme, "reoserv-argon2id");
    EXPECT_TRUE(security::VerifyImported(carried[0].scheme, carried[0].salt, carried[0].stored, carried[0].account,
                                         "Secret#1"));
}

} // namespace
