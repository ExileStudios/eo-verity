// docs/server/EOSERV_IMPORT.md 1 to 3: an EOSERV or etheos database into the original's tables, one mapping at a
// time. Each source is made in the test from EOSERV's own schema (install.sql and its upgrades, zlib licence,
// THIRD_PARTY_NOTICES.md), with rows written for the test; nothing comes from a real server.
#include "db/Database.h"
#include "db/ImportTables.h"
#include "db/PasswordStore.h"
#include "security/ImportedPassword.h"
#include "tools/import/Eoserv.h"
#include "tools/import/Report.h"
#include "tools/import/Source.h"
#include "verity/tools/Config.h"
#include "verity/tools/Json.h"

#include "eoserv_source.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>

extern const char* const kVeritySqliteSchema;

namespace {

namespace fs = std::filesystem;
namespace imp = verity::import;
using verity::test::EoservSource;
using verity::test::kNow;

imp::Options options()
{
    imp::Options o;
    o.salt = "pepper";
    o.policy.scheme = verity::security::Scheme::Argon2id;
    o.policy.memoryKib = 8192;
    o.policy.iterations = 1;
    o.now = kNow;
    return o;
}

// NOLINTNEXTLINE(bugprone-exception-escape): only MSVC's noexcept std::map() allocating its sentinel can throw here
struct Result {
    imp::Report report;
    imp::Converted rows;
};

Result convert(const EoservSource& source, const imp::Options& o = options())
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
            return v.value_or("NULL");
        }
    }
    ADD_FAILURE() << "no column " << column;
    return "";
}

// The written row whose `column` is `value`.
const imp::TargetRow& named(const std::vector<imp::TargetRow>& rows, const std::string& value,
                            const std::string& column = "name")
{
    for (const auto& row : rows) {
        for (const auto& [c, v] : row) {
            if (c == column && v == value) {
                return row;
            }
        }
    }
    ADD_FAILURE() << "no row with " << column << " " << value;
    static const imp::TargetRow none;
    return none;
}

std::vector<imp::Issue> issues(const imp::Report& report, const std::string& code)
{
    std::vector<imp::Issue> out;
    for (const auto& i : report.issues) {
        if (i.code == code) {
            out.push_back(i);
        }
    }
    return out;
}

// -- schema detection (1.1)

TEST(ImportEoserv, TheSchemaVersionIsReadFromTheColumns)
{
    EoservSource source;
    imp::Report report;
    EXPECT_TRUE(imp::DetectSchema(source.read(), "", report));
    EXPECT_EQ(report.sourceKind, "eoserv");
    EXPECT_EQ(report.sourceSchema, "eoserv-0.7.0");
    source.exec("ALTER TABLE accounts ADD COLUMN password_version INTEGER NOT NULL DEFAULT 1");
    imp::Report etheos;
    EXPECT_TRUE(imp::DetectSchema(source.read(), "", etheos));
    EXPECT_EQ(etheos.sourceKind, "etheos");
    imp::Report wrongKind;
    EXPECT_FALSE(imp::DetectSchema(source.read(), "eoserv", wrongKind));
}

TEST(ImportEoserv, ADatabaseWithoutEoservsTablesIsUnknown)
{
    EoservSource source;
    source.exec("DROP TABLE characters");
    imp::Report report;
    EXPECT_FALSE(imp::DetectSchema(source.read(), "", report));
    EXPECT_EQ(issues(report, "schema_unknown").size(), 1U);
}

TEST(ImportEoserv, AReoservDatabaseIsSentToItsOwnStep)
{
    EoservSource source;
    source.exec("CREATE TABLE \"Account\" (id INTEGER)");
    imp::Report report;
    EXPECT_FALSE(imp::DetectSchema(source.read(), "", report));
    EXPECT_EQ(report.sourceKind, "reoserv");
}

// -- accounts (1.2)

TEST(ImportEoserv, AnAccountTakesTheOriginalsColumns)
{
    EoservSource source;
    source.account("alice");
    const Result r = convert(source);
    ASSERT_EQ(r.rows.accounts.size(), 1U);
    const auto& a = r.rows.accounts[0];
    EXPECT_EQ(field(a, "ident"), "1");
    EXPECT_EQ(field(a, "account"), "alice");
    EXPECT_EQ(field(a, "password"), "");
    EXPECT_EQ(field(a, "realname"), "real name"); // Db_SanitizeString, as the original stores it
    EXPECT_EQ(field(a, "location"), "home town");
    EXPECT_EQ(field(a, "email"), "alice@example.com");
    EXPECT_EQ(field(a, "serial_c"), "pc");
    EXPECT_EQ(field(a, "serial_h"), "111");
    EXPECT_EQ(field(a, "signup"), "2023-11-14");
    EXPECT_EQ(field(a, "lastvisit"), "2023-11-15");
    EXPECT_EQ(field(a, "ipaddress"), "10.0.0.2");
    EXPECT_EQ(field(a, "banned"), "0");
}

TEST(ImportEoserv, TheOriginalsSanitiserDropsItsTwentyOneCharactersAndLowersTheRest)
{
    EXPECT_EQ(imp::OriginalSanitize("A'b%c[d*e]f(g,h)i&j{k#l}m\"n:o;p=q/r\\s"), "abcdefghijklmnopqrs");
    EXPECT_EQ(imp::OriginalSanitize(std::string("x\xC8y\xFFz")), "xyz");
}

TEST(ImportEoserv, TwoAccountsThatTheOriginalWouldMergeAreAnError)
{
    EoservSource source;
    source.account("bob");
    source.account("bob ");
    const Result r = convert(source);
    EXPECT_EQ(issues(r.report, "duplicate_name").size(), 1U);
}

// The original stores 16 characters of a name: two that differ only past them would be two rows of one name, one of
// them unreachable, so the second is the error, as a name the original merges by case is.
TEST(ImportEoserv, TwoNamesTheOriginalsColumnCutsToOneAreAnError)
{
    EoservSource source;
    source.account("abcdefghijklmnop1");
    source.account("abcdefghijklmnop2");
    source.character("charactername0001", "abcdefghijklmnop1");
    source.character("charactername0002", "abcdefghijklmnop1");
    const Result r = convert(source);
    ASSERT_EQ(r.rows.accounts.size(), 1U);
    ASSERT_EQ(r.rows.characters.size(), 1U);
    const auto dup = issues(r.report, "duplicate_name");
    ASSERT_EQ(dup.size(), 2U);
    EXPECT_EQ(dup[0].key, "name=abcdefghijklmnop2");
    EXPECT_NE(dup[0].detail.find("once cut to the original's 16 characters"), std::string::npos) << dup[0].detail;
    EXPECT_EQ(dup[1].table, "characters");
}

// A guild's tag is 3 characters in the original and its name 24: one guild of each
TEST(ImportEoserv, TwoGuildsTheOriginalsColumnsCutToOneAreAnError)
{
    EoservSource source;
    source.exec("INSERT INTO guilds (tag, name, created) VALUES ('ABCD', 'First', 1700000000), "
                "('ABCE', 'Second', 1700000001), ('XYZ', '" +
                std::string(24, 'n') +
                "1', 1700000002), "
                "('QRS', '" +
                std::string(24, 'n') + "2', 1700000003)");
    const Result r = convert(source);
    EXPECT_EQ(r.rows.guilds.size(), 2U);
    const auto dup = issues(r.report, "duplicate_name");
    ASSERT_EQ(dup.size(), 2U);
    EXPECT_EQ(dup[0].key, "tag=ABCE");
    EXPECT_EQ(dup[0].field, "tag");
    EXPECT_EQ(dup[1].key, "tag=QRS");
    EXPECT_EQ(dup[1].field, "name");
}

// -- passwords (2.3)

// EOSERV hashed the password over the name as the client sent it; the original stores 16 characters of it, and a
// player logs in with those: a carried value could never match, so the account needs a new password.
TEST(ImportEoserv, AnAccountStoredUnderAnotherNameNeedsAReset)
{
    EoservSource source;
    source.account("averyverylongname1");
    source.account("bob%");
    source.account("carol");
    const Result r = convert(source);
    ASSERT_EQ(r.rows.passwords.size(), 1U);
    EXPECT_EQ(r.rows.passwords[0].ident, 3);
    const auto reset = issues(r.report, "password_reset_required");
    ASSERT_EQ(reset.size(), 2U);
    EXPECT_NE(reset[0].detail.find("stored as averyverylongnam,"), std::string::npos) << reset[0].detail;
    EXPECT_NE(reset[1].detail.find("stored as bob,"), std::string::npos) << reset[1].detail;
    EXPECT_EQ(r.report.passwords.at("reset_required"), 2U);
}

TEST(ImportEoserv, AnEoservPasswordIsWrappedAndChecksAsTyped)
{
    EoservSource source;
    source.account("alice", "Secret#1");
    const Result r = convert(source);
    ASSERT_EQ(r.rows.passwords.size(), 1U);
    const auto& p = r.rows.passwords[0];
    EXPECT_EQ(p.ident, 1);
    EXPECT_EQ(p.scheme, "eoserv-sha256");
    EXPECT_EQ(p.salt, "pepper");
    EXPECT_TRUE(verity::security::VerifyImported(p.scheme, p.salt, p.stored, "alice", "Secret#1"));
    EXPECT_EQ(r.report.passwords.at("eoserv-sha256"), 1U);
}

// A dry run's rows are never loaded: a placeholder of the wrapped value's form and length stands in for it, without
// Argon2id's cost on every account
TEST(ImportEoserv, AnUnloadedPasswordIsAPlaceholderOfTheWrappedValuesForm)
{
    EoservSource source;
    source.account("alice", "Secret#1");
    imp::Options o = options();
    o.passwordValues = imp::PasswordValues::Placeholder;
    const Result r = convert(source, o);
    const Result wrapped = convert(source);
    ASSERT_EQ(r.rows.passwords.size(), 1U);
    ASSERT_EQ(wrapped.rows.passwords.size(), 1U);
    const std::string& value = r.rows.passwords[0].stored;
    EXPECT_EQ(value, verity::security::EoservSha256Placeholder(o.policy));
    EXPECT_EQ(value.size(), wrapped.rows.passwords[0].stored.size());
    EXPECT_TRUE(verity::security::IsArgon2idPhc(value));
    EXPECT_FALSE(verity::security::VerifyImported("eoserv-sha256", "pepper", value, "alice", "Secret#1"));
    o.passwordValues = imp::PasswordValues::Counted;
    EXPECT_TRUE(convert(source, o).rows.passwords[0].stored.empty());
}

TEST(ImportEoserv, AValueThatIsNoDigestOrSeoseNeedsAReset)
{
    EoservSource source;
    source.account("alice");
    source.exec("INSERT INTO accounts VALUES ('carol', 'not-a-hash', '', '', '', '', 1, '1.2.3.4', NULL, 1, NULL)");
    Result r = convert(source);
    EXPECT_EQ(r.rows.passwords.size(), 1U);
    EXPECT_EQ(issues(r.report, "password_reset_required").size(), 1U);
    imp::Options seose = options();
    seose.seoseCompat = true;
    r = convert(source, seose);
    EXPECT_TRUE(r.rows.passwords.empty());
    // one for the whole source, saying why, and one for each account
    const auto reset = issues(r.report, "password_reset_required");
    ASSERT_EQ(reset.size(), 3U);
    EXPECT_EQ(reset[0].table, "");
    EXPECT_EQ(reset[0].field, "SeoseCompat");
    EXPECT_NE(reset[0].detail.find("SeoseCompat = yes: its passwords are stored in the Seose-compatible form, which "
                                   "1.3.0 does not carry"),
              std::string::npos)
        << reset[0].detail;
    for (std::size_t i = 1; i < reset.size(); ++i) {
        EXPECT_EQ(reset[i].table, "accounts");
        EXPECT_NE(reset[i].detail.find("the password was stored in the Seose-compatible form (SeoseCompat = yes), "
                                       "which 1.3.0 does not carry"),
                  std::string::npos)
            << reset[i].detail;
    }
    EXPECT_EQ(r.report.passwords.at("reset_required"), 2U);
}

TEST(ImportEoserv, AnEtheosBcryptPasswordIsCarriedAsItIs)
{
    // bcrypt("pepper" + "alice" + "Secret#1"), made by libxcrypt (security/import_password_test.cpp)
    const std::string bcrypt = "$2y$04$CCCCCCCCCCCCCCCCCCCCC.Z.CamBxenusdW9gQq00ejt2U002moNS";
    EoservSource source;
    source.exec("ALTER TABLE accounts ADD COLUMN password_version INTEGER NOT NULL DEFAULT 2");
    source.account("alice");
    source.account("bob");
    source.exec("UPDATE accounts SET password = '" + bcrypt + "' WHERE username = 'alice'");
    source.exec("UPDATE accounts SET password_version = 1 WHERE username = 'bob'");
    const Result r = convert(source);
    ASSERT_EQ(r.rows.passwords.size(), 2U);
    const auto& p = r.rows.passwords[0];
    EXPECT_EQ(p.ident, 1);
    EXPECT_EQ(p.scheme, "etheos-bcrypt");
    EXPECT_EQ(p.salt, "pepper");
    EXPECT_EQ(p.stored, bcrypt);
    EXPECT_TRUE(verity::security::VerifyImported(p.scheme, p.salt, p.stored, "alice", "Secret#1"));
    EXPECT_FALSE(verity::security::VerifyImported(p.scheme, p.salt, p.stored, "alice", "Secret#2"));
    EXPECT_EQ(r.rows.passwords[1].scheme, "eoserv-sha256");
    EXPECT_EQ(r.report.passwords.at("etheos-bcrypt"), 1U);
    EXPECT_EQ(r.report.passwords.at("eoserv-sha256"), 1U);
    EXPECT_TRUE(issues(r.report, "password_reset_required").empty());
}

TEST(ImportEoserv, AnEtheosBcryptPasswordTheSaltAndNameFillNeedsAReset)
{
    // bcrypt reads 72 bytes: with a 60-byte PasswordSalt, "alice" leaves 7 to the password, but a 12-letter name none,
    // and etheos then took any password for that account.
    const std::string bcrypt = "$2y$04$CCCCCCCCCCCCCCCCCCCCC.Z.CamBxenusdW9gQq00ejt2U002moNS";
    EoservSource source;
    source.exec("ALTER TABLE accounts ADD COLUMN password_version INTEGER NOT NULL DEFAULT 2");
    source.account("alice");
    source.account("abcdefghijkl");
    source.exec("UPDATE accounts SET password = '" + bcrypt + "'");
    imp::Options o = options();
    o.salt = std::string(60, 's');
    const Result r = convert(source, o);
    ASSERT_EQ(r.rows.passwords.size(), 1U);
    EXPECT_EQ(r.rows.passwords[0].ident, std::stoll(field(named(r.rows.accounts, "alice", "account"), "ident")));
    const auto reset = issues(r.report, "password_reset_required");
    ASSERT_EQ(reset.size(), 1U);
    EXPECT_EQ(r.report.passwords.at("reset_required"), 1U);
}

// The login checks a carried value on the server's thread: a bcrypt cost past 16 could stall it, and a PasswordSalt
// longer than endl_import_passwords.salt would be cut there, so neither is carried
TEST(ImportEoserv, AValueTooCostlyToCheckOrASaltTooLongToStoreNeedsAReset)
{
    const std::string costly = "$2y$17$CCCCCCCCCCCCCCCCCCCCC.Z.CamBxenusdW9gQq00ejt2U002moNS";
    EoservSource source;
    source.exec("ALTER TABLE accounts ADD COLUMN password_version INTEGER NOT NULL DEFAULT 2");
    source.account("alice");
    source.exec("UPDATE accounts SET password = '" + costly + "'");
    Result r = convert(source);
    EXPECT_TRUE(r.rows.passwords.empty());
    auto reset = issues(r.report, "password_reset_required");
    ASSERT_EQ(reset.size(), 1U);
    EXPECT_NE(reset[0].detail.find("bcrypt cost is 17"), std::string::npos) << reset[0].detail;
    EoservSource sha;
    sha.account("alice");
    imp::Options o = options();
    o.salt = std::string(256, 's');
    r = convert(sha, o);
    EXPECT_TRUE(r.rows.passwords.empty());
    reset = issues(r.report, "password_reset_required");
    ASSERT_EQ(reset.size(), 1U);
    EXPECT_NE(reset[0].detail.find("PasswordSalt is 256 bytes"), std::string::npos) << reset[0].detail;
}

TEST(ImportEoserv, AnEtheosValueOfNoKnownShapeNeedsAReset)
{
    EoservSource source;
    source.exec("ALTER TABLE accounts ADD COLUMN password_version INTEGER NOT NULL DEFAULT 2");
    source.account("alice"); // a SHA-256 digest under version 2
    source.account("bob");
    source.exec("UPDATE accounts SET password_version = 3 WHERE username = 'bob'");
    const Result r = convert(source);
    EXPECT_TRUE(r.rows.passwords.empty());
    EXPECT_EQ(issues(r.report, "password_reset_required").size(), 2U);
}

// -- characters (1.3)

TEST(ImportEoserv, ACharacterTakesTheOriginalsColumns)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice",
                     "title = 'Brave', admin = 2, class = 3, gender = 1, race = 2, hairstyle = 5, haircolor = 4, "
                     "map = 5, x = 10, y = 11, direction = 3, level = 12, exp = 9999, hp = 40, tp = 30, str = 7, "
                     "int = 6, wis = 5, agi = 4, con = 3, cha = 2, statpoints = 9, skillpoints = 8, karma = 1500, "
                     "sitting = 2, bankmax = 3, goldbank = 4321, usage = 77, partner = 'Mary'");
    const Result r = convert(source);
    ASSERT_EQ(r.rows.characters.size(), 1U);
    const auto& c = r.rows.characters[0];
    EXPECT_EQ(field(c, "ident_account"), "1");
    EXPECT_EQ(field(c, "name"), "hero");
    EXPECT_EQ(field(c, "title"), "Brave");
    EXPECT_EQ(field(c, "privilege"), "2");
    EXPECT_EQ(field(c, "ident_class"), "3");
    EXPECT_EQ(field(c, "gender"), "1");
    EXPECT_EQ(field(c, "skincolor"), "2");
    EXPECT_EQ(field(c, "hairmodal"), "5");
    EXPECT_EQ(field(c, "haircolor"), "4");
    EXPECT_EQ(field(c, "nav_map"), "5");
    EXPECT_EQ(field(c, "nav_x"), "10");
    EXPECT_EQ(field(c, "nav_y"), "11");
    EXPECT_EQ(field(c, "nav_direction"), "3");
    EXPECT_EQ(field(c, "level"), "12");
    EXPECT_EQ(field(c, "experience"), "9999");
    EXPECT_EQ(field(c, "hp_now"), "40");
    EXPECT_EQ(field(c, "mp_now"), "30");
    EXPECT_EQ(field(c, "stat_strenght"), "7");
    EXPECT_EQ(field(c, "stat_intelligence"), "6");
    EXPECT_EQ(field(c, "stat_wisdom"), "5");
    EXPECT_EQ(field(c, "stat_agility"), "4");
    EXPECT_EQ(field(c, "stat_constitution"), "3");
    EXPECT_EQ(field(c, "stat_charisma"), "2");
    EXPECT_EQ(field(c, "stat_points"), "9");
    EXPECT_EQ(field(c, "skill_points"), "8");
    EXPECT_EQ(field(c, "alignment_good"), "500"); // karma - 1000
    EXPECT_EQ(field(c, "sitting"), "2");
    EXPECT_EQ(field(c, "locker_bank"), "3");
    EXPECT_EQ(field(c, "money_bank"), "4321");
    EXPECT_EQ(field(c, "clientusge"), "77");
    EXPECT_EQ(field(c, "partner"), "mary");
    EXPECT_EQ(field(c, "signup"), "2023-11-14"); // the account's
    EXPECT_EQ(field(c, "online"), "0");
    const imp::BaseStats base = imp::LevelBase(12);
    EXPECT_EQ(field(c, "hp_max"), std::to_string(base.hp));
    EXPECT_EQ(field(c, "mp_max"), std::to_string(base.tp));
    EXPECT_EQ(field(c, "sp_max"), std::to_string(base.sp));
}

TEST(ImportEoserv, TheBaseHpTpAndSpAreTheOriginalsLevelUpsWithEverySecondRandomOne)
{
    EXPECT_EQ(imp::LevelBase(0).hp, 10);
    EXPECT_EQ(imp::LevelBase(0).tp, 10);
    EXPECT_EQ(imp::LevelBase(0).sp, 20);
    // level 1: +2 hp, +0 random, +0 bonus; level 2: +2, +1; levels 10 and on add level / 10 more hp
    EXPECT_EQ(imp::LevelBase(1).hp, 12);
    EXPECT_EQ(imp::LevelBase(2).hp, 15);
    EXPECT_EQ(imp::LevelBase(2).tp, 15);
    EXPECT_EQ(imp::LevelBase(2).sp, 22);
    int hp = 10;
    int sp = 20;
    for (int l = 1; l <= 25; ++l) {
        hp += 2 + (l % 2 == 0 ? 1 : 0) + l / 10;
        sp += 1 + l / 20;
    }
    EXPECT_EQ(imp::LevelBase(25).hp, hp);
    EXPECT_EQ(imp::LevelBase(25).sp, sp);
    EXPECT_EQ(imp::LevelBase(250).hp, imp::LevelBase(250).hp); // deterministic
}

TEST(ImportEoserv, TheReplayedBaseStatsAreReportedOnceAsAnEstimate)
{
    EoservSource source;
    source.account("alice");
    source.character("one", "alice", "level = 5");
    source.character("two", "alice", "level = 40");
    source.character("ghost", "nobody");
    const Result r = convert(source);
    const auto estimated = issues(r.report, "base_stats_estimated");
    ASSERT_EQ(estimated.size(), 1U);
    EXPECT_EQ(imp::SeverityOf("base_stats_estimated"), imp::Severity::Info);
    EXPECT_NE(estimated[0].detail.find("of 2 character(s)"), std::string::npos) << estimated[0].detail;
    EXPECT_NE(estimated[0].detail.find("hp 2 + r + level/10"), std::string::npos);

    EoservSource none;
    none.account("bob");
    EXPECT_TRUE(issues(convert(none).report, "base_stats_estimated").empty()) << "no character, no estimate";
}

TEST(ImportEoserv, ClassZeroBecomesOneAndKarmaIsHeldToTheOriginalsRange)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice", "karma = 2500");
    const Result r = convert(source);
    const auto& c = r.rows.characters[0];
    EXPECT_EQ(field(c, "ident_class"), "1");
    EXPECT_EQ(issues(r.report, "defaulted").size(), 1U);
    EXPECT_EQ(field(c, "alignment_good"), "1000");
    EXPECT_EQ(issues(r.report, "value_clamped").size(), 1U);
}

TEST(ImportEoserv, ALevelPastTwoHundredFiftyIsClampedAsALoss)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice", "level = 300");
    const Result r = convert(source);
    EXPECT_EQ(field(r.rows.characters[0], "level"), "250");
    EXPECT_EQ(issues(r.report, "level_clamped").size(), 1U);
}

TEST(ImportEoserv, ThePaperdollGoesToTheOriginalsColumnsInEoservsOrder)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice", "paperdoll = '1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,'");
    const Result r = convert(source);
    const auto& c = r.rows.characters[0];
    const char* columns[] = {"eq_boots",    "eq_pants",    "eq_gloves",   "eq_belt",     "eq_armor",
                             "eq_necklage", "eq_hat",      "eq_shield",   "eq_weapon",   "eq_ring_l",
                             "eq_ring_r",   "eq_armlet_l", "eq_armlet_r", "eq_bracer_l", "eq_bracer_r"};
    for (int i = 0; i < 15; ++i) {
        EXPECT_EQ(field(c, columns[i]), std::to_string(i + 1)) << columns[i];
    }
}

TEST(ImportEoserv, ListsAreWrittenAsTheOriginalSavesThem)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice", "inventory = '1,500;7,2;', bank = '9,1;', spells = '3,4;'");
    const Result r = convert(source);
    const auto& c = r.rows.characters[0];
    EXPECT_EQ(field(c, "invblob"), "1:500:7:2:EOF");
    EXPECT_EQ(field(c, "invblob2"), "");
    EXPECT_EQ(field(c, "invblob3"), "9:1:EOF");
    EXPECT_EQ(field(c, "skillblob"), "3:4:EOF");
    EXPECT_EQ(field(c, "questcache"), "EOF");
    EXPECT_EQ(field(c, "questblob"), "EOF");
}

TEST(ImportEoserv, ALongListGoesOnInItsSecondColumnAndWhatDoesNotFitIsALoss)
{
    std::vector<std::pair<long long, long long>> entries;
    entries.reserve(60);
    for (int i = 0; i < 60; ++i) {
        entries.emplace_back(1000 + i, 100000 + i); // "1000:100000:" is 12 bytes: 42 fit in 510 with "EOF"
    }
    std::vector<std::pair<long long, long long>> lost;
    const auto [first, second] = imp::OriginalBlob(entries, lost);
    EXPECT_EQ(first.size(), 255U);
    EXPECT_EQ(first.size() + second.size(), 42U * 12U + 3U);
    EXPECT_EQ((first + second).substr(first.size() + second.size() - 3), "EOF");
    ASSERT_EQ(lost.size(), 18U);
    EXPECT_EQ(lost.front(), std::make_pair(1042LL, 100042LL));

    EoservSource source;
    source.account("alice");
    std::string bank;
    for (const auto& [id, n] : entries) {
        bank += std::to_string(id) + "," + std::to_string(n) + ";";
    }
    source.character("hero", "alice", "bank = '" + bank + "'");
    const Result r = convert(source);
    const auto overflow = issues(r.report, "blob_overflow");
    ASSERT_EQ(overflow.size(), 1U);
    EXPECT_EQ(overflow[0].field, "bank");
    EXPECT_EQ(overflow[0].lost.size(), 18U);
}

TEST(ImportEoserv, AGoldStackPastTheOriginalsLimitIsHeldToItAndEntriesEoservDiscardsAreLeftOut)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice", "inventory = '1,5000000;0,3;8,0;70000,1;'");
    const Result r = convert(source);
    EXPECT_EQ(field(r.rows.characters[0], "invblob"), "1:2000000:EOF");
    const auto clamped = issues(r.report, "value_clamped");
    ASSERT_EQ(clamped.size(), 1U);
    EXPECT_EQ(clamped[0].field, "inventory gold");
}

TEST(ImportEoserv, ItemIdsPastTheWorldsPubsAreWarnedOfAndKept)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice", "inventory = '5,1;900,1;', spells = '40,1;'");
    imp::Options o = options();
    o.world.given = true;
    o.world.pubCounts = {{"eif", 100}, {"esf", 30}};
    const Result r = convert(source, o);
    EXPECT_EQ(issues(r.report, "item_unknown").size(), 2U);
    EXPECT_EQ(field(r.rows.characters[0], "invblob"), "5:1:900:1:EOF");
}

TEST(ImportEoserv, AHomeIsItsInnsIndexFromTheWorldMap)
{
    EoservSource source;
    source.account("alice");
    source.character("one", "alice", "home = 'Aeven'");
    source.character("two", "alice", "home = 'Nowhere'");
    source.character("three", "alice");
    imp::Options o = options();
    o.world.given = true;
    o.world.defaultHome = 0;
    o.world.homes = {{"aeven", 2}};
    const Result r = convert(source, o);
    EXPECT_EQ(field(r.rows.characters[0], "citizenship"), "2");
    EXPECT_EQ(field(r.rows.characters[1], "citizenship"), "0");
    EXPECT_EQ(field(r.rows.characters[2], "citizenship"), "0");
    EXPECT_EQ(issues(r.report, "home_unknown").size(), 1U);
}

TEST(ImportEoserv, AGuildMemberGetsTheTagTheNameAndTheRankWithTheFounderAsRankOne)
{
    EoservSource source;
    source.account("alice");
    source.exec("INSERT INTO guilds VALUES ('ABC', 'The Guild', 'About us', 1700000000, "
                "'Leader,Second,Third,Fourth,Fifth,Sixth,Seventh,Eighth,Ninth,', 250)");
    source.character("boss", "alice", "guild = 'ABC', guild_rank = 0, guild_rank_string = 'Leader'");
    source.character("member", "alice", "guild = 'ABC', guild_rank = 4, guild_rank_string = 'Fourth'");
    source.character("lost", "alice", "guild = 'XYZ', guild_rank = 2");
    const Result r = convert(source);
    ASSERT_EQ(r.rows.guilds.size(), 1U);
    const auto& g = r.rows.guilds[0];
    EXPECT_EQ(field(g, "tag"), "ABC");
    EXPECT_EQ(field(g, "name"), "The Guild");
    EXPECT_EQ(field(g, "description"), "About us");
    EXPECT_EQ(field(g, "money"), "250");
    EXPECT_EQ(field(g, "signup"), "2023-11-14");
    EXPECT_EQ(field(g, "rank1"), "Leader");
    EXPECT_EQ(field(g, "rank9"), "Ninth");
    const auto& boss = named(r.rows.characters, "boss");
    EXPECT_EQ(field(boss, "ident_guild"), "ABC");
    EXPECT_EQ(field(boss, "guild"), "The Guild");
    EXPECT_EQ(field(boss, "ident_rank"), "1");
    EXPECT_EQ(field(boss, "rank"), "Leader");
    EXPECT_EQ(field(named(r.rows.characters, "member"), "ident_rank"), "4");
    EXPECT_EQ(field(named(r.rows.characters, "lost"), "ident_guild"), "");
    EXPECT_EQ(issues(r.report, "guild_missing").size(), 1U);
}

TEST(ImportEoserv, TextLongerThanTheOriginalsColumnIsCutAsALoss)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice", "title = 'a title of more than sixteen'");
    const Result r = convert(source);
    EXPECT_EQ(field(r.rows.characters[0], "title"), "a title of more ");
    EXPECT_EQ(issues(r.report, "text_truncated").size(), 1U);
}

TEST(ImportEoserv, AnOrphanCharacterIsALossThatNamesItsAccount)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "nobody");
    source.exec("INSERT INTO characters (name, account) VALUES ('ghost', NULL)");
    const Result r = convert(source);
    EXPECT_TRUE(r.rows.characters.empty());
    const auto orphans = issues(r.report, "character_orphaned");
    ASSERT_EQ(orphans.size(), 2U);
    EXPECT_EQ(orphans[0].key, "name=ghost");
    EXPECT_NE(orphans[0].detail.find("NULL"), std::string::npos);
    EXPECT_EQ(orphans[1].key, "name=hero");
    EXPECT_NE(orphans[1].detail.find("nobody"), std::string::npos);
    EXPECT_EQ(r.report.counts.at("characters").skipped, 2U);
}

TEST(ImportEoserv, AFourthCharacterAndALongNameAreWarnedOf)
{
    EoservSource source;
    source.account("alice");
    for (const char* name : {"aaaa", "bbbb", "cccc", "abcdefghijklmn"}) {
        source.character(name, "alice");
    }
    const Result r = convert(source);
    EXPECT_EQ(r.rows.characters.size(), 4U);
    EXPECT_EQ(issues(r.report, "over_slot_limit").size(), 1U);
    EXPECT_EQ(issues(r.report, "name_too_long_for_client").size(), 1U);
}

TEST(ImportEoserv, WhatTheOriginalHasNoPlaceForIsDroppedAsALoss)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice",
                     "fiance = 'mary', hidden = 1, nointeract = 1, vars = 'x=1', quest = '1,begin,{};'");
    source.exec("INSERT INTO reports VALUES ('a', 'b', 'c', 1, 'log')");
    const Result r = convert(source);
    EXPECT_EQ(issues(r.report, "field_dropped").size(), 4U);
    EXPECT_EQ(issues(r.report, "quest_progress_dropped").size(), 1U);
    const auto tables = issues(r.report, "table_not_carried");
    ASSERT_EQ(tables.size(), 1U);
    EXPECT_EQ(tables[0].key, "table=reports");
}

// 6.3: EOSERV's quests ("id,state,{progress};", QuestSerialize) through world-map.json's translated quests
imp::Options withQuests()
{
    imp::Options o = options();
    o.world.given = true;
    for (long long sourceId = 1; sourceId <= 5; ++sourceId) {
        imp::WorldQuest q;
        q.id = 30 + sourceId;
        q.version = 3;
        q.states = {{"begin", 0}, {"killrats", 1}, {"finish", 2}};
        q.counters = {{"killrats", 2}};
        o.world.questMap[sourceId] = q;
    }
    o.world.quests = 5;
    return o;
}

TEST(ImportEoserv, AQuestIsCarriedAtItsStateByNameWithItsKillCount)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice", "quest = '1,killrats,{killednpcs/5=3};2,begin,{};'");
    const Result r = convert(source, withQuests());
    const auto& hero = named(r.rows.characters, "hero");
    EXPECT_EQ(field(hero, "questcache"), "31:1:3:0:0:3:0:0:32:0:3:0:0:0:0:0:EOF");
    EXPECT_EQ(field(hero, "questblob"), "EOF");
    EXPECT_TRUE(issues(r.report, "quest_progress_dropped").empty());
    EXPECT_TRUE(issues(r.report, "quest_counter_reset").empty());
}

TEST(ImportEoserv, AnEndedQuestIsHistoryAndADoneOneStartsAgain)
{
    // End sets "end": the original's history; Reset with a daily count and ResetDaily set "done": neither active
    // nor ended, so the original starts it again (quest.cpp DoAction)
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice", "quest = '1,end,{};2,done,{c=1,d=19700};3,END,{};3,end,{}'");
    const Result r = convert(source, withQuests());
    const auto& hero = named(r.rows.characters, "hero");
    EXPECT_EQ(field(hero, "questcache"), "EOF");
    EXPECT_EQ(field(hero, "questblob"), "31:33:EOF");
    EXPECT_EQ(field(hero, "questblob2"), "");
    EXPECT_TRUE(issues(r.report, "quest_progress_dropped").empty());
}

TEST(ImportEoserv, QuestProgressTheOriginalCannotHoldIsReported)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "alice",
                     "quest = '1,killrats,{killednpcs/5=3,killednpcs/6=1};2,begin,{killedplayers=2,useditem/7=4};"
                     "3,nowhere,{};4,begin;5,begin,not-progress;9,begin,{}'");
    const Result r = convert(source, withQuests());
    const auto& hero = named(r.rows.characters, "hero");
    // 1 and 2 at their states without the counts; 4 and 5 as EOSERV reads them, with no progress
    EXPECT_EQ(field(hero, "questcache"), "31:1:3:0:0:0:0:0:32:0:3:0:0:0:0:0:34:0:3:0:0:0:0:0:35:0:3:0:0:0:0:0:EOF");
    const auto reset = issues(r.report, "quest_counter_reset");
    ASSERT_EQ(reset.size(), 3U);
    EXPECT_NE(reset[0].detail.find("quest 1: its NPC kill counts start at 0"), std::string::npos) << reset[0].detail;
    EXPECT_NE(reset[1].detail.find("quest 2: its player kill count 2 starts at 0"), std::string::npos);
    EXPECT_NE(reset[2].detail.find("quest 2: the original keeps no useditem/7=4"), std::string::npos);
    const auto dropped = issues(r.report, "quest_progress_dropped");
    ASSERT_EQ(dropped.size(), 2U);
    EXPECT_NE(dropped[0].detail.find("quest 3: its state nowhere is not in the translated quest"), std::string::npos);
    EXPECT_NE(dropped[1].detail.find("quest 9 was not translated"), std::string::npos);
    EXPECT_EQ(dropped[1].field, "quest");
}

// -- bans (1.6)

TEST(ImportEoserv, EachKindOfBanGoesWhereTheOriginalKeepsIt)
{
    EoservSource source;
    source.account("alice", "pw", 555);
    source.account("bob", "pw", 777);
    source.account("carol", "pw", 555);
    // username: the account ban; ip + hdid: a permanent ban row; hdid alone: not carried, the accounts named
    const auto ip = static_cast<long long>((10ULL << 24U) | (20ULL << 16U) | (30ULL << 8U) | 40ULL);
    source.exec("INSERT INTO bans VALUES (NULL, NULL, 'bob', 'admin', 0)");
    source.exec("INSERT INTO bans VALUES (" + std::to_string(ip) + ", 999, NULL, 'admin', 0)");
    source.exec("INSERT INTO bans VALUES (NULL, 555, NULL, 'admin', 0)");
    const Result r = convert(source);
    EXPECT_EQ(field(r.rows.accounts[0], "banned"), "0");
    EXPECT_EQ(field(r.rows.accounts[1], "banned"), "1");
    EXPECT_EQ(field(r.rows.accounts[2], "banned"), "0"); // never banned for sharing the hdid
    ASSERT_EQ(r.rows.banlist.size(), 1U);
    EXPECT_EQ(field(r.rows.banlist[0], "ipaddress"), "10.20.30.40");
    EXPECT_EQ(field(r.rows.banlist[0], "serial_h"), "999");
    EXPECT_EQ(field(r.rows.banlist[0], "permanent"), "1");
    EXPECT_EQ(field(r.rows.banlist[0], "executor"), "admin");
    const auto hdid = issues(r.report, "ban_hdid_not_carried");
    ASSERT_EQ(hdid.size(), 1U);
    EXPECT_NE(hdid[0].detail.find("555"), std::string::npos);
    EXPECT_NE(hdid[0].detail.find("admin"), std::string::npos);
    EXPECT_NE(hdid[0].detail.find("alice, carol"), std::string::npos);
    EXPECT_EQ(hdid[0].detail.find("bob"), std::string::npos);
}

TEST(ImportEoserv, ATimedBanIsNotCarriedAndAnExpiredOneIsSkipped)
{
    EoservSource source;
    source.account("alice");
    source.exec("INSERT INTO bans VALUES (NULL, NULL, 'alice', 'admin', " + std::to_string(kNow + 3600) + ")");
    source.exec("INSERT INTO bans VALUES (NULL, NULL, 'alice', 'admin', " + std::to_string(kNow - 3600) + ")");
    const Result r = convert(source);
    EXPECT_EQ(field(r.rows.accounts[0], "banned"), "0");
    EXPECT_EQ(issues(r.report, "ban_timed_not_carried").size(), 1U);
    EXPECT_EQ(issues(r.report, "ban_expired_skipped").size(), 1U);
}

// -- the rows in the original's tables

TEST(ImportEoserv, TheConvertedRowsGoIntoTheOriginalsSchemaUnchanged)
{
    EoservSource source;
    source.account("alice");
    source.exec("INSERT INTO guilds VALUES ('ABC', 'The Guild', '', 1700000000, '', 0)");
    source.character("hero", "alice", "guild = 'ABC', guild_rank = 1, inventory = '1,10;'");
    const auto ip = static_cast<long long>((1ULL << 24U) | (2ULL << 16U) | (3ULL << 8U) | 4ULL);
    source.exec("INSERT INTO bans VALUES (" + std::to_string(ip) + ", NULL, NULL, 'gm', 0)");
    const Result r = convert(source);
    const fs::path target = source.dir() / "endless_db.sqlite";
    verity::db::CreateSqliteDatabase(target.string(), kVeritySqliteSchema);
    auto c = verity::db::MakeSqliteConnection(target.string());
    c->open();
    verity::db::AddPasswordHashColumn(*c);
    verity::db::CreateImportTables(*c);
    imp::WriteConverted(*c, r.rows);
    const auto character = c->query("SELECT name, ident_account, invblob, ident_guild, guild, level FROM "
                                    "endl_characters");
    ASSERT_EQ(character->rows.size(), 1U);
    EXPECT_EQ(character->rows[0][0].value_or(""), "hero");
    EXPECT_EQ(character->rows[0][2].value_or(""), "1:10:EOF");
    EXPECT_EQ(character->rows[0][4].value_or(""), "The Guild");
    const auto account = c->query("SELECT account, password, password_hash, signup FROM endl_accounts");
    EXPECT_EQ(account->rows[0][0].value_or(""), "alice");
    EXPECT_FALSE(account->rows[0][2].has_value());
    EXPECT_EQ(account->rows[0][3].value_or(""), "2023-11-14");
    const auto ban = c->query("SELECT ipaddress, permanent FROM endl_banlist");
    EXPECT_EQ(ban->rows[0][0].value_or(""), "1.2.3.4");
    const auto carried = verity::db::TakeImportedPasswords(*c);
    ASSERT_EQ(carried.size(), 1U);
    EXPECT_EQ(carried[0].account, "alice");
    EXPECT_EQ(carried[0].scheme, "eoserv-sha256");
}

TEST(ImportEoserv, StartUpForgetsTheCarriedPasswordsOfAccountsThatHaveAHash)
{
    EoservSource source;
    source.account("alice");
    source.account("bob");
    const Result r = convert(source);
    const fs::path target = source.dir() / "endless_db.sqlite";
    verity::db::CreateSqliteDatabase(target.string(), kVeritySqliteSchema);
    auto c = verity::db::MakeSqliteConnection(target.string());
    c->open();
    verity::db::AddPasswordHashColumn(*c);
    verity::db::CreateImportTables(*c);
    imp::WriteConverted(*c, r.rows);
    c->exec("UPDATE endl_accounts SET password_hash = '$argon2id$x' WHERE account = 'alice'");
    const auto carried = verity::db::TakeImportedPasswords(*c);
    ASSERT_EQ(carried.size(), 1U);
    EXPECT_EQ(carried[0].account, "bob");
    EXPECT_EQ(c->query("SELECT COUNT(*) FROM endl_import_passwords")->rows[0][0].value_or(""), "1");
}

// -- the other inputs

TEST(ImportEoserv, ADumpIsReadAsTheSameRows)
{
    EoservSource source;
    const fs::path dump = source.dir() / "dump.sql";
    {
        std::ofstream out(dump, std::ios::binary);
        out << "/*!40101 SET NAMES utf8mb4 */;\n"
               "CREATE TABLE `accounts` (\n  `username` varchar(16) NOT NULL,\n  `password` char(64) NOT NULL,\n"
               "  `fullname` varchar(64) NOT NULL,\n  `location` varchar(64) NOT NULL,\n  `email` varchar(64) NOT "
               "NULL,\n"
               "  `computer` varchar(64) NOT NULL,\n  `hdid` int(11) NOT NULL,\n  `regip` varchar(15) NOT NULL,\n"
               "  `lastip` varchar(15) DEFAULT NULL,\n  `created` int(11) NOT NULL,\n  `lastused` int(11) DEFAULT "
               "NULL,\n"
               "  PRIMARY KEY (`username`)\n) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;\n"
               "INSERT INTO `accounts` VALUES ('alice','"
            << verity::security::Sha256Hex("pepperaliceSecret#1")
            << "','J\xC3\xBCrgen \xE2\x82\xAC \xE6\x9D\xB1','','','pc',1,'1.2.3.4',NULL,1700000000,NULL);\n";
    }
    const imp::Source s = imp::ReadDumpSource(dump.string());
    EXPECT_EQ(s.textEncoding, "utf-8");
    ASSERT_NE(s.table("accounts"), nullptr);
    EXPECT_EQ(s.table("accounts")->columns.size(), 11U);
    ASSERT_EQ(s.table("accounts")->rows.size(), 1U);
}

// mysqldump --replace writes the rows as REPLACE INTO: the same rows. A statement that changes rows any other way is
// refused, as the rows it would leave cannot be read without running it.
TEST(ImportEoserv, ADumpsReplaceStatementsAreItsRowsAndAnUpdateIsRefused)
{
    EoservSource source;
    const fs::path dump = source.dir() / "dump.sql";
    const std::string head =
        "/*!40101 SET NAMES utf8mb4 */;\n"
        "CREATE TABLE `accounts` (\n  `username` varchar(16) NOT NULL,\n  `hdid` int(11) NOT NULL\n);\n";
    std::ofstream(dump, std::ios::binary) << head << "REPLACE INTO `accounts` VALUES ('alice',1),('bob',2);\n";
    const imp::Source s = imp::ReadDumpSource(dump.string());
    ASSERT_NE(s.table("accounts"), nullptr);
    EXPECT_EQ(s.table("accounts")->rows.size(), 2U);
    std::ofstream(dump, std::ios::binary) << head << "INSERT INTO `accounts` VALUES ('alice',1);\n"
                                          << "UPDATE `accounts` SET hdid = 5;\n";
    EXPECT_THROW(imp::ReadDumpSource(dump.string()), imp::SourceError);
}

// A dump is read by its words, never by text inside a name or a string: "values" in a table's name, an escaped quote
// in a column's comment. An INSERT naming only some columns, or a _binary value (a dump made without --hex-blob), is
// refused: the rows it would give are not the source's.
TEST(ImportEoserv, ADumpIsReadByItsWordsAndWhatItCannotReadWholeIsRefused)
{
    EoservSource source;
    const fs::path dump = source.dir() / "dump.sql";
    const std::string head = "/*!40101 SET NAMES utf8mb4 */;\n"
                             "CREATE TABLE `oldvalues` (\n  `id` int(11) NOT NULL COMMENT 'it\\'s, the id',\n"
                             "  `note` varchar(8)\n);\n";
    std::ofstream(dump, std::ios::binary) << head << "INSERT INTO `oldvalues` VALUES (1,'a'),(2,'b');\n";
    const imp::Source s = imp::ReadDumpSource(dump.string());
    ASSERT_NE(s.table("oldvalues"), nullptr);
    EXPECT_EQ(s.table("oldvalues")->columns, (std::vector<std::string>{"id", "note"}));
    EXPECT_EQ(s.table("oldvalues")->rows.size(), 2U);
    std::ofstream(dump, std::ios::binary) << head << "INSERT INTO `oldvalues` (`id`) VALUES (1);\n";
    EXPECT_THROW(imp::ReadDumpSource(dump.string()), imp::SourceError);
    std::ofstream(dump, std::ios::binary) << head << "INSERT INTO `oldvalues` VALUES (1,_binary 'a');\n";
    EXPECT_THROW(imp::ReadDumpSource(dump.string()), imp::SourceError);
}

// verity-dbtool import and verify read verity-dbtool's own dumps, and take an empty unquoted value as "", as their
// parser did before it was shared with import-eoserv, which refuses it
TEST(ImportEoserv, AnEmptyUnquotedValueIsKeptOnlyWhereAsked)
{
    const std::string insert = "INSERT INTO `t` VALUES (1,,2)";
    const auto rows = imp::InsertRows(insert, imp::EmptyValues::Kept);
    ASSERT_EQ(rows.size(), 1U);
    EXPECT_EQ(rows[0], (imp::Row{std::string("1"), std::string(), std::string("2")}));
    EXPECT_THROW(imp::InsertRows(insert), imp::SourceError);
}

// A number column holding text that is no whole number is reported, never read silently
TEST(ImportEoserv, ANumberThatIsNotWholeIsReported)
{
    EoservSource source;
    source.account("alice");
    source.exec("UPDATE accounts SET created = '12abc' WHERE username = 'alice'");
    const Result r = convert(source);
    const auto clamped = issues(r.report, "value_clamped");
    ASSERT_EQ(clamped.size(), 1U); // read for the account and for its signup date, reported once
    EXPECT_EQ(clamped[0].table, "accounts");
    EXPECT_EQ(clamped[0].key, "row=1");
    EXPECT_EQ(clamped[0].field, "created");
    EXPECT_NE(clamped[0].detail.find("12abc is not a whole number: read as 12"), std::string::npos)
        << clamped[0].detail;
}

// An accounts table with no rows (a dump made with --no-data) imports nothing: a loss, never a quiet success
TEST(ImportEoserv, AnEmptyAccountsTableIsALoss)
{
    EoservSource source;
    imp::Source s = source.read();
    imp::Report report;
    ASSERT_TRUE(imp::DetectSchema(s, "", report));
    imp::Convert(s, options(), report);
    const auto empty = issues(report, "source_empty");
    ASSERT_EQ(empty.size(), 1U);
    EXPECT_EQ(empty[0].table, "accounts");
    EXPECT_EQ(imp::SeverityOf("source_empty"), imp::Severity::Loss);
    source.account("alice");
    imp::Report full;
    s = source.read();
    ASSERT_TRUE(imp::DetectSchema(s, "", full));
    imp::Convert(s, options(), full);
    EXPECT_TRUE(issues(full, "source_empty").empty());
}

// csv:DIR (1.1, etheos on SQL Server): RFC 4180 records; an unquoted empty field is NULL, "" the empty string
TEST(ImportEoserv, CsvRecordsFollowRfc4180)
{
    const auto records =
        imp::CsvRecords("a,b,c\r\n\"x, y\",\"say \"\"hi\"\"\",\r\n\"two\nlines\",,\"\"\n\n1,2,3", "t.csv");
    ASSERT_EQ(records.size(), 4U);
    EXPECT_EQ(records[1][0].value_or("NULL"), "x, y");
    EXPECT_EQ(records[1][1].value_or("NULL"), "say \"hi\"");
    EXPECT_FALSE(records[1][2].has_value());
    EXPECT_EQ(records[2][0].value_or("NULL"), "two\nlines");
    EXPECT_FALSE(records[2][1].has_value());
    EXPECT_EQ(records[2][2].value_or("NULL"), "");
    EXPECT_EQ(records[3][2].value_or("NULL"), "3");
    EXPECT_THROW(imp::CsvRecords("a,b\n\"open,x\n", "t.csv"), imp::SourceError);
    EXPECT_THROW(imp::CsvRecords("a,b\n\"x\"y,z\n", "t.csv"), imp::SourceError);
    EXPECT_THROW(imp::CsvRecords("a,b\nx\"y,z\n", "t.csv"), imp::SourceError);
}

TEST(ImportEoserv, ACsvFolderIsReadAsTheTablesItsFilesName)
{
    EoservSource source;
    const fs::path dir = source.dir() / "export";
    fs::create_directories(dir);
    auto write = [&](const char* name, const std::string& bytes) {
        std::ofstream(dir / name, std::ios::binary) << bytes;
    };
    // as PowerShell 7's Export-Csv -Encoding utf8BOM -UseQuotes AsNeeded writes it
    write("Accounts.csv", "\xEF\xBB\xBFusername,password,fullname,lastip,password_version\r\n"
                          "alice,abc,J\xC3\xBCrgen,,1\r\n");
    write("bans.csv", "\xEF\xBB\xBF#TYPE System.Data.DataRow\r\nip,hdid,username,setter,expires\r\n,,bob,alice,0\r\n");
    write("notes.txt", "not read");
    const imp::Source s = imp::ReadSource("csv:" + dir.string());
    EXPECT_EQ(s.engine, "csv");
    EXPECT_EQ(s.textEncoding, "utf-8");
    ASSERT_NE(s.table("accounts"), nullptr);
    EXPECT_EQ(s.table("accounts")->columns.size(), 5U);
    ASSERT_EQ(s.table("accounts")->rows.size(), 1U);
    EXPECT_EQ(s.table("accounts")->rows[0][2].value_or(""), "J\xC3\xBCrgen");
    EXPECT_FALSE(s.table("accounts")->rows[0][3].has_value());
    ASSERT_NE(s.table("bans"), nullptr);
    EXPECT_EQ(s.table("bans")->columns.front(), "ip");
    EXPECT_EQ(s.tables.size(), 2U);

    // without the mark: Windows-1252, as SQL Server's default collation keeps VARCHAR text
    write("Accounts.csv", "username,password,fullname,lastip,password_version\r\nalice,abc,J\xFCrgen,,1\r\n");
    write("bans.csv", "ip,hdid,username,setter,expires\r\n");
    EXPECT_EQ(imp::ReadCsvSource(dir.string()).textEncoding, "cp1252");
    // UTF-8 without the mark cannot be told apart, nor can files that disagree, nor a short record
    write("Accounts.csv", "username,password,fullname,lastip,password_version\r\nalice,abc,J\xC3\xBCrgen,,1\r\n");
    EXPECT_THROW(imp::ReadCsvSource(dir.string()), imp::SourceError);
    write("Accounts.csv", "\xEF\xBB\xBFusername,password\r\nalice,abc\r\n");
    write("bans.csv", "ip,hdid,username,setter,expires\r\n,,b\xF6"
                      "b,alice,0\r\n");
    EXPECT_THROW(imp::ReadCsvSource(dir.string()), imp::SourceError);
    write("bans.csv", "\xEF\xBB\xBFip,hdid,username,setter,expires\r\n,,bob,alice\r\n");
    EXPECT_THROW(imp::ReadCsvSource(dir.string()), imp::SourceError);
    EXPECT_THROW(imp::ReadCsvSource((source.dir() / "none").string()), imp::SourceError);
    // an empty file: a table of no rows, its columns unknown, which the schema check passes over
    write("bans.csv", "\xEF\xBB\xBF");
    write("Accounts.csv", "\xEF\xBB\xBFusername,password,fullname,location,email,computer,hdid,regip,created,"
                          "password_version\r\n");
    write("characters.csv", "");
    const imp::Source empty = imp::ReadCsvSource(dir.string());
    ASSERT_NE(empty.table("characters"), nullptr);
    EXPECT_TRUE(empty.table("characters")->columns.empty());
    imp::Report report;
    EXPECT_TRUE(imp::DetectSchema(empty, "", report));
    EXPECT_EQ(report.sourceKind, "etheos");
}

TEST(ImportEoserv, AUtf8DumpIsWrittenInTheClientsCodePage)
{
    EoservSource source;
    source.account("alice");
    source.exec("UPDATE accounts SET fullname = 'J"
                "\xC3\xBC"
                "rgen "
                "\xE2\x82\xAC"
                " "
                "\xE6\x9D\xB1"
                "'");
    imp::Source s = source.read();
    s.textEncoding = "utf-8";
    imp::Report report;
    ASSERT_TRUE(imp::DetectSchema(s, "", report));
    const imp::Converted rows = imp::Convert(s, options(), report);
    EXPECT_EQ(field(rows.accounts[0], "realname"), std::string("j\xFCrgen \x80 ?"));
    EXPECT_EQ(issues(report, "text_unmappable").size(), 1U);
}

TEST(ImportEoserv, TheSourcesSettingsAreReadAsEoservReadsThem)
{
    EoservSource source;
    const fs::path dir = source.dir() / "server";
    fs::create_directories(dir / "config");
    fs::create_directories(dir / "config_local");
    std::ofstream(dir / "config.ini") << "INCLUDE = ./config/server.ini\nINCLUDE_NOWARN = ./config_local/server.ini\n"
                                         "INCLUDE_NOWARN = ./config.local.ini\n";
    std::ofstream(dir / "config" / "server.ini") << "# the default\nPasswordSalt = ChangeMe\nSeoseCompat = no\n";
    std::ofstream(dir / "config_local" / "server.ini") << "PasswordSalt = a\\tsalt  \n";
    const auto config = verity::tools::ReadEoservConfig(dir.string());
    EXPECT_EQ(config.values().at("PasswordSalt"), "a\tsalt");
    EXPECT_EQ(config.values().at("SeoseCompat"), "no");
    EXPECT_EQ(config.files(), (std::vector<std::string>{"config.ini", "config/server.ini", "config_local/server.ini"}));
    EXPECT_EQ(config.where("PasswordSalt"), "config_local/server.ini");
}

TEST(ImportEoserv, TheWorldMapOfFormatOneIsRead)
{
    EoservSource source;
    const fs::path path = source.dir() / "world-map.json";
    std::ofstream(path) << R"({"format": 1, "source": "eoserv", "default_home": 0,
        "homes": {"Newbland": 0, "aeven": 1}, "quests": {},
        "pub_counts": {"eif": 1200, "enf": 300, "esf": 80, "ecf": 15}})";
    const imp::WorldMap map = imp::ReadWorldMap(path.string());
    EXPECT_EQ(map.homes.at("newbland"), 0);
    EXPECT_EQ(map.homes.at("aeven"), 1);
    EXPECT_EQ(map.pubCounts.at("eif"), 1200);
    std::ofstream(path) << R"({"format": 2})";
    EXPECT_THROW(imp::ReadWorldMap(path.string()), imp::SourceError);
}

TEST(ImportEoserv, TheReportNamesNoPasswordOrSaltAndListsEveryIssue)
{
    EoservSource source;
    source.account("alice");
    source.character("hero", "nobody");
    Result r = convert(source);
    r.report.exitCode = imp::kExitLoss;
    const std::string json = r.report.json();
    EXPECT_EQ(json.find("pepper"), std::string::npos);
    EXPECT_EQ(json.find("$argon2id$"), std::string::npos);
    EXPECT_EQ(json.find(verity::security::Sha256Hex("pepperaliceSecret#1")), std::string::npos);
    EXPECT_EQ(json.find("alice@example.com"), std::string::npos);
    EXPECT_NE(json.find("\"character_orphaned\""), std::string::npos);
    EXPECT_NO_THROW(verity::tools::ParseJson(json));
    EXPECT_EQ(verity::tools::ParseJson(json).find("exit_code")->number, 3);
}

TEST(ImportEoserv, TheFingerprintFollowsTheRowsAndTheOptions)
{
    EoservSource source;
    source.account("alice");
    const std::string a = imp::Fingerprint(source.read(), "x");
    EXPECT_EQ(a, imp::Fingerprint(source.read(), "x"));
    EXPECT_NE(a, imp::Fingerprint(source.read(), "y"));
    source.account("bob");
    EXPECT_NE(a, imp::Fingerprint(source.read(), "x"));
}

TEST(ImportEoserv, TheReportSchemaListsEveryIssueCodeWithItsSeverity)
{
    std::ifstream in(VERITY_IMPORT_REPORT_SCHEMA, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const verity::tools::JsonValue schema = verity::tools::ParseJson(text);
    const verity::tools::JsonValue* severities = schema.find("x-severity");
    ASSERT_NE(severities, nullptr);
    const verity::tools::JsonValue* codes =
        schema.find("properties")->find("issues")->find("items")->find("properties")->find("code")->find("enum");
    ASSERT_NE(codes, nullptr);
    EXPECT_EQ(codes->items.size(), severities->members.size());
    for (const auto& code : codes->items) {
        ASSERT_NE(severities->find(code.text), nullptr) << code.text;
        EXPECT_EQ(severities->find(code.text)->text, imp::SeverityName(imp::SeverityOf(code.text))) << code.text;
    }
    for (const char* code : {"character_orphaned", "ban_hdid_not_carried", "inn_index_conflict", "value_clamped",
                             "vendor_id_assigned", "base_stats_estimated"}) {
        EXPECT_NE(severities->find(code), nullptr) << code;
    }
    EXPECT_THROW(imp::SeverityOf("no_such_code"), std::logic_error);
}

TEST(ImportEoserv, TheAcceptLossSchemaListsEveryLossCode)
{
    std::ifstream in(VERITY_ACCEPT_LOSS_SCHEMA, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const verity::tools::JsonValue schema = verity::tools::ParseJson(text);
    ASSERT_EQ(schema.kind, verity::tools::JsonValue::Kind::Object) << VERITY_ACCEPT_LOSS_SCHEMA;
    const verity::tools::JsonValue* node = &schema;
    for (const char* step : {"properties", "accept", "items", "properties", "code", "enum"}) {
        node = node->find(step);
        ASSERT_NE(node, nullptr) << step;
    }
    const verity::tools::JsonValue* codes = node;
    std::size_t n = 0;
    for (const auto& code : codes->items) {
        EXPECT_EQ(imp::SeverityOf(code.text), imp::Severity::Loss) << code.text;
        ++n;
    }
    std::ifstream reportIn(VERITY_IMPORT_REPORT_SCHEMA, std::ios::binary);
    const std::string reportText{std::istreambuf_iterator<char>(reportIn), std::istreambuf_iterator<char>()};
    std::size_t losses = 0;
    const verity::tools::JsonValue report = verity::tools::ParseJson(reportText); // kept: the loop must not outlive it
    for (const auto& [code, severity] : report.find("x-severity")->members) {
        losses += severity.text == "loss" ? 1u : 0u;
    }
    EXPECT_EQ(n, losses);
}

} // namespace
