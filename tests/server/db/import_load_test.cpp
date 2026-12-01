// docs/server/EOSERV_IMPORT.md 8.4: import-eoserv's load into MariaDB, staged to SQLite and loaded in batches that
// --resume continues. The loader itself runs here on a SQLite target (it is plain SQL); the MariaDB half
// (VERITY_TEST_MYSQL) runs the whole command, an interruption included. The MySQL 8 refusal goes through a fake server.
#include "db/Database.h"
#include "db/ImportTables.h"
#include "db/PasswordStore.h"
#include "tools/Setup.h"
#include "tools/import/Command.h"
#include "tools/import/Eoserv.h"
#include "tools/import/Load.h"
#include "tools/import/Report.h"
#include "verity/tools/OwnerOnlyFile.h"
#include "verity/tools/Text.h"

#include "eoserv_source.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

extern const char* const kVeritySqliteSchema;
extern const char* const kVerityMysqlSchema;

namespace {

namespace fs = std::filesystem;
namespace imp = verity::import;
using verity::test::EoservSource;

// Every row of the load's tables, in key order, as text: two databases with the same rows give the same text.
std::string rowsOf(verity::db::Connection& c)
{
    std::string all;
    for (const auto& t : imp::LoadTables()) {
        const auto r = c.query(std::string("SELECT * FROM ") + t.table + " ORDER BY " + t.key);
        all += std::string(t.table) + "\n";
        for (const auto& row : r->rows) {
            for (const auto& v : row) {
                all += v ? *v : std::string("NULL");
                all += '|';
            }
            all += '\n';
        }
    }
    return all;
}

class Load : public ::testing::Test {
protected:
    Load()
    {
        for (const char* name : {"alice", "bob", "carol"}) {
            source_.account(name);
            source_.character(std::string(name) + "hero", name);
        }
        source_.exec("INSERT INTO guilds (tag, name, description, created, ranks, bank) VALUES "
                     "('AAA', 'Alpha', '', 1700000000, 'a,b,c,d,e,f,g,h,i,', 5)");
        imp::Report report;
        imp::Options options;
        options.salt = "pepper";
        options.now = verity::test::kNow;
        options.policy.scheme = verity::security::Scheme::Argon2id;
        options.policy.memoryKib = 8192;
        options.policy.iterations = 1;
        rows_ = imp::Convert(source_.read(), options, report);
        staging_ = source_.dir() / "staging.sqlite";
        imp::StageConverted(staging_.string(), kVeritySqliteSchema, rows_);
        target_ = source_.dir() / "target.sqlite";
        verity::db::CreateSqliteDatabase(target_.string(), kVeritySqliteSchema);
        auto c = connect();
        verity::db::AddPasswordHashColumn(*c);
        verity::db::CreateImportTables(*c);
    }

    std::unique_ptr<verity::db::Connection> connect() const
    {
        auto c = verity::db::MakeSqliteConnection(target_.string());
        c->open();
        return c;
    }

    std::string stagedRows() const
    {
        auto c = verity::db::MakeSqliteConnection(staging_.string());
        c->open();
        return rowsOf(*c);
    }

    EoservSource source_;
    imp::Converted rows_;
    fs::path staging_;
    fs::path target_;
};

// The staging file, and the dry run's and verify-import's scratch databases made the same way, hold accounts and
// their password values: owner-only before the first row.
TEST_F(Load, TheStagingFileIsOwnerOnly)
{
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(staging_.string()));
    EXPECT_THROW(imp::StageConverted(staging_.string(), kVeritySqliteSchema, rows_), std::runtime_error);
}

// A run stopped between the staging file's BEGIN and its COMMIT (here a row its table refuses; a crash or a full disk
// stops it there too) leaves no staging file, so a --resume cannot take an empty one for the whole conversion: the
// rows go to NAME.tmp, which becomes NAME only once they are all in. Nothing of the stopped run stays.
TEST_F(Load, AStagingFileStoppedBeforeItsCommitIsNotLeft)
{
    imp::Converted stopped = rows_;
    stopped.characters.push_back(stopped.characters.front()); // the same ident twice: the insert fails
    const fs::path staging = source_.dir() / "stopped.staging.sqlite";
    EXPECT_ANY_THROW(imp::StageConverted(staging.string(), kVeritySqliteSchema, stopped));
    EXPECT_FALSE(fs::exists(staging));
    EXPECT_FALSE(fs::exists(staging.string() + ".tmp"));
    // what a crash leaves (NAME.tmp) is not taken: the next staging starts again and ends whole
    std::ofstream(staging.string() + ".tmp", std::ios::binary) << "half";
    imp::StageConverted(staging.string(), kVeritySqliteSchema, rows_);
    EXPECT_FALSE(fs::exists(staging.string() + ".tmp"));
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(staging.string()));
    auto c = verity::db::MakeSqliteConnection(staging.string());
    c->open();
    EXPECT_EQ(rowsOf(*c), stagedRows());
}

TEST_F(Load, LoadsEveryStagedRowAndMarksTheRunDone)
{
    auto c = connect();
    verity::db::ImportRun run;
    run.phase = "guilds";
    run.runId = verity::db::BeginImportRun(*c, "eoserv", "ff", run.phase, 1);
    EXPECT_TRUE(imp::LoadStaged(*c, staging_.string(), run, imp::LoadOptions{2, std::nullopt}, 2));
    EXPECT_EQ(rowsOf(*c), stagedRows());
    const auto runs = verity::db::ImportRuns(*c);
    ASSERT_EQ(runs.size(), 1U);
    EXPECT_EQ(runs[0].phase, "done");
}

TEST_F(Load, AnInterruptedLoadRecordsItsLastBatchAndResumesToTheSameRows)
{
    auto c = connect();
    verity::db::ImportRun run;
    run.phase = "guilds";
    run.runId = verity::db::BeginImportRun(*c, "eoserv", "ff", run.phase, 1);
    // one row a batch; stopped after the guild and the first two accounts
    ASSERT_FALSE(imp::LoadStaged(*c, staging_.string(), run, imp::LoadOptions{1, 3}, 2));
    auto runs = verity::db::ImportRuns(*c);
    ASSERT_EQ(runs.size(), 1U);
    EXPECT_EQ(runs[0].phase, "accounts");
    EXPECT_EQ(runs[0].lastIdent, 2);
    // what a crash in the next batch leaves: its row in, the run not told; and a row of a later table
    c->exec("INSERT INTO endl_accounts (ident, account) VALUES (3, 'half')");
    c->exec("INSERT INTO endl_characters (ident, ident_account, name) VALUES (9, 3, 'stray')");
    EXPECT_TRUE(imp::LoadStaged(*c, staging_.string(), runs[0], imp::LoadOptions{1, std::nullopt}, 3));
    EXPECT_EQ(rowsOf(*c), stagedRows());
    EXPECT_EQ(verity::db::ImportRuns(*c)[0].phase, "done");
}

TEST_F(Load, ABatchLoadedTwiceGivesTheSameRows)
{
    auto c = connect();
    verity::db::ImportRun run;
    run.phase = "guilds";
    run.runId = verity::db::BeginImportRun(*c, "eoserv", "ff", run.phase, 1);
    ASSERT_TRUE(imp::LoadStaged(*c, staging_.string(), run, imp::LoadOptions{2, std::nullopt}, 2));
    // the run row put back as it was before the characters, as if their batches had not been recorded
    verity::db::AdvanceImportRun(*c, run.runId, "characters", 0);
    run.phase = "characters";
    EXPECT_TRUE(imp::LoadStaged(*c, staging_.string(), run, imp::LoadOptions{2, std::nullopt}, 3));
    EXPECT_EQ(rowsOf(*c), stagedRows());
}

// ---- import-eoserv with a [database] backend = mysql target -------------------------------------------------------

// A server without DECODE, as MySQL 8 answers: the import stops before it reads or writes a row of the target.
struct Statements {
    std::vector<std::string> queries;
    std::vector<std::string> execs;
};

class NoDecode final : public verity::db::Connection {
public:
    explicit NoDecode(std::shared_ptr<Statements> log) : log_(std::move(log)) {}
    void open() override { open_ = true; }
    void close() override { open_ = false; }
    bool isOpen() const override { return open_; }
    std::unique_ptr<verity::db::ResultSet> query(const std::string& sql) override
    {
        log_->queries.push_back(sql);
        throw verity::db::Error("MySQL query: FUNCTION endless_db.DECODE does not exist");
    }
    long long exec(const std::string& sql) override
    {
        log_->execs.push_back(sql);
        return 0;
    }

private:
    std::shared_ptr<Statements> log_;
    bool open_ = false;
};

struct Outcome {
    int code = 0;
    std::string out;
    std::string err;
};

using Command = int (*)(const std::vector<std::string>&, const imp::Context&);

Outcome importInto(const std::vector<std::string>& args, const imp::Connector& connect,
                   const std::map<std::string, std::string>& environment, Command command = imp::ImportEoserv)
{
    std::ostringstream out;
    std::ostringstream err;
    imp::Context context{"test", kVeritySqliteSchema, &out, &err, nullptr, kVerityMysqlSchema, connect, {}};
    // NOLINTNEXTLINE(bugprone-exception-escape): only MSVC's noexcept std::map moves, allocating their proxy, throw
    context.env = [environment](const std::string& name) -> std::optional<std::string> {
        const auto it = environment.find(name);
        return it == environment.end() ? std::nullopt : std::optional<std::string>(it->second);
    };
    Outcome r;
    r.code = command(args, context);
    r.out = out.str();
    r.err = err.str();
    return r;
}

fs::path mysqlSettings(const fs::path& dir, const verity::db::Config& db)
{
    const fs::path ini = dir / "verity.ini";
    std::ofstream(ini) << "[database]\nbackend = mysql\nmysql_host = " << db.host << "\nmysql_port = " << db.port
                       << "\nmysql_database = " << db.database << "\nmysql_user = " << db.user
                       << "\n\n[security]\npassword_hash = argon2id\nmemory_kib = 8192\niterations = 1\n";
    return ini;
}

TEST(ImportMysql, AServerWithoutDecodeIsExitFourBeforeAnyWrite)
{
    EoservSource source;
    source.account("alice");
    std::ofstream(source.dir() / "salt.txt") << "pepper\n";
    verity::db::Config db;
    db.host = "127.0.0.1";
    db.database = "endless_db";
    db.user = "verity";
    const fs::path ini = mysqlSettings(source.dir(), db);
    const auto server = std::make_shared<Statements>();
    const Outcome r = importInto({"--from", "sqlite:" + (source.dir() / "database.sdb").string(), "--salt-file",
                                  (source.dir() / "salt.txt").string(), "--config", ini.string()},
                                 [&](const verity::db::Config&) { return std::make_unique<NoDecode>(server); }, {});
    EXPECT_EQ(r.code, imp::kExitTargetNotReady);
    EXPECT_NE((r.out + r.err).find("MySQL 8"), std::string::npos) << r.out << r.err;
    EXPECT_TRUE(server->execs.empty());
    ASSERT_EQ(server->queries.size(), 1U);
    EXPECT_EQ(server->queries[0], "SELECT DECODE(ENCODE('a','k'),'k')");
}

#if defined(VERITY_WITH_MYSQL)
std::optional<std::string> env(const char* name)
{
    const char* v = std::getenv(name); // NOLINT(concurrency-mt-unsafe): the test's own process
    return v == nullptr ? std::nullopt : std::optional<std::string>(v);
}

// The whole command against a real MariaDB: a database made by setup --mysql, the import as its user.
class ImportMariaDb : public ::testing::Test {
protected:
    void SetUp() override
    {
        const auto server = env("VERITY_TEST_MYSQL");
        if (!server) {
            GTEST_SKIP() << "VERITY_TEST_MYSQL is not set";
        }
        const std::size_t colon = server->rfind(':');
        admin_.backend = "mysql";
        admin_.host = server->substr(0, colon);
        admin_.port = colon == std::string::npos ? 3306 : std::stoi(server->substr(colon + 1));
        admin_.user = env("VERITY_TEST_MYSQL_USER").value_or("root");
        admin_.password = env("VERITY_TEST_MYSQL_PASSWORD").value_or("");
        admin_.database = "";
        std::random_device random;
        const std::string unique = std::to_string(random() % 1000000000U);
        user_ = admin_;
        user_.database = "verity_import_" + unique;
        user_.user = "verity_i" + unique;
        user_.password = "pw-" + unique;
        environment_ = {{"VERITY_SETUP_ADMIN_PASSWORD", admin_.password}, {"VERITY_DB_PASSWORD", user_.password}};
        std::ostringstream out;
        std::ostringstream err;
        imp::Context context{"test", kVeritySqliteSchema, &out, &err, nullptr, kVerityMysqlSchema, {}, {}};
        context.env = [this](const std::string& name) -> std::optional<std::string> {
            const auto it = environment_.find(name);
            return it == environment_.end() ? std::nullopt : std::optional<std::string>(it->second);
        };
        ASSERT_EQ(
            verity::tools::Setup({"--mysql", "--host", admin_.host, "--port", std::to_string(admin_.port), "--database",
                                  user_.database, "--user", user_.user, "--admin-user", admin_.user},
                                 context),
            imp::kExitDone)
            << out.str() << err.str();
        for (const char* name : {"alice", "bob"}) {
            source_.account(name);
            source_.character(std::string(name) + "hero", name, "level = 3, karma = 1500");
        }
        std::ofstream(source_.dir() / "salt.txt") << "pepper\n";
        ini_ = mysqlSettings(source_.dir(), user_);
    }

    void TearDown() override
    {
        if (admin_.backend != "mysql") {
            return; // skipped
        }
        auto c = verity::db::MakeMysqlConnection(admin_);
        c->open();
        c->exec("DROP DATABASE IF EXISTS `" + user_.database + "`");
        c->exec("DROP USER IF EXISTS '" + user_.user + "'@'%'");
    }

    Outcome import(std::vector<std::string> more = {}) { return importFrom(source_, std::move(more)); }
    // another server's database into the same target (--merge); its salt is this one's too. Each run is given a new
    // backup file, unless `backup` names one.
    Outcome importFrom(const EoservSource& source, std::vector<std::string> more = {}, const fs::path& backup = {})
    {
        std::vector<std::string> args = {
            "--from",
            "sqlite:" + (source.dir() / "database.sdb").string(),
            "--salt-file",
            (source_.dir() / "salt.txt").string(),
            "--config",
            ini_.string(),
            "--backup",
            (backup.empty() ? source_.dir() / ("backup-" + std::to_string(n_++) + ".sql") : backup).string()};
        args.insert(args.end(), more.begin(), more.end());
        return importInto(args, {}, environment_);
    }

    // the load stops at the carried passwords, as a lost connection would stop it
    void stopTheLoad() const
    {
        asAdmin()->exec("CREATE TRIGGER stop_the_load BEFORE INSERT ON endl_import_passwords FOR EACH ROW SIGNAL "
                        "SQLSTATE '45000' SET MESSAGE_TEXT = 'the connection was lost'");
    }

    fs::path stagingFile() const
    {
        for (const auto& entry : fs::directory_iterator(source_.dir())) {
            if (entry.path().string().find(".staging.sqlite") != std::string::npos) {
                return entry.path();
            }
        }
        return {};
    }

    std::unique_ptr<verity::db::Connection> asAdmin() const
    {
        verity::db::Config admin = admin_;
        admin.database = user_.database;
        auto c = verity::db::MakeMysqlConnection(admin);
        c->open();
        return c;
    }

    std::unique_ptr<verity::db::Connection> asUser() const
    {
        auto c = verity::db::MakeMysqlConnection(user_);
        c->open();
        return c;
    }

    verity::db::Config admin_;
    verity::db::Config user_;
    std::map<std::string, std::string> environment_;
    EoservSource source_;
    fs::path ini_;
    int n_ = 0;
};

TEST_F(ImportMariaDb, ImportsAsTheLeastPrivilegeUserAndASecondRunChangesNothing)
{
    const Outcome r = import();
    ASSERT_EQ(r.code, imp::kExitDone) << r.out << r.err;
    auto c = asUser();
    EXPECT_EQ(c->query("SELECT COUNT(*) FROM endl_accounts")->rows[0][0].value_or(""), "2");
    EXPECT_EQ(c->query("SELECT alignment_good FROM endl_characters WHERE name = 'alicehero'")->rows[0][0].value_or(""),
              "500");
    EXPECT_EQ(c->query("SELECT COUNT(*) FROM endl_import_passwords")->rows[0][0].value_or(""), "2");
    EXPECT_EQ(verity::db::ImportRuns(*c).back().phase, "done");
    EXPECT_TRUE(fs::exists(source_.dir() / "backup-0.sql")); // the backup came before the first write
    // the target's accounts and their password values: owner-only (0600; on Windows an owner-only DACL)
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile((source_.dir() / "backup-0.sql").string()));
    // the staging file is gone once the load is done
    for (const auto& entry : fs::directory_iterator(source_.dir())) {
        EXPECT_EQ(entry.path().string().find(".staging.sqlite"), std::string::npos) << entry.path();
    }
    const Outcome again = import();
    EXPECT_EQ(again.code, imp::kExitDone);
    EXPECT_NE(again.out.find("nothing to do"), std::string::npos) << again.out;
}

TEST_F(ImportMariaDb, AnInterruptedLoadIsExitSixUntilResumeFinishesIt)
{
    ASSERT_EQ(import().code, imp::kExitDone);
    auto c = asUser();
    const std::string full = rowsOf(*c);
    // the target as a crash during the characters' first batch leaves it
    const long long run = verity::db::ImportRuns(*c).back().runId;
    verity::db::AdvanceImportRun(*c, run, "characters", 0);
    c->exec("UPDATE endl_import_runs SET finished = NULL WHERE run_id = " + std::to_string(run));
    c->exec("DELETE FROM endl_characters WHERE ident > 1");
    c->exec("DELETE FROM endl_banlist");
    c->exec("DELETE FROM endl_import_passwords");
    const Outcome waiting = import();
    EXPECT_EQ(waiting.code, imp::kExitResume) << waiting.out << waiting.err;
    EXPECT_NE(waiting.out.find("--resume"), std::string::npos) << waiting.out;
    const Outcome resumed = import({"--resume"});
    ASSERT_EQ(resumed.code, imp::kExitDone) << resumed.out << resumed.err;
    // the same rows, but the passwords: their Argon2id strings are salted anew when the staging file is made again
    auto same = [](const std::string& text) { return text.substr(0, text.find("endl_import_passwords")); };
    EXPECT_EQ(same(rowsOf(*c)), same(full));
    EXPECT_EQ(c->query("SELECT COUNT(*) FROM endl_import_passwords")->rows[0][0].value_or(""), "2");
    EXPECT_EQ(verity::db::ImportRuns(*c).back().phase, "done");
}

// --merge (14.2) on MariaDB: the second server after the first, in batches. An interrupted merge resumes from its
// staging file, whose rows were moved past the target's as it was; without that file it is refused.
TEST_F(ImportMariaDb, AMergeLoadsAfterTheTargetsRowsAndResumesOnlyFromItsStagingFile)
{
    ASSERT_EQ(import().code, imp::kExitDone); // alice 1, bob 2
    EoservSource other;
    other.account("carol");
    other.character("carolhero", "carol");
    stopTheLoad();
    const Outcome stopped = importFrom(other, {"--merge"});
    ASSERT_EQ(stopped.code, imp::kExitRuntime) << stopped.out << stopped.err;
    asAdmin()->exec("DROP TRIGGER stop_the_load");
    auto c = asUser();
    EXPECT_EQ(verity::db::ImportRuns(*c).back().phase, "passwords");
    const fs::path staging = stagingFile();
    ASSERT_FALSE(staging.empty());
    EXPECT_EQ(importFrom(other, {"--merge"}).code, imp::kExitResume);
    // its staging file gone, a merge cannot be made again: the target's highest idents are the merge's own now
    fs::rename(staging, staging.string() + ".away");
    const Outcome gone = importFrom(other, {"--merge", "--resume"});
    EXPECT_EQ(gone.code, imp::kExitTargetNotReady) << gone.out << gone.err;
    EXPECT_NE(gone.out.find("staging file"), std::string::npos) << gone.out;
    fs::rename(staging.string() + ".away", staging);
    const Outcome resumed = importFrom(other, {"--merge", "--resume"});
    ASSERT_EQ(resumed.code, imp::kExitDone) << resumed.out << resumed.err;
    auto value = [&](const std::string& sql) { return c->query(sql)->rows[0][0].value_or("NULL"); };
    EXPECT_EQ(value("SELECT GROUP_CONCAT(CONCAT(account, '=', ident) ORDER BY ident) FROM endl_accounts"),
              "alice=1,bob=2,carol=3");
    EXPECT_EQ(value("SELECT GROUP_CONCAT(CONCAT(name, '=', ident, ':', ident_account) ORDER BY ident) FROM "
                    "endl_characters"),
              "alicehero=1:1,bobhero=2:2,carolhero=3:3");
    EXPECT_EQ(value("SELECT GROUP_CONCAT(ident_account ORDER BY ident_account) FROM endl_import_passwords"), "1,2,3");
    EXPECT_EQ(verity::db::ImportRuns(*c).back().phase, "done");
    EXPECT_FALSE(fs::exists(staging));
    const Outcome again = importFrom(other, {"--merge"});
    EXPECT_EQ(again.code, imp::kExitDone);
    EXPECT_NE(again.out.find("nothing to do"), std::string::npos) << again.out;
    // verify-import --merge finds the merged rows under the idents the run recorded
    const Outcome verified = importInto({"--from", "sqlite:" + (other.dir() / "database.sdb").string(), "--salt-file",
                                         (source_.dir() / "salt.txt").string(), "--config", ini_.string(), "--merge"},
                                        {}, environment_, imp::VerifyImport);
    EXPECT_EQ(verified.code, imp::kExitDone) << verified.out << verified.err;
    EXPECT_NE(verified.out.find("not compared  6 row(s)"), std::string::npos) << verified.out;
}

// A resume takes no backup: the interrupted run's holds the target as it was before the import, and one now would hold
// its half-loaded rows. The same --backup, given again as the note says, is no error; a new one is not written.
TEST_F(ImportMariaDb, AResumeTakesNoNewBackupAndLoadsItsStagingFileAsItIs)
{
    stopTheLoad();
    const fs::path backup = source_.dir() / "backup.sql";
    const Outcome stopped = importFrom(source_, {}, backup);
    ASSERT_EQ(stopped.code, imp::kExitRuntime) << stopped.out << stopped.err;
    EXPECT_NE(stopped.out.find("the backup is " + backup.string()), std::string::npos) << stopped.out;
    const std::string taken = verity::tools::ReadFile(backup.string());
    const Outcome again = importFrom(source_, {"--resume"}, backup);
    ASSERT_EQ(again.code, imp::kExitRuntime) << again.out << again.err; // stopped again, at the same place
    EXPECT_EQ(verity::tools::ReadFile(backup.string()), taken);
    asAdmin()->exec("DROP TRIGGER stop_the_load");
    const fs::path staging = stagingFile();
    ASSERT_FALSE(staging.empty());
    auto staged = verity::db::MakeSqliteConnection(staging.string());
    staged->open();
    const std::string passwords = "SELECT GROUP_CONCAT(stored ORDER BY ident_account) FROM endl_import_passwords";
    const std::string values = staged->query(passwords)->rows[0][0].value_or("");
    staged.reset();
    const fs::path unused = source_.dir() / "backup-new.sql";
    const Outcome resumed = importFrom(source_, {"--resume"}, unused);
    ASSERT_EQ(resumed.code, imp::kExitDone) << resumed.out << resumed.err;
    EXPECT_FALSE(fs::exists(unused));
    auto c = asUser();
    EXPECT_EQ(c->query(passwords)->rows[0][0].value_or(""), values); // the staged values, not hashed again
    EXPECT_EQ(verity::db::ImportRuns(*c).back().phase, "done");
}

// --replace starts again from nothing, so an interrupted run goes even when the target has no rows: it never waits for
// a --resume after the import that replaced it
TEST_F(ImportMariaDb, ReplaceDropsAnInterruptedRunOfAnEmptyTarget)
{
    ASSERT_EQ(import().code, imp::kExitDone);
    auto c = asUser();
    const long long run = verity::db::ImportRuns(*c).back().runId;
    c->exec("UPDATE endl_import_runs SET phase = 'characters', finished = NULL WHERE run_id = " + std::to_string(run));
    for (const char* table :
         {"endl_import_passwords", "endl_banlist", "endl_characters", "endl_guilds", "endl_accounts"}) {
        c->exec(std::string("DELETE FROM ") + table);
    }
    const Outcome replaced = import({"--replace"});
    ASSERT_EQ(replaced.code, imp::kExitDone) << replaced.out << replaced.err;
    EXPECT_EQ(verity::db::ImportRuns(*c).size(), 1U);
    const Outcome again = import();
    EXPECT_EQ(again.code, imp::kExitDone) << again.out << again.err;
    EXPECT_NE(again.out.find("nothing to do"), std::string::npos) << again.out;
}

TEST_F(ImportMariaDb, ReplaceBacksUpThenEmptiesTheTarget)
{
    ASSERT_EQ(import().code, imp::kExitDone);
    source_.account("carol");
    EXPECT_EQ(import().code, imp::kExitTargetNotReady); // another source now, and the target has rows
    // a resume token of the old alice (ident 1) must not log in to the new account with that ident
    asAdmin()->exec("INSERT INTO endl_resume_tokens (token_hash, ident_account, ident_character, issued, expires) "
                    "VALUES ('aa', 1, 1, 1, NULL)");
    const Outcome r = import({"--replace"});
    ASSERT_EQ(r.code, imp::kExitDone) << r.out << r.err;
    auto c = asUser();
    EXPECT_EQ(c->query("SELECT COUNT(*) FROM endl_accounts")->rows[0][0].value_or(""), "3");
    EXPECT_EQ(c->query("SELECT COUNT(*) FROM endl_resume_tokens")->rows[0][0].value_or(""), "0");
    std::ifstream backup(source_.dir() / "backup-2.sql");
    const std::string text((std::istreambuf_iterator<char>(backup)), std::istreambuf_iterator<char>());
    EXPECT_NE(text.find("INSERT INTO `endl_accounts`"), std::string::npos);
    EXPECT_EQ(text.find("'carol'"), std::string::npos); // the target as it was before
}
#endif

} // namespace
