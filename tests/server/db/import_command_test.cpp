// docs/server/EOSERV_IMPORT.md 8: verity-dbtool's setup, import-eoserv and set-password, as the operator runs them:
// the exit codes, what --check and --dry-run leave alone, the backup, a second run, the report.
#include "db/Database.h"
#include "db/ImportTables.h"
#include "db/PasswordStore.h"
#include "resume/Resume.h"
#include "security/Password.h"
#include "tools/Setup.h"
#include "tools/import/Command.h"
#include "tools/import/Report.h"
#include "verity/tools/Json.h"
#include "verity/tools/OwnerOnlyFile.h"
#include "verity/tools/Text.h"

#include "eoserv_source.h"

#include <gtest/gtest.h>

#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

extern const char* const kVeritySqliteSchema;

namespace {

namespace fs = std::filesystem;
namespace imp = verity::import;
using verity::test::EoservSource;

std::string bytesOf(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct Outcome {
    int code = 0;
    std::string out;
    std::string err;
    std::string all() const { return out + err; }
};

class Operator {
public:
    Operator()
    {
        source_.account("alice");
        source_.character("hero", "alice");
        std::ofstream(source_.dir() / "salt.txt") << "pepper\n";
        target_ = source_.dir() / "data" / "endless_db.sqlite";
    }

    EoservSource& source() { return source_; }
    const fs::path& target() const { return target_; }
    fs::path dir() const { return source_.dir(); }

    Outcome run(const std::function<int(const std::vector<std::string>&, const imp::Context&)>& command,
                const std::vector<std::string>& args, const std::string& stdinText = "")
    {
        std::ostringstream out;
        std::ostringstream err;
        std::istringstream in(stdinText);
        imp::Context context{"test", kVeritySqliteSchema, &out, &err, &in, {}, {}, {}};
        if (!environment_.empty()) {
            context.env = [this](const std::string& name) -> std::optional<std::string> {
                const auto it = environment_.find(name);
                return it == environment_.end() ? std::nullopt : std::optional<std::string>(it->second);
            };
        }
        Outcome r;
        r.code = command(args, context);
        r.out = out.str();
        r.err = err.str();
        return r;
    }
    Outcome setup() { return run(verity::tools::Setup, {"--sqlite", target_.string()}); }
    Outcome import(std::vector<std::string> more = {}) { return importFrom(source_, std::move(more)); }
    // another server's database into the same target (--merge); its salt is this one's too
    Outcome importFrom(const EoservSource& source, std::vector<std::string> more = {})
    {
        std::vector<std::string> args = {
            "--from",      "sqlite:" + (source.dir() / "database.sdb").string(),
            "--salt-file", (source_.dir() / "salt.txt").string(),
            "--to",        target_.string(),
            "--backup",    (source_.dir() / ("backup-" + std::to_string(backups_++) + ".sqlite")).string()};
        args.insert(args.end(), more.begin(), more.end());
        return run(imp::ImportEoserv, args);
    }
    std::string count(const std::string& sql) const
    {
        auto c = verity::db::MakeSqliteConnection(target_.string());
        c->open();
        return c->query(sql)->rows[0][0].value_or("NULL");
    }
    void exec(const std::string& sql) const
    {
        auto c = verity::db::MakeSqliteConnection(target_.string());
        c->open();
        c->exec(sql);
    }
    // the environment the commands see (Context::env); none set: the process's own
    void setEnvironment(const std::string& name, const std::string& value) { environment_[name] = value; }

private:
    std::map<std::string, std::string> environment_;
    EoservSource source_;
    fs::path target_;
    int backups_ = 0;
};

TEST(ImportCommand, SetupMakesADatabaseReadyForAnImportAndChangesNoneThatIsThere)
{
    Operator op;
    EXPECT_EQ(op.run(verity::tools::Setup, {"--sqlite", op.target().string(), "--check"}).code,
              imp::kExitTargetNotReady);
    EXPECT_FALSE(fs::exists(op.target()));
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    auto c = verity::db::MakeSqliteConnection(op.target().string());
    c->open();
    EXPECT_TRUE(verity::db::HasPasswordHashColumn(*c));
    EXPECT_TRUE(verity::db::HasImportPasswordsTable(*c));
    EXPECT_TRUE(verity::db::HasImportRunsTable(*c));
    c.reset();
    const std::string before = bytesOf(op.target());
    const Outcome again = op.setup();
    EXPECT_EQ(again.code, imp::kExitDone);
    EXPECT_NE(again.out.find("nothing changed"), std::string::npos);
    EXPECT_EQ(bytesOf(op.target()), before);
    EXPECT_EQ(op.run(verity::tools::Setup, {"--mysql"}).code, imp::kExitUsage);
    EXPECT_EQ(op.run(verity::tools::Setup, {}).code, imp::kExitUsage);
}

// The database setup and init make holds the accounts and their password values: owner-only from its creation
// (0600; on Windows an owner-only DACL), as the import's backups are
TEST(ImportCommand, TheDatabaseSetupAndInitMakeIsOwnerOnly)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(op.target().string()));
    const fs::path init = op.dir() / "init.sqlite";
    verity::db::CreateSqliteDatabase(init.string(), kVeritySqliteSchema); // verity-dbtool init and import
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(init.string()));
    EXPECT_THROW(verity::db::CreateSqliteDatabase(init.string(), kVeritySqliteSchema), std::exception);
}

TEST(ImportCommand, AnUnusableCommandLineIsExitTwo)
{
    Operator op;
    EXPECT_EQ(op.run(imp::ImportEoserv, {}).code, imp::kExitUsage);
    EXPECT_EQ(op.import({"--check", "--dry-run"}).code, imp::kExitUsage);
    EXPECT_EQ(op.import({"--report", "xml"}).code, imp::kExitUsage);
    EXPECT_EQ(op.import({"--frobnicate"}).code, imp::kExitUsage);
    // no salt: --source eoserv needs one before anything is read; without --source, an EOSERV source needs one
    EXPECT_EQ(op.run(imp::ImportEoserv, {"--from", "sqlite:x", "--to", "y", "--source", "eoserv"}).code,
              imp::kExitUsage);
    EXPECT_EQ(op.run(imp::ImportEoserv,
                     {"--from", "sqlite:" + (op.dir() / "database.sdb").string(), "--to", op.target().string()})
                  .code,
              imp::kExitUsage);
}

TEST(ImportCommand, ADumpWithoutItsCharacterSetHeaderIsExitTwoAndSaysHowToRemakeIt)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    const std::string before = bytesOf(op.target());
    const fs::path dump = op.dir() / "dump.sql";
    auto importDump = [&](const std::string& header) {
        std::ofstream(dump, std::ios::binary)
            << header
            << "CREATE TABLE `accounts` (\n  `username` varchar(16) NOT NULL,\n  PRIMARY KEY (`username`)\n);\n"
               "INSERT INTO `accounts` VALUES ('/*!40101 SET NAMES utf8mb4 */');\n";
        return op.run(imp::ImportEoserv,
                      {"--from", "dump:" + dump.string(), "--salt-file", (op.dir() / "salt.txt").string(), "--to",
                       op.target().string(), "--backup", (op.dir() / "backup.sqlite").string()});
    };
    // none (a SET NAMES inside a row is not the header), and one the reader cannot decode
    const Outcome none = importDump("-- MySQL dump\n");
    EXPECT_EQ(none.code, imp::kExitUsage);
    EXPECT_NE(none.err.find("has no character-set header (SET NAMES), so its text cannot be read safely"),
              std::string::npos)
        << none.err;
    EXPECT_NE(none.err.find("  mysqldump --single-transaction --default-character-set=utf8mb4 --hex-blob "
                            "--no-tablespaces DBNAME > DUMP.sql\n"),
              std::string::npos);
    const Outcome other = importDump("/*!40101 SET NAMES koi8r */;\n");
    EXPECT_EQ(other.code, imp::kExitUsage);
    EXPECT_NE(other.err.find("was made over the koi8r character set"), std::string::npos) << other.err;
    EXPECT_EQ(bytesOf(op.target()), before);
    EXPECT_FALSE(fs::exists(op.dir() / "backup.sqlite"));
    // utf8mb4, utf8, utf8mb3 and latin1 (MySQL's Windows-1252) are read: this one stops later, at its schema
    for (const char* charset : {"utf8mb4", "utf8", "utf8mb3", "latin1"}) {
        EXPECT_EQ(importDump(std::string("/*!40101 SET NAMES ") + charset + " */;\n").code, imp::kExitSourceUnknown)
            << charset;
    }
}

// --boards-to is REOSERV's: EOSERV and etheos keep their boards in no table
TEST(ImportCommand, BoardsToIsAUsageErrorForAnEoservSource)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    const fs::path boards = op.dir() / "dbb001.ebf";
    const Outcome r = op.import({"--boards-to", boards.string()});
    EXPECT_EQ(r.code, imp::kExitUsage);
    EXPECT_NE(r.err.find("only a REOSERV database keeps message boards"), std::string::npos) << r.all();
    EXPECT_FALSE(fs::exists(boards));
}

TEST(ImportCommand, ATargetThatIsNotReadyIsExitFour)
{
    Operator op;
    const Outcome missing = op.import();
    EXPECT_EQ(missing.code, imp::kExitTargetNotReady);
    EXPECT_NE(missing.all().find("verity-dbtool setup"), std::string::npos);
    // a database without password_hash
    fs::create_directories(op.target().parent_path());
    verity::db::CreateSqliteDatabase(op.target().string(), kVeritySqliteSchema);
    EXPECT_EQ(op.import().code, imp::kExitTargetNotReady);
}

// The password_hash column is one fact, so every command names it alike: setup --check, import-eoserv and
// verify-import say "password_hash column yes" of the database setup made. The server's [security] password_hash is
// another, which only --config shows; without it each import report says so, never that the column is unknown.
TEST(ImportCommand, EveryCommandReportsThePasswordHashColumnAlike)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    const Outcome setupCheck = op.run(verity::tools::Setup, {"--sqlite", op.target().string(), "--check"});
    EXPECT_EQ(setupCheck.code, imp::kExitDone);
    EXPECT_NE(setupCheck.out.find("password_hash column yes"), std::string::npos) << setupCheck.out;

    const Outcome check = op.import({"--check"});
    EXPECT_EQ(check.code, imp::kExitDone) << check.all();
    EXPECT_NE(check.out.find("(password_hash column yes, [security] password_hash unknown without --config)"),
              std::string::npos)
        << check.out;
    const verity::tools::JsonValue report = verity::tools::ParseJson(op.import({"--check", "--report", "json"}).out);
    EXPECT_EQ(report.find("target")->find("password_hash_column")->text, "yes");
    EXPECT_EQ(report.find("target")->find("password_hash")->text, "unknown");

    const Outcome verify =
        op.run(imp::VerifyImport, {"--from", "sqlite:" + (op.dir() / "database.sdb").string(), "--salt-file",
                                   (op.dir() / "salt.txt").string(), "--to", op.target().string()});
    EXPECT_NE(verify.out.find("(password_hash column yes, "), std::string::npos) << verify.out;

    // the column dropped: each says missing
    fs::remove(op.target());
    verity::db::CreateSqliteDatabase(op.target().string(), kVeritySqliteSchema);
    const Outcome noColumn = op.run(verity::tools::Setup, {"--sqlite", op.target().string(), "--check"});
    EXPECT_NE(noColumn.out.find("password_hash column missing"), std::string::npos) << noColumn.out;
    const Outcome refused = op.import({"--check"});
    EXPECT_EQ(refused.code, imp::kExitTargetNotReady);
    EXPECT_NE(refused.out.find("(password_hash column missing, "), std::string::npos) << refused.out;
}

// A refusal before the source's rows are converted has nothing written to report: no "wrote" line, empty or not,
// as a refusal before the target is read has no "target" line
TEST(ImportCommand, ARefusalBeforeTheConversionPrintsNoWroteLine)
{
    Operator op;
    const Outcome missing = op.import();
    EXPECT_EQ(missing.code, imp::kExitTargetNotReady);
    EXPECT_EQ(missing.out.find("wrote"), std::string::npos) << missing.out;
    EXPECT_NE(missing.out.find("does not exist: make it with verity-dbtool setup --sqlite"), std::string::npos);
    const Outcome verify =
        op.run(imp::VerifyImport, {"--from", "sqlite:" + (op.dir() / "database.sdb").string(), "--salt-file",
                                   (op.dir() / "salt.txt").string(), "--to", op.target().string()});
    EXPECT_EQ(verify.code, imp::kExitTargetNotReady);
    EXPECT_EQ(verify.out.find("wrote"), std::string::npos) << verify.out;
    // after the conversion a refusal still says what was written: none
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    op.source().character("ghost", "nobody"); // character_orphaned: a loss, found by the conversion
    const Outcome loss = op.import();
    EXPECT_EQ(loss.code, imp::kExitLoss);
    EXPECT_NE(loss.out.find("wrote    accounts 0 characters 0"), std::string::npos) << loss.out;
}

TEST(ImportCommand, ASourceThatIsNotEoservIsExitFive)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    op.source().exec("DROP TABLE characters");
    const Outcome r = op.import({"--report", "json"});
    EXPECT_EQ(r.code, imp::kExitSourceUnknown);
    EXPECT_NE(r.out.find("\"schema_unknown\""), std::string::npos);
    std::vector<std::string> args = {"--from",      "sqlite:" + (op.dir() / "none.sdb").string(),
                                     "--salt-file", (op.dir() / "salt.txt").string(),
                                     "--to",        op.target().string()};
    EXPECT_EQ(op.run(imp::ImportEoserv, args).code, imp::kExitSourceUnknown);
}

TEST(ImportCommand, CheckAndDryRunWriteNothingAndALossIsExitThreeUntilAccepted)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    op.source().character("ghost", "nobody"); // character_orphaned: a loss
    const std::string before = bytesOf(op.target());

    const Outcome check = op.import({"--check", "--report", "json"});
    EXPECT_EQ(check.code, imp::kExitLoss);
    const verity::tools::JsonValue report = verity::tools::ParseJson(check.out);
    EXPECT_EQ(report.find("mode")->text, "check");
    EXPECT_EQ(report.find("result")->text, "loss");
    EXPECT_EQ(report.find("exit_code")->number, 3);
    EXPECT_NE(check.err.find("character_orphaned"), std::string::npos); // the summary goes to stderr

    EXPECT_EQ(op.import({"--dry-run"}).code, imp::kExitLoss);
    EXPECT_EQ(op.import().code, imp::kExitLoss);
    EXPECT_EQ(bytesOf(op.target()), before);
    EXPECT_FALSE(fs::exists(op.dir() / "backup-0.sqlite"));
    EXPECT_FALSE(fs::exists(op.dir() / "backup-1.sqlite"));
    EXPECT_FALSE(fs::exists(op.dir() / "backup-2.sqlite"));

    EXPECT_EQ(op.import({"--dry-run", "--accept-loss"}).code, imp::kExitDone);
    EXPECT_EQ(bytesOf(op.target()), before);
}

TEST(ImportCommand, AnImportBacksUpFirstThenWritesAndASecondRunChangesNothing)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    const fs::path reportFile = op.dir() / "report.json";
    const Outcome first = op.import({"--report-file", reportFile.string()});
    ASSERT_EQ(first.code, imp::kExitDone) << first.all();
    EXPECT_TRUE(fs::exists(op.dir() / "backup-0.sqlite"));
    // the target's accounts and password values: owner-only from the start (0600; on Windows an owner-only DACL)
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile((op.dir() / "backup-0.sqlite").string()));
    {
        auto backup = verity::db::MakeSqliteConnection((op.dir() / "backup-0.sqlite").string());
        backup->open();
        EXPECT_EQ(backup->query("SELECT COUNT(*) FROM endl_accounts")->rows[0][0].value_or(""), "0");
    }
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_accounts"), "1");
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_characters"), "1");
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_import_passwords"), "1");
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_import_runs"), "1");
    EXPECT_EQ(verity::tools::ParseJson(bytesOf(reportFile)).find("result")->text, "ok");
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(reportFile.string())); // names are in it

    const std::string after = bytesOf(op.target());
    const Outcome second = op.import();
    EXPECT_EQ(second.code, imp::kExitDone);
    EXPECT_NE(second.all().find("nothing to do"), std::string::npos);
    EXPECT_EQ(bytesOf(op.target()), after);
    EXPECT_FALSE(fs::exists(op.dir() / "backup-1.sqlite"));
}

// 10.3: verify-import maps the source again and finds the target holds exactly that, or names each difference
TEST(ImportCommand, VerifyImportFindsTheImportAndNamesEachDifference)
{
    Operator op;
    op.source().account("bob");
    op.source().character("sidekick", "bob", "title = 'a title of more than sixteen'"); // a loss the report names
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    auto verify = [&] {
        return op.run(imp::VerifyImport, {"--from", "sqlite:" + (op.dir() / "database.sdb").string(), "--salt-file",
                                          (op.dir() / "salt.txt").string(), "--to", op.target().string()});
    };
    // an empty target: every row the source gives is missing
    const Outcome empty = verify();
    EXPECT_EQ(empty.code, imp::kExitRuntime);
    EXPECT_NE(empty.out.find("differs  endl_accounts ident=1: the source gives this row; the target has none"),
              std::string::npos)
        << empty.out;
    ASSERT_EQ(op.import({"--accept-loss"}).code, imp::kExitDone);
    const std::string imported = bytesOf(op.target());
    const Outcome same = verify();
    EXPECT_EQ(same.code, imp::kExitDone) << same.all();
    EXPECT_NE(same.out.find("loss text_truncated 1"), std::string::npos) << same.out;
    EXPECT_NE(same.out.find("verified: the target holds the source's rows as the import maps them"), std::string::npos);
    EXPECT_EQ(same.out.find("differs"), std::string::npos);
    EXPECT_EQ(bytesOf(op.target()), imported); // it writes nothing
    // a changed field, a carried password the source's does not verify, and a row the source does not give
    {
        auto c = verity::db::MakeSqliteConnection(op.target().string());
        c->open();
        c->exec("UPDATE endl_characters SET level = level + 1 WHERE name = 'hero'");
        c->exec("UPDATE endl_import_passwords SET stored = '" + verity::security::Hash("x", {}) + "'");
        c->exec("INSERT INTO endl_guilds (ident, tag, name) VALUES (99, 'ZZZ', 'Extra')");
    }
    const Outcome changed = verify();
    EXPECT_EQ(changed.code, imp::kExitRuntime);
    EXPECT_NE(changed.out.find("differs  endl_characters ident=1 level: the source gives '"), std::string::npos)
        << changed.out;
    EXPECT_NE(changed.out.find("stored: the target's value does not take the source's eoserv-sha256 password"),
              std::string::npos);
    EXPECT_NE(changed.out.find("differs  endl_guilds ident=99: the target has this row; the source gives none"),
              std::string::npos);
    EXPECT_NE(changed.out.find("difference(s) the import's issues do not explain"), std::string::npos);
}

// --merge (14.2): a second server's rows go in after the target's, each account's characters and password with it; a
// name the target has already stops it with nothing written
TEST(ImportCommand, AMergeAddsAnotherServerAfterTheTargetsRowsAndRefusesANameItHas)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    ASSERT_EQ(op.import().code, imp::kExitDone); // alice and hero, backup-0
    EoservSource other;
    other.account("carol", "Other#2");
    other.character("mage", "carol");
    other.exec("INSERT INTO guilds (tag, name, created) VALUES ('MAG', 'Mages', 1700000000)");

    EXPECT_EQ(op.importFrom(other, {"--merge", "--replace"}).code, imp::kExitUsage);
    const Outcome merged = op.importFrom(other, {"--merge"}); // backup-2
    ASSERT_EQ(merged.code, imp::kExitDone) << merged.all();
    EXPECT_NE(merged.all().find("imported (merged after the target's rows)"), std::string::npos) << merged.all();
    EXPECT_TRUE(fs::exists(op.dir() / "backup-2.sqlite"));
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_accounts"), "2");
    EXPECT_EQ(op.count("SELECT ident FROM endl_accounts WHERE account = 'alice'"), "1"); // the target's, untouched
    EXPECT_EQ(op.count("SELECT ident FROM endl_accounts WHERE account = 'carol'"), "2");
    EXPECT_EQ(op.count("SELECT ident || ':' || ident_account FROM endl_characters WHERE name = 'mage'"), "2:2");
    EXPECT_EQ(op.count("SELECT ident || ':' || ident_account FROM endl_characters WHERE name = 'hero'"), "1:1");
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_guilds WHERE tag = 'MAG'"), "1");
    // each carried password stays with its own account
    EXPECT_EQ(op.count("SELECT group_concat(a.account || '=' || p.ident_account, ',') FROM endl_import_passwords p "
                       "JOIN endl_accounts a ON a.ident = p.ident_account"),
              "alice=1,carol=2");

    // the same merge again: the target holds it already
    const std::string after = bytesOf(op.target());
    const Outcome again = op.importFrom(other, {"--merge"});
    EXPECT_EQ(again.code, imp::kExitDone);
    EXPECT_NE(again.all().find("nothing to do"), std::string::npos) << again.all();
    EXPECT_EQ(bytesOf(op.target()), after);

    // a third server with an account, a character and a guild tag the target has (case and trailing spaces aside)
    EoservSource third;
    third.account("ALICE ");
    third.account("dave");
    third.character("Mage", "dave");
    third.exec("INSERT INTO guilds (tag, name, created) VALUES ('mag', 'Others', 1700000000)");
    const fs::path reportFile = op.dir() / "clash.json";
    const Outcome clash = op.importFrom(third, {"--merge", "--report-file", reportFile.string()}); // backup-4
    EXPECT_EQ(clash.code, imp::kExitTargetNotReady) << clash.all();
    EXPECT_NE(clash.all().find("3 name(s) the target has already: nothing written"), std::string::npos) << clash.all();
    const std::string report = bytesOf(reportFile);
    EXPECT_NE(report.find("duplicate_name"), std::string::npos) << report;
    EXPECT_NE(report.find("account=alice "), std::string::npos) << report;
    EXPECT_NE(report.find("name=mage"), std::string::npos) << report;
    EXPECT_NE(report.find("tag=mag"), std::string::npos) << report;
    EXPECT_NE(report.find("the target has a guild of this tag already"), std::string::npos) << report;
    EXPECT_EQ(bytesOf(op.target()), after);
    EXPECT_FALSE(fs::exists(op.dir() / "backup-4.sqlite"));
}

// verify-import --merge: the rows the merge added, under the idents it recorded; the target's own are not compared
TEST(ImportCommand, VerifyImportMergeChecksTheRowsTheMergeAdded)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    ASSERT_EQ(op.import().code, imp::kExitDone); // alice and hero
    EoservSource other;
    other.account("carol", "Other#2");
    other.character("mage", "carol");
    auto verify = [&](std::vector<std::string> more) {
        std::vector<std::string> args = {"--from",      "sqlite:" + (other.dir() / "database.sdb").string(),
                                         "--salt-file", (op.dir() / "salt.txt").string(),
                                         "--to",        op.target().string()};
        args.insert(args.end(), more.begin(), more.end());
        return op.run(imp::VerifyImport, args);
    };
    const Outcome none = verify({"--merge"});
    EXPECT_EQ(none.code, imp::kExitTargetNotReady) << none.all();
    EXPECT_NE(none.out.find("holds no finished import-eoserv --merge of this source"), std::string::npos) << none.out;

    ASSERT_EQ(op.importFrom(other, {"--merge"}).code, imp::kExitDone);
    const std::string merged = bytesOf(op.target());
    const Outcome same = verify({"--merge"});
    EXPECT_EQ(same.code, imp::kExitDone) << same.all();
    EXPECT_NE(same.out.find("verified: the target holds the source's rows"), std::string::npos) << same.out;
    EXPECT_NE(same.out.find("not compared  3 row(s) of the target the merge did not add"), std::string::npos)
        << same.out; // alice, hero and alice's carried password
    EXPECT_EQ(same.out.find("differs"), std::string::npos) << same.out;
    EXPECT_EQ(bytesOf(op.target()), merged); // it writes nothing
    // without --merge the target's own rows are differences, and the source's rows are not at its idents
    EXPECT_EQ(verify({}).code, imp::kExitRuntime);
    {
        auto c = verity::db::MakeSqliteConnection(op.target().string());
        c->open();
        c->exec("UPDATE endl_characters SET level = level + 1 WHERE ident = 2");
        c->exec("UPDATE endl_characters SET level = level + 1 WHERE ident = 1"); // the target's own: not compared
    }
    const Outcome changed = verify({"--merge"});
    EXPECT_EQ(changed.code, imp::kExitRuntime);
    EXPECT_NE(changed.out.find("differs  endl_characters ident=2 level: the source gives '"), std::string::npos)
        << changed.out;
    EXPECT_EQ(changed.out.find("ident=1 "), std::string::npos) << changed.out;
}

TEST(ImportCommand, ATargetWithOtherRowsNeedsReplaceAndNeverWhileACharacterIsOnline)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    const Outcome imported = op.import();
    ASSERT_EQ(imported.code, imp::kExitDone) << imported.all();
    op.source().account("bob");
    EXPECT_EQ(op.import().code, imp::kExitTargetNotReady);
    {
        auto c = verity::db::MakeSqliteConnection(op.target().string());
        c->open();
        c->exec("UPDATE endl_characters SET online = 1");
    }
    const Outcome online = op.import({"--replace"});
    EXPECT_EQ(online.code, imp::kExitTargetNotReady);
    EXPECT_NE(online.all().find("stop the server"), std::string::npos);
    {
        auto c = verity::db::MakeSqliteConnection(op.target().string());
        c->open();
        c->exec("UPDATE endl_characters SET online = 0");
    }
    ASSERT_EQ(op.import({"--replace"}).code, imp::kExitDone);
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_accounts"), "2");
}

// --accept-loss-file (docs/server/accept-loss.schema.json): an unattended run goes on when the operator's list
// covers every loss, and stops with exit 3, naming what it does not cover, when it does not.
TEST(ImportCommand, AnAcceptLossFileThatCoversEveryLossLetsTheImportGoOn)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    op.source().character("ghost", "nobody"); // character_orphaned
    const fs::path every = op.dir() / "every.json";
    std::ofstream(every) << R"({"format": 1, "tool": "verity-dbtool import-eoserv",
                                "accept": [{"code": "character_orphaned"}]})";
    const Outcome check = op.import({"--check", "--accept-loss-file", every.string()});
    EXPECT_EQ(check.code, imp::kExitDone) << check.all();
    const Outcome imported = op.import({"--accept-loss-file", every.string(), "--report", "json"});
    ASSERT_EQ(imported.code, imp::kExitDone) << imported.all();
    const verity::tools::JsonValue report = verity::tools::ParseJson(imported.out);
    EXPECT_EQ(report.find("accepted_by")->text, every.string());
    EXPECT_EQ(report.find("summary")->find("loss")->number, 1) << "the accepted loss stays in the report";
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_characters"), "1");
}

// 8.5: each accepted loss says so, and which entry of the list accepted it; the run's result is "accepted".
TEST(ImportCommand, EachAcceptedLossIsMarkedAndTheResultIsAccepted)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    op.source().character("ghost", "nobody");                 // character_orphaned
    op.source().character("veteran", "alice", "level = 300"); // level_clamped
    auto lossesOf = [](const verity::tools::JsonValue& report) {
        std::vector<const verity::tools::JsonValue*> found;
        for (const auto& issue : report.find("issues")->items) {
            if (issue.find("severity")->text == "loss") {
                found.push_back(&issue);
            }
        }
        return found;
    };
    const Outcome refused = op.import({"--check", "--report", "json"});
    const verity::tools::JsonValue none = verity::tools::ParseJson(refused.out);
    EXPECT_EQ(none.find("result")->text, "loss");
    for (const auto* issue : lossesOf(none)) {
        EXPECT_EQ(issue->find("accepted"), nullptr);
        EXPECT_EQ(issue->find("accepted_entry"), nullptr);
    }

    const Outcome plain = op.import({"--check", "--accept-loss", "--report", "json"});
    ASSERT_EQ(plain.code, imp::kExitDone) << plain.all();
    const verity::tools::JsonValue all = verity::tools::ParseJson(plain.out);
    EXPECT_EQ(all.find("result")->text, "accepted");
    ASSERT_EQ(lossesOf(all).size(), 2U);
    for (const auto* issue : lossesOf(all)) {
        EXPECT_TRUE(issue->find("accepted")->boolean);
        EXPECT_EQ(issue->find("accepted_entry"), nullptr) << "only a list has entries";
    }

    const fs::path list = op.dir() / "list.json";
    std::ofstream(list) << R"({"format": 1, "accept": [{"code": "text_truncated"}, {"code": "level_clamped"},
                                {"code": "character_orphaned"}, {"code": "level_clamped"}]})";
    const Outcome listed = op.import({"--check", "--accept-loss-file", list.string(), "--report", "json"});
    ASSERT_EQ(listed.code, imp::kExitDone) << listed.all();
    const verity::tools::JsonValue byList = verity::tools::ParseJson(listed.out);
    EXPECT_EQ(byList.find("result")->text, "accepted");
    for (const auto* issue : lossesOf(byList)) {
        EXPECT_TRUE(issue->find("accepted")->boolean);
        EXPECT_EQ(issue->find("accepted_entry")->number, issue->find("code")->text == "level_clamped" ? 1 : 2)
            << "the first entry that covers it";
    }

    // a list that leaves one out: the covered one is still marked, and the run stops with "loss"
    const fs::path partial = op.dir() / "partial.json";
    std::ofstream(partial) << R"({"format": 1, "accept": [{"code": "character_orphaned"}]})";
    const Outcome stopped = op.import({"--check", "--accept-loss-file", partial.string(), "--report", "json"});
    EXPECT_EQ(stopped.code, imp::kExitLoss);
    const verity::tools::JsonValue part = verity::tools::ParseJson(stopped.out);
    EXPECT_EQ(part.find("result")->text, "loss");
    for (const auto* issue : lossesOf(part)) {
        const bool orphan = issue->find("code")->text == "character_orphaned";
        EXPECT_EQ(issue->find("accepted") != nullptr, orphan);
    }
}

TEST(ImportCommand, AnAcceptLossFileCoversOneInstanceByItsFields)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    op.source().character("ghost", "nobody");
    const fs::path one = op.dir() / "one.json";
    std::ofstream(one) << R"({"format": 1, "accept": [
        {"code": "character_orphaned", "table": "characters", "key": "name=ghost", "field": "account"}]})";
    EXPECT_EQ(op.import({"--dry-run", "--accept-loss-file", one.string()}).code, imp::kExitDone);
    const fs::path other = op.dir() / "other.json";
    std::ofstream(other) << R"({"format": 1, "accept": [{"code": "character_orphaned", "key": "name=someone"}]})";
    EXPECT_EQ(op.import({"--dry-run", "--accept-loss-file", other.string()}).code, imp::kExitLoss);
    // the world tool's entries name a file: none of the import's issues has one
    const fs::path file = op.dir() / "file.json";
    std::ofstream(file) << R"({"format": 1, "accept": [{"code": "character_orphaned", "file": "pub/dat001.eif"}]})";
    EXPECT_EQ(op.import({"--dry-run", "--accept-loss-file", file.string()}).code, imp::kExitLoss);
}

TEST(ImportCommand, AnUncoveredLossStopsEveryModeAndIsListedAfterTheFullConversion)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    op.source().character("ghost", "nobody");
    op.source().character("veteran", "alice", "level = 300"); // level_clamped, not on the list
    const fs::path partial = op.dir() / "partial.json";
    std::ofstream(partial) << R"({"format": 1, "accept": [{"code": "character_orphaned"}]})";
    const std::string before = bytesOf(op.target());
    for (const char* mode : {"--check", "--dry-run", ""}) {
        std::vector<std::string> args = {"--accept-loss-file", partial.string(), "--report", "json"};
        if (*mode != '\0') {
            args.emplace_back(mode);
        }
        const Outcome r = op.import(args);
        EXPECT_EQ(r.code, imp::kExitLoss) << mode;
        const verity::tools::JsonValue report = verity::tools::ParseJson(r.out);
        const verity::tools::JsonValue* uncovered = report.find("uncovered");
        ASSERT_NE(uncovered, nullptr) << mode;
        ASSERT_EQ(uncovered->items.size(), 1U) << mode;
        EXPECT_EQ(uncovered->items[0].find("code")->text, "level_clamped");
        EXPECT_EQ(uncovered->items[0].find("key")->text, "name=veteran");
        EXPECT_EQ(report.find("accepted_by"), nullptr);
        // the conversion ran to its end: every character was read, and a check or dry run converted the two it keeps
        // (an import that stops writes none, and says so)
        const verity::tools::JsonValue* characters = report.find("counts")->find("characters");
        EXPECT_EQ(characters->find("read")->number, 3) << mode;
        EXPECT_EQ(characters->find("written")->number, *mode != '\0' ? 2 : 0) << mode;
        EXPECT_NE(r.err.find("not accepted level_clamped"), std::string::npos) << mode;
    }
    EXPECT_EQ(bytesOf(op.target()), before);
}

TEST(ImportCommand, AnAcceptLossFileThatIsNotTheFormatIsExitTwo)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    int n = 0;
    for (const char* text :
         {R"({"format": 2, "accept": []})", R"({"format": 1})", R"({"format": 1, "accept": [], "extra": 1})",
          R"({"format": 1, "accept": [{"code": "character_orphaned", "why": "x"}]})",
          R"({"format": 1, "accept": [{"code": "defaulted"}]})",
          R"({"format": 1, "accept": [{"code": "no_such_code"}]})",
          R"({"format": 1, "tool": "verity-worldtool import", "accept": []})", "[1, 2]", "not json"}) {
        const fs::path file = op.dir() / ("bad" + std::to_string(n++) + ".json");
        std::ofstream(file) << text;
        const Outcome r = op.import({"--check", "--accept-loss-file", file.string()});
        EXPECT_EQ(r.code, imp::kExitUsage) << text << "\n" << r.all();
    }
    const fs::path good = op.dir() / "good.json";
    std::ofstream(good) << R"({"format": 1, "accept": []})";
    EXPECT_EQ(op.import({"--check", "--accept-loss", "--accept-loss-file", good.string()}).code, imp::kExitUsage);
    EXPECT_EQ(op.import({"--check", "--accept-loss-file", (op.dir() / "missing.json").string()}).code, imp::kExitUsage);
}

// ban-account and unban-account: the original's permanent account ban (endl_accounts.banned; the login refuses
// banned > 0), never while a server runs on the database.
TEST(ImportCommand, BanAccountSetsTheOriginalsBanAndUnbanAccountLiftsIt)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    ASSERT_EQ(op.import().code, imp::kExitDone);
    const std::string target = op.target().string();
    const Outcome banned =
        op.run([](const std::vector<std::string>& a, const imp::Context& c) { return imp::BanAccount(a, c, true); },
               {target, "ALICE"});
    ASSERT_EQ(banned.code, imp::kExitDone) << banned.all();
    EXPECT_EQ(op.count("SELECT banned FROM endl_accounts WHERE account = 'alice'"), "1");
    const auto ban = [](const std::vector<std::string>& a, const imp::Context& c) {
        return imp::BanAccount(a, c, true);
    };
    const auto unban = [](const std::vector<std::string>& a, const imp::Context& c) {
        return imp::BanAccount(a, c, false);
    };
    const Outcome again = op.run(ban, {target, "alice"});
    EXPECT_EQ(again.code, imp::kExitDone);
    EXPECT_NE(again.all().find("banned already"), std::string::npos);
    ASSERT_EQ(op.run(unban, {target, "alice"}).code, imp::kExitDone);
    EXPECT_EQ(op.count("SELECT banned FROM endl_accounts WHERE account = 'alice'"), "0");

    // an unknown account, quotes and all, is named and nothing changes
    const std::string before = bytesOf(op.target());
    const Outcome unknown = op.run(ban, {target, "x' OR '1'='1"});
    EXPECT_EQ(unknown.code, imp::kExitRuntime);
    EXPECT_NE(unknown.all().find("no account"), std::string::npos);
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_accounts WHERE banned <> 0"), "0");
    EXPECT_EQ(bytesOf(op.target()), before);
    EXPECT_EQ(op.run(ban, {target}).code, imp::kExitUsage);
    EXPECT_EQ(op.run(ban, {target, "alice", "--force"}).code, imp::kExitUsage);
    EXPECT_EQ(op.run(ban, {(op.dir() / "none.sqlite").string(), "alice"}).code, imp::kExitTargetNotReady);
}

TEST(ImportCommand, BanAccountRefusesWhileAServerRunsOnTheDatabase)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    ASSERT_EQ(op.import().code, imp::kExitDone);
    {
        auto c = verity::db::MakeSqliteConnection(op.target().string());
        c->open();
        c->exec("UPDATE endl_characters SET online = 1");
    }
    const auto ban = [](const std::vector<std::string>& a, const imp::Context& c) {
        return imp::BanAccount(a, c, true);
    };
    const Outcome refused = op.run(ban, {op.target().string(), "alice"});
    EXPECT_EQ(refused.code, imp::kExitTargetNotReady);
    EXPECT_NE(refused.all().find("stop the server"), std::string::npos);
    EXPECT_EQ(op.count("SELECT banned FROM endl_accounts WHERE account = 'alice'"), "0");
}

TEST(ImportCommand, ARecentServerLogIsWarnedOf)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    fs::create_directories(op.dir() / "logs");
    std::ofstream(op.dir() / "logs" / "server.log") << "running\n";
    const Outcome r = op.import({"--check"});
    EXPECT_EQ(r.code, imp::kExitDone);
    EXPECT_NE(r.all().find("stop the server before an import"), std::string::npos);
}

// The report is UTF-8 JSON whatever the source's encoding (8.5): an EOSERV database keeps the client's code page,
// so jösé is j\xF6s\xE9 there, and the report names it j\xC3\xB6s\xC3\xA9, the form an --accept-loss-file saved as
// UTF-8 names it in.
TEST(ImportCommand, TheReportIsUtf8AndAnAcceptLossFileMatchesIt)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    op.source().exec("UPDATE accounts SET username = 'j\xF6s\xE9', fullname = '" + std::string(70, 'n') +
                     "' WHERE username = 'alice'");
    op.source().exec("UPDATE characters SET account = 'j\xF6s\xE9'");
    const Outcome check = op.import({"--check", "--report", "json"});
    ASSERT_EQ(check.code, imp::kExitLoss) << check.all();
    EXPECT_TRUE(verity::tools::IsUtf8(check.out));
    const auto report = verity::tools::ParseJson(check.out);
    bool named = false;
    for (const auto& issue : report.find("issues")->items) {
        named = named ||
                (issue.find("code")->text == "text_truncated" && issue.find("key")->text == "name=j\xC3\xB6s\xC3\xA9");
    }
    EXPECT_TRUE(named) << check.out;
    const fs::path accept = op.dir() / "accept.json";
    std::ofstream(accept, std::ios::binary)
        << R"({"format": 1, "accept": [{"code": "text_truncated", "key": "name=j\u00f6s\u00e9"}]})";
    const Outcome accepted = op.import({"--check", "--accept-loss-file", accept.string()});
    EXPECT_EQ(accepted.code, imp::kExitDone) << accepted.all();
}

// A resume token is keyed by ident_account (A-RESUME): one an import leaves behind would log in to the imported
// account that takes its ident, and one set-password leaves would outlive the password it was issued under.
TEST(ImportCommand, AnImportAndSetPasswordLeaveNoResumeTokenBehind)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    op.exec(verity::resume::kTokensSchema);
    const std::string tokens = std::string("INSERT INTO ") + verity::resume::kTokensTable +
                               " (token_hash, ident_account, ident_character, issued, expires) VALUES ";
    op.exec(tokens + "('aa', 1, 1, 1, NULL), ('bb', 7, 3, 1, NULL)");
    ASSERT_EQ(op.import().code, imp::kExitDone);
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_resume_tokens"), "0");

    op.exec(tokens + "('cc', 1, 1, 1, NULL), ('dd', 2, 2, 1, NULL)");
    ASSERT_EQ(op.run(imp::SetPassword, {op.target().string(), "alice"}, "NewPass1\n").code, imp::kExitDone);
    EXPECT_EQ(op.count("SELECT group_concat(token_hash) FROM endl_resume_tokens"), "dd"); // alice's (1) is gone
}

// The password file is named in the environment the command is given, as every other secret (Context::environment)
TEST(ImportCommand, SetPasswordReadsThePasswordFileItsEnvironmentNames)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    ASSERT_EQ(op.import().code, imp::kExitDone);
    const fs::path file = op.dir() / "new-password.txt";
    std::ofstream(file) << "FromFile1\n";
    op.setEnvironment("VERITY_SET_PASSWORD_FILE", file.string());
    const Outcome r = op.run(imp::SetPassword, {op.target().string(), "alice"});
    ASSERT_EQ(r.code, imp::kExitDone) << r.all();
    const std::string hash = op.count("SELECT password_hash FROM endl_accounts WHERE account = 'alice'");
    EXPECT_TRUE(verity::security::Verify(hash, "fromfile1"));
}

// A merge whose idents would pass the original's INT columns is refused before any write
TEST(ImportCommand, AMergePastTheOriginalsIdentsIsRefused)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    ASSERT_EQ(op.import().code, imp::kExitDone);
    op.exec("UPDATE endl_accounts SET ident = 2147483647");
    op.exec("UPDATE endl_characters SET ident_account = 2147483647");
    EoservSource other;
    other.account("carol");
    const Outcome r = op.importFrom(other, {"--merge"});
    EXPECT_EQ(r.code, imp::kExitTargetNotReady) << r.all();
    EXPECT_NE(r.all().find("past 2147483647"), std::string::npos) << r.all();
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_accounts"), "1");
}

// The default backup is named for the second it is taken: an import in the same second as another takes the next name
TEST(ImportCommand, TwoImportsInOneSecondTakeTwoBackups)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    const fs::path before = fs::current_path();
    fs::current_path(op.dir());
    // every name of the next ten seconds taken already, as a run in that second would have taken it
    fs::create_directories("backups");
    const std::time_t now = std::time(nullptr);
    for (std::time_t t = now; t < now + 10; ++t) {
        std::tm tm{};
#if defined(_WIN32)
        gmtime_s(&tm, &t);
#else
        gmtime_r(&t, &tm);
#endif
        char stamp[32];
        std::strftime(stamp, sizeof stamp, "%Y%m%dT%H%M%SZ", &tm);
        std::ofstream(fs::path("backups") / (std::string("import-") + stamp + ".sqlite")) << "taken";
    }
    const Outcome r =
        op.run(imp::ImportEoserv, {"--from", "sqlite:" + (op.dir() / "database.sdb").string(), "--salt-file",
                                   (op.dir() / "salt.txt").string(), "--to", op.target().string()});
    fs::current_path(before);
    ASSERT_EQ(r.code, imp::kExitDone) << r.all();
    std::size_t backups = 0;
    for (const auto& entry : fs::directory_iterator(op.dir() / "backups")) {
        backups += entry.path().filename().string().find("-2.sqlite") != std::string::npos ? 1U : 0U;
    }
    EXPECT_EQ(backups, 1U);
}

// No PasswordSalt in the source's config: EOSERV's default is used, as EOSERV used it, and the import says so
TEST(ImportCommand, ASourceConfigWithoutPasswordSaltIsWarnedOf)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    std::ofstream(op.dir() / "config.ini") << "SeoseCompat = no\n";
    const Outcome r =
        op.run(imp::ImportEoserv, {"--from", "sqlite:" + (op.dir() / "database.sdb").string(), "--source-dir",
                                   op.dir().string(), "--to", op.target().string(), "--backup",
                                   (op.dir() / "backup.sqlite").string(), "--check", "--report", "json"});
    EXPECT_EQ(r.code, imp::kExitDone) << r.all();
    EXPECT_NE(r.err.find("no PasswordSalt"), std::string::npos) << r.err;
    EXPECT_NE(r.out.find("\"defaulted\""), std::string::npos) << r.out;
}

TEST(ImportCommand, SetPasswordNeverTakesThePasswordFromTheCommandLine)
{
    Operator op;
    ASSERT_EQ(op.setup().code, imp::kExitDone);
    ASSERT_EQ(op.import().code, imp::kExitDone);
    const std::string before = bytesOf(op.target());
    const Outcome argv = op.run(imp::SetPassword, {op.target().string(), "alice", "newpass1"}, "newpass1\n");
    EXPECT_EQ(argv.code, imp::kExitUsage);
    EXPECT_NE(argv.all().find("never an argument"), std::string::npos);
    EXPECT_EQ(op.run(imp::SetPassword, {op.target().string(), "alice", "--password", "newpass1"}).code,
              imp::kExitUsage);
    EXPECT_EQ(op.run(imp::SetPassword, {op.target().string(), "alice"}, "").code, imp::kExitUsage);
    EXPECT_EQ(bytesOf(op.target()), before);

    const Outcome good = op.run(imp::SetPassword, {op.target().string(), "alice"}, "NewPass1\n");
    ASSERT_EQ(good.code, imp::kExitDone) << good.all();
    EXPECT_EQ(good.out.find("NewPass1"), std::string::npos);
    const std::string hash = op.count("SELECT password_hash FROM endl_accounts WHERE account = 'alice'");
    EXPECT_TRUE(verity::security::Verify(hash, "newpass1")); // the original's form, as every argon2id password
    EXPECT_EQ(op.count("SELECT COUNT(*) FROM endl_import_passwords"), "0");
    EXPECT_EQ(op.run(imp::SetPassword, {op.target().string(), "nobody"}, "x1\n").code, imp::kExitRuntime);
}

} // namespace
