// SEMANTICS.md S-SQL and docs/server/SCHEMA.md: the database behaves as the original's MySQL 4/5 tables did, through
// the same TDatabase/TQuery/TField calls the units make. One suite, run on each backend:
// - sqlite: always, on a new file per test;
// - mysql: when VERITY_TEST_MYSQL=host:port is set (with VERITY_TEST_MYSQL_USER and VERITY_TEST_MYSQL_PASSWORD), on a
//   new database per test that is dropped afterwards. Never point it at a database you need.
#include "db/Database.h"
#include "db/PasswordStore.h"
#include "security/Password.h"
#include "verity_sql.h"

#include <DBTables.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

extern const char* const kVeritySqliteSchema;
extern const char* const kVerityMysqlSchema;

namespace {

std::optional<std::string> env(const char* name)
{
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) != 0 || value == nullptr) {
        return std::nullopt;
    }
    std::string result(value);
    std::free(value); // NOLINT(cppcoreguidelines-no-malloc)
    return result;
#else
    const char* value = std::getenv(name); // NOLINT(concurrency-mt-unsafe)
    return value == nullptr ? std::nullopt : std::optional<std::string>(value);
#endif
}

// Runs each statement of a schema script (statements end with ';' at a line end).
void runScript(verity::db::Connection& c, const std::string& script)
{
    std::string statement;
    std::size_t start = 0;
    while (start < script.size()) {
        std::size_t end = script.find('\n', start);
        if (end == std::string::npos) {
            end = script.size();
        }
        const std::string line = script.substr(start, end - start);
        start = end + 1;
        if (line.rfind("--", 0) == 0) {
            continue;
        }
        statement += line + "\n";
        if (!line.empty() && line.back() == ';') {
            c.exec(statement);
            statement.clear();
        }
    }
}

class Database : public ::testing::TestWithParam<const char*> {
protected:
    void SetUp() override
    {
        verity::db::Config config;
        const std::string backend = GetParam();
        const std::string unique =
            std::to_string(std::hash<std::string>{}(
                               std::string(::testing::UnitTest::GetInstance()->current_test_info()->test_suite_name()) +
                               "." + ::testing::UnitTest::GetInstance()->current_test_info()->name()) %
                           1000000007U);
        if (backend == "sqlite") {
            path_ = std::filesystem::temp_directory_path() / ("verity_test_" + unique + ".sqlite");
            std::filesystem::remove(path_);
            verity::db::CreateSqliteDatabase(path_.string(), kVeritySqliteSchema);
            config.sqlitePath = path_.string();
        } else {
#if defined(VERITY_WITH_MYSQL)
            const auto server = env("VERITY_TEST_MYSQL");
            if (!server) {
                GTEST_SKIP() << "VERITY_TEST_MYSQL=host:port is not set";
            }
            const std::size_t colon = server->rfind(':');
            config.backend = "mysql";
            config.host = server->substr(0, colon);
            config.port = colon == std::string::npos ? 3306 : std::stoi(server->substr(colon + 1));
            config.user = env("VERITY_TEST_MYSQL_USER").value_or("root");
            config.password = env("VERITY_TEST_MYSQL_PASSWORD").value_or("");
            config.database = "";
            auto admin = verity::db::MakeMysqlConnection(config);
            admin->open();
            mysqlDatabase_ = "verity_test_" + unique;
            admin->exec("DROP DATABASE IF EXISTS " + mysqlDatabase_);
            admin->exec("CREATE DATABASE " + mysqlDatabase_ + " DEFAULT CHARACTER SET latin1");
            config.database = mysqlDatabase_;
            auto schema = verity::db::MakeMysqlConnection(config);
            schema->open();
            runScript(*schema, kVerityMysqlSchema);
            mysqlAdmin_ = config;
#else
            GTEST_SKIP() << "built without the MySQL backend";
#endif
        }
        database_name_ = backend == "sqlite" ? "endless_db" : mysqlDatabase_;
        verity::db::SetConfig(config);
        database_ = std::make_unique<TDatabase>();
        database_->DatabaseName = "endless_db";
        database_->Connected = true;
        query_ = std::make_unique<TQuery>();
        query_->DatabaseName = "endless_db";
    }

    void TearDown() override
    {
        query_.reset();
        database_.reset();
        if (!path_.empty()) {
            std::filesystem::remove(path_);
        }
#if defined(VERITY_WITH_MYSQL)
        if (!mysqlDatabase_.empty()) {
            auto admin = verity::db::MakeMysqlConnection(mysqlAdmin_);
            admin->open();
            admin->exec("DROP DATABASE IF EXISTS " + mysqlDatabase_);
        }
#endif
    }

    void exec(const std::string& sql)
    {
        query_->SQL->Clear();
        query_->SQL->Add(sql.c_str());
        query_->ExecSQL();
    }

    void open(const std::string& sql)
    {
        if (query_->Active) {
            query_->Active = false;
        }
        query_->SQL->Clear();
        query_->SQL->Add(sql.c_str());
        query_->Active = true;
    }

    std::filesystem::path path_;
    std::string mysqlDatabase_;
    std::string database_name_;
    verity::db::Config mysqlAdmin_;
    std::unique_ptr<TDatabase> database_;
    std::unique_ptr<TQuery> query_;
};

} // namespace

INSTANTIATE_TEST_SUITE_P(Backends, Database, ::testing::Values("sqlite", "mysql"),
                         [](const ::testing::TestParamInfo<const char*>& backend) {
                             return std::string(backend.param);
                         });

TEST_P(Database, CharColumnsTruncateStripAndCompareCaseInsensitive)
{
    exec("INSERT INTO endl_wordfilter (word) VALUES ('abcdefghijklmnopqrstuvwxyz')"); // CHAR(16)
    exec("INSERT INTO endl_characters (ident_account, name, title) VALUES (1, 'Hero', 'chief   ')");
    open("SELECT word FROM endl_wordfilter");
    EXPECT_EQ(query_->Fields->Fields[0]->AsString, AnsiString("abcdefghijklmnop"));
    open("SELECT name, title FROM endl_characters WHERE name = 'hERO  '");
    ASSERT_FALSE(query_->Eof);
    EXPECT_EQ(query_->FieldByName("name")->AsString, AnsiString("Hero"));
    EXPECT_EQ(query_->FieldByName("title")->AsString, AnsiString("chief"));
}

TEST_P(Database, IntegersClampAndConvertLikeMysql)
{
    exec("INSERT INTO endl_characters (ident_account, name, privilege, level, experience) "
         "VALUES (1, 'a', 300, '12abc', 99999999999)");
    open("SELECT privilege, level, experience FROM endl_characters");
    EXPECT_EQ(query_->FieldByName("privilege")->AsInteger, 127);         // TINYINT
    EXPECT_EQ(query_->FieldByName("level")->AsInteger, 12);              // leading number of a text
    EXPECT_EQ(query_->FieldByName("experience")->AsInteger, 2147483647); // INT
}

// Oracle run E (s40): the guild info reply carries endl_guilds.signup as the driver's text, 2026-11-24, whatever
// ShortDateFormat says.
TEST_P(Database, DatesNormaliseAndReadAsTheDriversText)
{
    exec("INSERT INTO endl_accounts (account, signup, lastvisit) VALUES ('acc', NOW(), '2026/11/24')");
    const AnsiString saved = ShortDateFormat;
    ShortDateFormat = "yyyy/mm/dd"; // what the Packets constructor sets
    open("SELECT signup, lastvisit FROM endl_accounts");
    EXPECT_EQ(query_->FieldByName("lastvisit")->AsString, AnsiString("2026-11-24"));
    EXPECT_EQ(query_->FieldByName("signup")->AsString.get().Length(), 10);
    ShortDateFormat = saved;
}

TEST_P(Database, EncodeDecodeRoundTripInSql)
{
    exec("INSERT INTO endl_accounts (account, password) VALUES ('acc', ENCODE('secret','eoeokeyendl'))");
    open("SELECT DECODE(password,'eoeokeyendl') as password FROM endl_accounts WHERE account = 'ACC'");
    EXPECT_EQ(query_->FieldByName("password")->AsString, AnsiString("secret"));
}

TEST_P(Database, ShowTableStatusGivesMyIsamRows)
{
    exec("INSERT INTO endl_accounts (account) VALUES ('a')");
    exec("INSERT INTO endl_accounts (account) VALUES ('b')");
    open("SHOW TABLE STATUS FROM " + database_name_);
    bool found = false;
    while (!query_->Eof) {
        if (query_->Fields->Fields[0]->AsString == "endl_accounts") {
            found = true;
            EXPECT_EQ(LowerCase(query_->Fields->Fields[3]->AsString), AnsiString("fixed"));
            EXPECT_EQ(query_->Fields->Fields[4]->AsInteger, 2);
        }
        query_->Next();
    }
    EXPECT_TRUE(found);
}

TEST_P(Database, GuildTopListRunsWithGroupByDesc)
{
    exec("INSERT INTO endl_characters (ident_account, name, ident_guild, guild, level) VALUES (1,'a','AAA','A',10)");
    exec("INSERT INTO endl_characters (ident_account, name, ident_guild, guild, level) VALUES (1,'b','AAA','A',5)");
    exec("INSERT INTO endl_characters (ident_account, name, ident_guild, guild, level) VALUES (1,'c','BBB','B',30)");
    open("SELECT ident_guild, guild, SUM(level) as exptotal, MAX(level) as exphigh, COUNT(ident_guild) as members "
         "FROM endl_characters WHERE LENGTH(ident_guild) > 1 AND privilege = 0 GROUP BY ident_guild desc ORDER BY "
         "exptotal desc LIMIT 100");
    ASSERT_EQ(query_->RecordCount, 2);
    EXPECT_EQ(query_->FieldByName("ident_guild")->AsString, AnsiString("BBB"));
    EXPECT_EQ(query_->FieldByName("exptotal")->AsInteger, 30);
    query_->Next();
    EXPECT_EQ(query_->FieldByName("members")->AsInteger, 2);
}

TEST_P(Database, CursorStaysOnTheLastRecordAtEof)
{
    exec("INSERT INTO endl_wordfilter (word) VALUES ('one')");
    open("SELECT word FROM endl_wordfilter");
    EXPECT_FALSE(query_->Eof);
    query_->Next();
    EXPECT_TRUE(query_->Eof);
    EXPECT_EQ(query_->Fields->Fields[0]->AsString, AnsiString("one"));
    open("SELECT word FROM endl_wordfilter WHERE word = 'none'");
    EXPECT_TRUE(query_->Eof);
    EXPECT_EQ(query_->Fields->Fields[0]->AsString, AnsiString(""));
}

TEST_P(Database, AsIntegerOfTextThatIsNoNumberRaisesEConvertError)
{
    exec("INSERT INTO endl_wordfilter (word) VALUES ('abc')");
    open("SELECT word FROM endl_wordfilter");
    EXPECT_THROW((void)query_->Fields->Fields[0]->AsInteger.get(), EConvertError);
}

// ENCODE() as MariaDB 10.6.27 computes it (values taken from that server): the SQLite backend's implementation
// (MysqlCrypt) gives the same bytes, so passwords stored by either backend read back on the other.
TEST_P(Database, EncodeMatchesMariadbBytes)
{
    open("SELECT HEX(ENCODE('secret','eoeokeyendl')) AS a, HEX(ENCODE('Password123!','eoeokeyendl')) AS b, "
         "HEX(ENCODE('a','')) AS c");
    EXPECT_EQ(UpperCase(query_->FieldByName("a")->AsString), AnsiString("8F7245DFDEEB"));
    EXPECT_EQ(UpperCase(query_->FieldByName("b")->AsString), AnsiString("D2A645D5E330CF1FC6B43618"));
    EXPECT_EQ(UpperCase(query_->FieldByName("c")->AsString), AnsiString("C4"));
}

// --- S-PWHASH: the password_hash column and the offline migration (verity-dbtool upgrade-schema, migrate-passwords,
// restore-accounts), on each backend. ---

namespace {

verity::security::PasswordPolicy fastArgon2id()
{
    verity::security::PasswordPolicy p;
    p.scheme = verity::security::Scheme::Argon2id;
    p.memoryKib = 8192;
    p.iterations = 1;
    return p;
}

std::vector<std::vector<std::optional<std::string>>> accounts(verity::db::Connection& c)
{
    return c.query("SELECT * FROM endl_accounts ORDER BY ident")->rows;
}

} // namespace

// The stored bytes of the live server's account create (verity-flow account's legacy golden: "secret12"
// stored as 39ddc075a7a05eb5) are ENCODE of LegacyMirror: the mirror migrate-passwords undoes is the game's.
TEST_P(Database, LegacyMirrorGivesTheServersStoredBytes)
{
    open("SELECT HEX(ENCODE('" + verity::security::LegacyMirror("secret12") + "','eoeokeyendl')) AS a");
    EXPECT_EQ(UpperCase(query_->FieldByName("a")->AsString), AnsiString("39DDC075A7A05EB5"));
}

TEST_P(Database, PasswordHashColumnIsAddedOnce)
{
    auto c = verity::db::MakeConnection(verity::db::GetConfig());
    c->open();
    EXPECT_FALSE(verity::db::HasPasswordHashColumn(*c));
    EXPECT_TRUE(verity::db::AddPasswordHashColumn(*c));
    EXPECT_TRUE(verity::db::HasPasswordHashColumn(*c));
    EXPECT_FALSE(verity::db::AddPasswordHashColumn(*c));
    // The original's statements still run on the widened table.
    exec("INSERT INTO endl_accounts (account, password) VALUES ('acc', ENCODE('78gvixvh','eoeokeyendl'))");
    open("SELECT ident, account, DECODE(password,'eoeokeyendl') as password, type FROM endl_accounts");
    EXPECT_EQ(query_->FieldByName("account")->AsString, AnsiString("acc"));
}

TEST_P(Database, MigratePasswordsNeedsTheColumn)
{
    auto c = verity::db::MakeConnection(verity::db::GetConfig());
    c->open();
    EXPECT_THROW((void)verity::db::MigratePasswords(*c, fastArgon2id()), std::runtime_error);
}

TEST_P(Database, MigratePasswordsRoundTrip)
{
    auto c = verity::db::MakeConnection(verity::db::GetConfig());
    c->open();
    verity::db::AddPasswordHashColumn(*c);
    const std::string done = verity::security::Hash("carol pw", fastArgon2id());
    c->exec("INSERT INTO endl_accounts (account, password, realname, signup, banned) VALUES ('alice', ENCODE('" +
            verity::security::LegacyMirror("Secret12") + "','eoeokeyendl'), 'it\\'s Alice', '2007/01/02', 0)");
    c->exec("INSERT INTO endl_accounts (account, password) VALUES ('bob', '')");
    c->exec("INSERT INTO endl_accounts (account, password, password_hash) VALUES ('carol', '', '" + done + "')");
    const auto before = accounts(*c);

    std::ostringstream backup;
    EXPECT_EQ(verity::db::BackupAccounts(*c, backup), 3U);
    const auto counts = verity::db::MigratePasswords(*c, fastArgon2id());
    EXPECT_EQ(counts.accounts, 3U);
    EXPECT_EQ(counts.hashed, 1U);
    EXPECT_EQ(counts.alreadyHashed, 1U);
    EXPECT_EQ(counts.noPassword, 1U);

    const auto alice = c->query("SELECT password, password_hash FROM endl_accounts WHERE account = 'alice'")->rows;
    ASSERT_EQ(alice.size(), 1U);
    EXPECT_EQ(alice[0][0].value_or("?"), ""); // no reversible copy is kept
    EXPECT_TRUE(verity::security::Verify(alice[0][1].value_or(""), "Secret12"));
    EXPECT_FALSE(verity::security::Verify(alice[0][1].value_or(""), "secret12"));
    const auto carol = c->query("SELECT password_hash FROM endl_accounts WHERE account = 'carol'")->rows;
    ASSERT_EQ(carol.size(), 1U);
    EXPECT_EQ(carol[0][0].value_or(""), done);

    // A second run finds nothing left to do.
    const auto again = verity::db::MigratePasswords(*c, fastArgon2id());
    EXPECT_EQ(again.hashed, 0U);
    EXPECT_EQ(again.alreadyHashed, 2U);

    // The backup brings back every byte; a script that is not a backup is refused before it changes anything.
    EXPECT_EQ(verity::db::RestoreAccounts(*c, backup.str()), 3U);
    EXPECT_EQ(accounts(*c), before);
    EXPECT_THROW((void)verity::db::RestoreAccounts(*c, "INSERT INTO endl_accounts (account) VALUES ('x');\n"),
                 std::runtime_error);
    EXPECT_EQ(accounts(*c), before);
}

// ADAPTATIONS.md A-SQLTEXT: client text the units paste between quotes is escaped as MySQL escapes it.
TEST(SqlText, EscapesABackslashAQuoteAndANulOnly)
{
    using verity::port::SqlText;
    EXPECT_EQ(SqlText("Hero"), AnsiString("Hero")); // the text the original stored: unchanged
    EXPECT_EQ(SqlText("a b-c.d@e"), AnsiString("a b-c.d@e"));
    EXPECT_EQ(SqlText("a'b"), AnsiString("a\\'b"));
    EXPECT_EQ(SqlText("a\\b"), AnsiString("a\\\\b"));
    EXPECT_EQ(SqlText("\\'"), AnsiString("\\\\\\'"));
    EXPECT_EQ(SqlText(AnsiString("a\0b", 3)), AnsiString("a\\0b"));
    EXPECT_EQ(SqlText(""), AnsiString(""));
}

namespace {

// What a player could send where the units paste the text between quotes.
const char* const kPayloads[] = {"a'b", "a\\b", "ends\\", "q\\'", "x' OR '1'='1", "x'; DROP TABLE endl_characters; --"};

} // namespace

// Each payload is stored and read back as the bytes sent, and matched as a whole: a lookup finds nothing, and an
// UPDATE in the shape of the guild kick (Packets.cpp, A-SQLTEXT) changes no row, on either backend.
TEST_P(Database, SqlTextKeepsClientTextInsideItsLiteral)
{
    exec("INSERT INTO endl_characters (ident_account, name, ident_guild, ident_rank) VALUES (1, 'Alice', 'TST', 1)");
    exec("INSERT INTO endl_characters (ident_account, name, ident_guild, ident_rank) VALUES (1, 'Bobby', 'TST', 5)");
    for (const char* payload : kPayloads) {
        SCOPED_TRACE(payload);
        const std::string text = verity::port::SqlText(payload).c_str();
        exec("INSERT INTO endl_guilds (tag, name, description) VALUES ('TST', 'Testers', '" + text + "')");
        open("SELECT description FROM endl_guilds WHERE tag = 'TST'");
        ASSERT_FALSE(query_->Eof);
        EXPECT_EQ(query_->FieldByName("description")->AsString, AnsiString(payload));
        exec("DELETE FROM endl_guilds WHERE tag = 'TST'");

        open("SELECT ident_guild, ident_rank FROM endl_characters WHERE name = '" + text +
             "' AND ident_guild = 'TST' "
             "LIMIT 1");
        EXPECT_TRUE(query_->Eof);
        exec("UPDATE endl_characters SET ident_guild = '0', ident_rank = 9, guild = '', rank = '' WHERE name = '" +
             text + "' AND ident_guild = 'TST'");
        open("SELECT COUNT(*) AS members FROM endl_characters WHERE ident_guild = 'TST'");
        EXPECT_EQ(query_->FieldByName("members")->AsInteger, 2);
    }
    // A name the original took is found and kicked as before
    const std::string bobby = verity::port::SqlText("Bobby").c_str();
    exec("UPDATE endl_characters SET ident_guild = '0', ident_rank = 9, guild = '', rank = '' WHERE name = '" + bobby +
         "' AND ident_guild = 'TST'");
    open("SELECT COUNT(*) AS members FROM endl_characters WHERE ident_guild = 'TST'");
    EXPECT_EQ(query_->FieldByName("members")->AsInteger, 1);
}

// The HGM's `$>` ban (Packets.cpp) as it is sent now: the parenthesis the original left out is there (A-BANROW), and
// the banned player's hardware id, from their init packet, is escaped (A-SQLTEXT). Each id is written as one row, the
// id as it was sent, even one that would end its literal and add a row of its own.
TEST_P(Database, BanListStatementWritesTheBannedHardwareIdLiterally)
{
    exec("INSERT INTO endl_accounts (account) VALUES ('victim')");
    const std::string ids[] = {"1234567890", "h'1\\'),(NOW(),1,'x','1.2.3.4'", "x');DELETE FROM endl_accounts"};
    for (const std::string& id : ids) {
        ASSERT_LE(id.size(), 32U); // serial_h is CHAR(32)
        const std::string escaped = verity::port::SqlText(id.c_str()).c_str();
        exec("DELETE FROM endl_banlist");
        exec("INSERT INTO endl_banlist (bandate,permanent,executor,ipaddress,serial_h,reason) "
             "VALUES (NOW(),1,'admin','127.0.0.1','" +
             escaped + "','perm-ban by HGM')");
        open("SELECT COUNT(*) AS bans FROM endl_banlist");
        EXPECT_EQ(query_->FieldByName("bans")->AsInteger, 1) << id;
        open("SELECT permanent, executor, ipaddress, serial_h, reason FROM endl_banlist");
        EXPECT_EQ(query_->FieldByName("permanent")->AsInteger, 1);
        EXPECT_EQ(query_->FieldByName("executor")->AsString, AnsiString("admin"));
        EXPECT_EQ(query_->FieldByName("ipaddress")->AsString, AnsiString("127.0.0.1"));
        EXPECT_EQ(query_->FieldByName("serial_h")->AsString, AnsiString(id.c_str()));
        EXPECT_EQ(query_->FieldByName("reason")->AsString, AnsiString("perm-ban by HGM"));
    }
    open("SELECT COUNT(*) AS accounts FROM endl_accounts");
    EXPECT_EQ(query_->FieldByName("accounts")->AsInteger, 1);
}
