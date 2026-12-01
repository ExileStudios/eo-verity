// docs/server/EOSERV_IMPORT.md 9.1: verity-dbtool setup --mysql. Through a fake server: the MySQL 8 refusal (by the
// function, not the version), the latin1 database, every table, a user with the four rights and nothing else, the
// names checked before any SQL, running twice. Against a real MariaDB (VERITY_TEST_MYSQL=host:port, with
// VERITY_TEST_MYSQL_USER and VERITY_TEST_MYSQL_PASSWORD for an admin): the same, and that the user it makes can read
// and write but not create or drop, and that verity-server's resume service starts as that user.
#include "db/Database.h"
#include "resume/Resume.h"
#include "tools/Setup.h"
#include "tools/import/Command.h"
#include "tools/import/Report.h"
#include "verity/tools/OwnerOnlyFile.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

extern const char* const kVeritySqliteSchema;
extern const char* const kVerityMysqlSchema;

namespace {

namespace fs = std::filesystem;
namespace imp = verity::import;
using verity::db::Error;
using verity::db::ResultSet;

// What the fake server knows; shared by every connection the test's Context makes.
struct FakeServer {
    bool decode = true;
    std::set<std::string> tables; // in endless_db
    bool databaseThere = false;
    bool userThere = false;
    std::string userPassword; // what CREATE USER gave it
    bool passwordHash = false;
    std::vector<std::string> grants;
    std::vector<std::string> statements; // every exec, in order
    int connections = 0;
};

std::string lowered(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::unique_ptr<ResultSet> one(const std::string& value)
{
    auto r = std::make_unique<ResultSet>();
    r->names = {"v"};
    r->kinds = {verity::db::FieldKind::Text};
    r->rows.push_back({value});
    return r;
}

class FakeConnection final : public verity::db::Connection {
public:
    FakeConnection(std::shared_ptr<FakeServer> server, verity::db::Config config)
        : server_(std::move(server)), config_(std::move(config))
    {
    }
    void open() override
    {
        ++server_->connections;
        // the admin always gets in; the user only with the password it was made with
        if (config_.user != "root" && (!server_->userThere || config_.password != server_->userPassword)) {
            throw Error("MySQL connect: Access denied for user '" + config_.user + "'");
        }
        open_ = true;
    }
    void close() override { open_ = false; }
    bool isOpen() const override { return open_; }

    std::unique_ptr<ResultSet> query(const std::string& sql) override
    {
        FakeServer& s = *server_;
        if (sql.rfind("SELECT DECODE", 0) == 0) {
            if (!s.decode) {
                throw Error("MySQL query: FUNCTION endless_db.DECODE does not exist"); // MySQL 8's answer
            }
            return one("a");
        }
        if (sql.find("information_schema.TABLES") != std::string::npos) {
            auto r = std::make_unique<ResultSet>();
            r->names = {"TABLE_NAME"};
            for (const auto& t : s.tables) {
                r->rows.push_back({t});
            }
            return r;
        }
        if (sql.find("information_schema.SCHEMATA") != std::string::npos) {
            auto r = std::make_unique<ResultSet>();
            if (s.databaseThere) {
                r->rows.push_back({std::string("latin1")});
            }
            return r;
        }
        if (sql.find("information_schema.COLUMNS") != std::string::npos) {
            return one(s.passwordHash ? "1" : "0");
        }
        if (sql.find("mysql.user") != std::string::npos) {
            return one(s.userThere ? "1" : "0");
        }
        if (sql.rfind("SHOW GRANTS", 0) == 0) {
            auto r = std::make_unique<ResultSet>();
            for (const auto& g : s.grants) {
                r->rows.push_back({g});
            }
            return r;
        }
        if (sql == "SELECT password_hash FROM endl_accounts LIMIT 1") {
            if (!s.passwordHash) {
                throw Error("Unknown column 'password_hash'");
            }
            return std::make_unique<ResultSet>();
        }
        if (sql.rfind("SELECT 1 FROM ", 0) == 0) {
            const std::string table = sql.substr(14, sql.find(' ', 14) - 14);
            if (s.tables.count(table) == 0) {
                throw Error("Table '" + table + "' doesn't exist");
            }
            return std::make_unique<ResultSet>();
        }
        throw Error("the fake server does not know: " + sql);
    }

    long long exec(const std::string& sql) override
    {
        FakeServer& s = *server_;
        s.statements.push_back(sql);
        if (sql.rfind("CREATE DATABASE", 0) == 0) {
            s.databaseThere = true;
        } else if (sql.rfind("CREATE TABLE", 0) == 0) {
            std::string rest = sql.substr(12);
            const std::size_t ifNot = rest.find("IF NOT EXISTS");
            if (ifNot != std::string::npos) {
                rest = rest.substr(ifNot + 13);
            }
            std::string name;
            for (const char c : rest) {
                if (c == '(' || (c == ' ' && !name.empty())) {
                    break;
                }
                if (c != '`' && c != ' ') {
                    name += c;
                }
            }
            s.tables.insert(lowered(name));
        } else if (sql.rfind("ALTER TABLE endl_accounts ADD COLUMN password_hash", 0) == 0) {
            s.passwordHash = true;
        } else if (sql.rfind("CREATE USER", 0) == 0) {
            s.userThere = true;
            const std::string by = "IDENTIFIED BY '";
            const std::size_t at = sql.find(by) + by.size();
            s.userPassword = sql.substr(at, sql.rfind('\'') - at);
            s.grants = {"GRANT USAGE ON *.* TO `verity`@`%`"};
        } else if (sql.rfind("GRANT ", 0) == 0) {
            s.grants.push_back("GRANT SELECT, INSERT, UPDATE, DELETE ON `endless_db`.* TO `verity`@`%`");
        }
        return 0;
    }

private:
    std::shared_ptr<FakeServer> server_;
    verity::db::Config config_;
    bool open_ = false;
};

struct Outcome {
    int code = 0;
    std::string out;
    std::string err;
};

class SetupMysql : public ::testing::Test {
protected:
    SetupMysql()
    {
        std::random_device random;
        dir_ = fs::temp_directory_path() / ("verity-setup-test-" + std::to_string(random()));
        fs::create_directories(dir_);
        env_["VERITY_SETUP_ADMIN_PASSWORD"] = "admin-secret";
    }
    ~SetupMysql() override
    {
        try {
            std::error_code ignored;
            fs::remove_all(dir_, ignored);
        } catch (const std::exception&) { // NOLINT(bugprone-empty-catch): a folder left behind is only clutter
        }
    }
    SetupMysql(const SetupMysql&) = delete;
    SetupMysql& operator=(const SetupMysql&) = delete;
    SetupMysql(SetupMysql&&) = delete;
    SetupMysql& operator=(SetupMysql&&) = delete;

    Outcome run(const std::vector<std::string>& args)
    {
        std::ostringstream out;
        std::ostringstream err;
        imp::Context context{"test", kVeritySqliteSchema, &out, &err, nullptr, {}, {}, {}};
        context.mysqlSchema = kVerityMysqlSchema;
        context.connect = [this](const verity::db::Config& config) {
            configs_.push_back(config);
            return std::make_unique<FakeConnection>(server_, config);
        };
        context.env = [this](const std::string& name) -> std::optional<std::string> {
            const auto it = env_.find(name);
            return it == env_.end() ? std::nullopt : std::optional<std::string>(it->second);
        };
        Outcome r;
        r.code = verity::tools::Setup(args, context);
        r.out = out.str();
        r.err = err.str();
        return r;
    }

    static std::vector<std::string> base() { return {"--mysql", "--user", "verity"}; }

    std::size_t count(const std::string& prefix) const
    {
        return static_cast<std::size_t>(std::count_if(server_->statements.begin(), server_->statements.end(),
                                                      [&](const std::string& s) { return s.rfind(prefix, 0) == 0; }));
    }

    std::shared_ptr<FakeServer> server_ = std::make_shared<FakeServer>();
    std::map<std::string, std::string> env_;
    std::vector<verity::db::Config> configs_;
    fs::path dir_;
};

TEST_F(SetupMysql, RefusesAServerWithoutDecodeAndChangesNothing)
{
    server_->decode = false;
    env_["VERITY_DB_PASSWORD"] = "user-secret";
    const Outcome r = run(base());
    EXPECT_EQ(r.code, imp::kExitTargetNotReady);
    EXPECT_NE(r.err.find("MySQL 8"), std::string::npos) << r.err;
    EXPECT_NE(r.err.find("CONFIG.md"), std::string::npos) << r.err;
    EXPECT_TRUE(server_->statements.empty());
}

TEST_F(SetupMysql, MakesALatin1DatabaseEveryTableAndAUserWithFourRights)
{
    env_["VERITY_DB_PASSWORD"] = "user-secret";
    const Outcome r = run(base());
    ASSERT_EQ(r.code, imp::kExitDone) << r.err;
    ASSERT_EQ(count("CREATE DATABASE"), 1U);
    EXPECT_EQ(server_->statements.front(),
              "CREATE DATABASE IF NOT EXISTS `endless_db` CHARACTER SET latin1 COLLATE latin1_swedish_ci");
    for (const char* table :
         {"endl_accounts", "endl_banlist", "endl_characters", "endl_classes", "endl_guilds", "endl_server",
          "endl_wordfilter", "endl_resume_tokens", "endl_import_passwords", "endl_import_runs"}) {
        EXPECT_EQ(server_->tables.count(table), 1U) << table;
    }
    EXPECT_TRUE(server_->passwordHash);
    EXPECT_EQ(count("CREATE USER 'verity'@'%' IDENTIFIED BY 'user-secret'"), 1U);
    ASSERT_EQ(count("GRANT "), 1U);
    EXPECT_EQ(count("GRANT SELECT, INSERT, UPDATE, DELETE ON `endless_db`.* TO 'verity'@'%'"), 1U);
    // the admin connects, never the user; the password is in no output
    for (const auto& config : configs_) {
        EXPECT_EQ(config.user, "root");
    }
    EXPECT_EQ(r.out.find("user-secret"), std::string::npos);
    EXPECT_EQ(r.err.find("user-secret"), std::string::npos);
}

TEST_F(SetupMysql, ASecondRunCreatesNothingAndTheUserKeepsItsPassword)
{
    env_["VERITY_DB_PASSWORD"] = "user-secret";
    ASSERT_EQ(run(base()).code, imp::kExitDone);
    server_->statements.clear();
    const Outcome same = run(base()); // the same password logs in: nothing to say
    ASSERT_EQ(same.code, imp::kExitDone) << same.err;
    EXPECT_EQ(same.err.find("keeps its password"), std::string::npos) << same.err;
    server_->statements.clear();
    env_["VERITY_DB_PASSWORD"] = "another"; // a password that does not log in is warned of, not applied
    const Outcome r = run(base());
    ASSERT_EQ(r.code, imp::kExitDone) << r.err;
    EXPECT_EQ(count("CREATE USER"), 0U);
    EXPECT_EQ(count("ALTER USER"), 0U);
    EXPECT_EQ(count("SET PASSWORD"), 0U);
    EXPECT_EQ(count("CREATE TABLE endl_import"), 0U); // the import tables are there
    EXPECT_EQ(count("ALTER TABLE"), 0U);
    EXPECT_EQ(count("CREATE TABLE IF NOT EXISTS endl_resume_tokens"), 0U);
    EXPECT_NE(r.err.find("keeps its password"), std::string::npos) << r.err;
}

TEST_F(SetupMysql, ANewUserWithoutAPasswordGetsAGeneratedOneInANewFile)
{
    EXPECT_EQ(run(base()).code, imp::kExitUsage); // neither a password nor a file for one
    EXPECT_TRUE(server_->statements.empty());
    const fs::path file = dir_ / "secrets" / "db_password";
    std::vector<std::string> args = base();
    args.insert(args.end(), {"--new-password-file", file.string()});
    ASSERT_EQ(run(args).code, imp::kExitDone);
    std::ifstream in(file);
    std::string password;
    std::getline(in, password);
    EXPECT_EQ(password.size(), 48U);
    EXPECT_TRUE(verity::tools::IsOwnerOnlyFile(file.string())); // 0600; on Windows an owner-only DACL
    EXPECT_EQ(count("CREATE USER 'verity'@'%' IDENTIFIED BY '" + password + "'"), 1U);
    // on a server without the user, a file that is there already is refused before anything is made
    server_ = std::make_shared<FakeServer>();
    const Outcome again = run(args);
    EXPECT_EQ(again.code, imp::kExitUsage);
    EXPECT_NE(again.err.find("exists already"), std::string::npos) << again.err;
    EXPECT_TRUE(server_->statements.empty());
    std::ifstream kept(file);
    std::string still;
    std::getline(kept, still);
    EXPECT_EQ(still, password);
}

TEST_F(SetupMysql, NamesAreCheckedBeforeAnySqlIsMade)
{
    env_["VERITY_DB_PASSWORD"] = "user-secret";
    for (const auto& bad : std::vector<std::vector<std::string>>{{"--database", "endless_db`; DROP DATABASE mysql; --"},
                                                                 {"--user", "verity'@'%"},
                                                                 {"--admin-user", ""},
                                                                 {"--database", std::string(33, 'a')},
                                                                 {"--user-host", "%' OR '1"}}) {
        std::vector<std::string> args = base();
        args.insert(args.end(), bad.begin(), bad.end());
        EXPECT_EQ(run(args).code, imp::kExitUsage) << bad[0] << " " << bad[1];
    }
    EXPECT_EQ(server_->connections, 0);
}

TEST_F(SetupMysql, TheAdminsPasswordComesOnlyFromTheEnvironment)
{
    env_.erase("VERITY_SETUP_ADMIN_PASSWORD");
    EXPECT_EQ(run(base()).code, imp::kExitUsage);
    const fs::path file = dir_ / "admin";
    std::ofstream(file) << "from-a-file\n";
    env_["VERITY_SETUP_ADMIN_PASSWORD_FILE"] = file.string();
    env_["VERITY_DB_PASSWORD"] = "user-secret";
    ASSERT_EQ(run(base()).code, imp::kExitDone);
    ASSERT_FALSE(configs_.empty());
    EXPECT_EQ(configs_.front().password, "from-a-file");
    EXPECT_EQ(configs_.front().database, ""); // the database may not be there yet
}

TEST_F(SetupMysql, ASecretWithACarriageReturnIsWarnedOfWithoutItsValue)
{
    const fs::path file = dir_ / "admin";
    std::ofstream(file, std::ios::binary) << "crlf-secret\r\n";
    env_.erase("VERITY_SETUP_ADMIN_PASSWORD");
    env_["VERITY_SETUP_ADMIN_PASSWORD_FILE"] = file.string();
    env_["VERITY_DB_PASSWORD"] = "in\rq7z9";
    const Outcome r = run(base());
    ASSERT_EQ(r.code, imp::kExitDone) << r.err;
    EXPECT_EQ(configs_.front().password, "crlf-secret"); // one line ending is not part of it, as for the server
    EXPECT_NE(r.err.find("VERITY_SETUP_ADMIN_PASSWORD_FILE (" + file.string() +
                         ") holds a carriage return, most likely a Windows line ending. It is left out here, but "
                         "MariaDB's own *_FILE settings keep it"),
              std::string::npos)
        << r.err;
    EXPECT_NE(r.err.find("VERITY_DB_PASSWORD holds a carriage return, most likely a Windows line ending. It is kept"),
              std::string::npos)
        << r.err;
    EXPECT_EQ(r.err.find("crlf-secret"), std::string::npos);
    EXPECT_EQ(r.err.find("q7z9"), std::string::npos);
}

TEST_F(SetupMysql, CheckChangesNothingAndSaysWhetherTheDatabaseIsReady)
{
    const Outcome before = run({"--mysql", "--user", "verity", "--check"});
    EXPECT_EQ(before.code, imp::kExitTargetNotReady);
    EXPECT_TRUE(server_->statements.empty());
    env_["VERITY_DB_PASSWORD"] = "user-secret";
    ASSERT_EQ(run(base()).code, imp::kExitDone);
    server_->statements.clear();
    const Outcome after = run({"--mysql", "--user", "verity", "--check"});
    EXPECT_EQ(after.code, imp::kExitDone) << after.out << after.err;
    EXPECT_NE(after.out.find("ready"), std::string::npos);
    EXPECT_TRUE(server_->statements.empty());
}

TEST_F(SetupMysql, AUserWithMoreRightsIsWarnedOf)
{
    env_["VERITY_DB_PASSWORD"] = "user-secret";
    server_->userThere = true;
    server_->grants = {"GRANT ALL PRIVILEGES ON *.* TO `verity`@`%` IDENTIFIED BY PASSWORD '*ABCDEF'"};
    const Outcome r = run(base());
    EXPECT_EQ(r.code, imp::kExitDone);
    EXPECT_NE(r.err.find("more than the server needs: GRANT ALL PRIVILEGES ON *.* TO `verity`@`%`"), std::string::npos)
        << r.err;
    EXPECT_EQ(r.err.find("ABCDEF"), std::string::npos); // the hash is never printed
}

TEST_F(SetupMysql, WriteConfigAddsOnlyTheMissingKeysAndNeverThePassword)
{
    env_["VERITY_DB_PASSWORD"] = "user-secret";
    const fs::path ini = dir_ / "config" / "verity.ini";
    fs::create_directories(ini.parent_path());
    std::ofstream(ini) << "; mine\n[database]\nbackend = sqlite\n\n[network]\nws_port = 8079\n";
    std::vector<std::string> args = base();
    args.insert(args.end(), {"--host", "db", "--write-config", ini.string()});
    const Outcome r = run(args);
    ASSERT_EQ(r.code, imp::kExitDone) << r.err;
    std::ifstream in(ini);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(text, "; mine\n[database]\nbackend = sqlite\nmysql_host = db\nmysql_port = 3306\n"
                    "mysql_database = endless_db\nmysql_user = verity\n\n[network]\nws_port = 8079\n\n"
                    "[security]\npassword_hash = argon2id\n");
    EXPECT_NE(r.err.find("database.backend is sqlite"), std::string::npos) << r.err;
    EXPECT_EQ(text.find("user-secret"), std::string::npos);
}

TEST(SetupSettings, AddMissingSettingsLeavesAFileWithEveryKeyAsItIs)
{
    std::vector<std::string> conflicts;
    const std::string text = "[security]\npassword_hash = argon2id\n";
    EXPECT_EQ(verity::tools::AddMissingSettings(text, {{"security.password_hash", "argon2id"}}, conflicts), text);
    EXPECT_TRUE(conflicts.empty());
    EXPECT_EQ(verity::tools::AddMissingSettings("", {{"database.backend", "mysql"}}, conflicts),
              "[database]\nbackend = mysql\n");
}

// ---- against a real MariaDB --------------------------------------------------------------------------------------

std::optional<std::string> env(const char* name)
{
    const char* v = std::getenv(name); // NOLINT(concurrency-mt-unsafe): the test's own process
    return v == nullptr ? std::nullopt : std::optional<std::string>(v);
}

#if defined(VERITY_WITH_MYSQL)
class SetupMariaDb : public ::testing::Test {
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
        database_ = "verity_setup_" + unique;
        user_ = "verity_u" + unique;
        environment_["VERITY_SETUP_ADMIN_PASSWORD"] = admin_.password;
        environment_["VERITY_DB_PASSWORD"] = "pw-" + unique;
    }

    void TearDown() override
    {
        if (database_.empty()) {
            return;
        }
        auto c = verity::db::MakeMysqlConnection(admin_);
        c->open();
        c->exec("DROP DATABASE IF EXISTS `" + database_ + "`");
        c->exec("DROP USER IF EXISTS '" + user_ + "'@'%'");
    }

    int setup(std::vector<std::string> more = {}, std::string* out = nullptr)
    {
        std::vector<std::string> args = {"--mysql",    "--host",  admin_.host, "--port", std::to_string(admin_.port),
                                         "--database", database_, "--user",    user_,    "--admin-user",
                                         admin_.user};
        args.insert(args.end(), more.begin(), more.end());
        std::ostringstream o;
        std::ostringstream e;
        imp::Context context{"test", kVeritySqliteSchema, &o, &e, nullptr, {}, {}, {}};
        context.mysqlSchema = kVerityMysqlSchema;
        context.env = [this](const std::string& name) -> std::optional<std::string> {
            const auto it = environment_.find(name);
            return it == environment_.end() ? std::nullopt : std::optional<std::string>(it->second);
        };
        const int code = verity::tools::Setup(args, context);
        if (out != nullptr) {
            *out = o.str() + e.str();
        }
        return code;
    }

    verity::db::Config asUser() const
    {
        verity::db::Config c = admin_;
        c.user = user_;
        c.password = environment_.at("VERITY_DB_PASSWORD");
        c.database = database_;
        return c;
    }

    verity::db::Config admin_;
    std::string database_;
    std::string user_;
    std::map<std::string, std::string> environment_;
};

TEST_F(SetupMariaDb, TheUserItMakesReadsAndWritesButCannotCreateOrDrop)
{
    std::string said;
    ASSERT_EQ(setup({}, &said), imp::kExitDone) << said;
    auto c = verity::db::MakeMysqlConnection(asUser());
    c->open();
    c->exec("INSERT INTO endl_accounts (account, password) VALUES ('alice', '')");
    c->exec("UPDATE endl_accounts SET password_hash = 'x' WHERE account = 'alice'");
    EXPECT_EQ(c->query("SELECT COUNT(*) FROM endl_import_runs")->rows[0][0].value_or(""), "0");
    EXPECT_EQ(c->exec("DELETE FROM endl_accounts WHERE account = 'alice'"), 1);
    EXPECT_THROW(c->exec("CREATE TABLE extra (a INT)"), verity::db::Error);
    EXPECT_THROW(c->exec("DROP TABLE endl_accounts"), verity::db::Error);
    EXPECT_THROW(c->exec("ALTER TABLE endl_accounts ADD COLUMN extra INT"), verity::db::Error);
    // the database is latin1, as the original's
    auto a = verity::db::MakeMysqlConnection(admin_);
    a->open();
    EXPECT_EQ(a->query("SELECT DEFAULT_CHARACTER_SET_NAME FROM information_schema.SCHEMATA WHERE SCHEMA_NAME = '" +
                       database_ + "'")
                  ->rows[0][0]
                  .value_or(""),
              "latin1");
}

// The generated password's file comes after the user: a user the server refuses leaves no secret behind. Here the
// admin may make the database and its tables but not users, so CREATE USER is refused after every step before it.
TEST_F(SetupMariaDb, AUserTheServerRefusesLeavesNoPasswordFile)
{
    const std::string limited = "verity_a" + database_.substr(std::string("verity_setup_").size());
    {
        auto c = verity::db::MakeMysqlConnection(admin_);
        c->open();
        c->exec("CREATE USER '" + limited + "'@'%' IDENTIFIED BY 'limited-pw'");
        c->exec("GRANT ALL PRIVILEGES ON `" + database_ + "`.* TO '" + limited + "'@'%'");
        c->exec("GRANT SELECT ON mysql.* TO '" + limited + "'@'%'");
    }
    const verity::db::Config kept = admin_;
    admin_.user = limited;
    environment_["VERITY_SETUP_ADMIN_PASSWORD"] = "limited-pw";
    environment_.erase("VERITY_DB_PASSWORD");
    const fs::path file = fs::temp_directory_path() / ("verity-setup-secret-" + database_ + ".txt");
    fs::remove(file);
    std::string said;
    EXPECT_EQ(setup({"--new-password-file", file.string()}, &said), imp::kExitRuntime) << said;
    EXPECT_NE(said.find("CREATE USER"), std::string::npos) << said;
    EXPECT_FALSE(fs::exists(file)) << said;
    fs::remove(file);
    admin_ = kept;
    auto c = verity::db::MakeMysqlConnection(admin_);
    c->open();
    c->exec("DROP USER IF EXISTS '" + limited + "'@'%'");
}

TEST_F(SetupMariaDb, RunningItTwiceChangesNothing)
{
    ASSERT_EQ(setup(), imp::kExitDone);
    std::string said;
    EXPECT_EQ(setup({"--check"}, &said), imp::kExitDone) << said;
    environment_["VERITY_DB_PASSWORD"] = "a-new-one";
    ASSERT_EQ(setup({}, &said), imp::kExitDone) << said;
    EXPECT_NE(said.find("keeps its password"), std::string::npos) << said;
    // the old password still logs in
    environment_["VERITY_DB_PASSWORD"] = "pw-" + database_.substr(std::string("verity_setup_").size());
    auto c = verity::db::MakeMysqlConnection(asUser());
    EXPECT_NO_THROW(c->open());
}

TEST_F(SetupMariaDb, TheServersResumeServiceStartsAsThatUser)
{
    ASSERT_EQ(setup(), imp::kExitDone);
    struct NoContent final : verity::resume::ContentSource {
        verity::resume::Content pubs() const override { return {}; }
        std::optional<verity::resume::MapIds> map(int) const override { return std::nullopt; }
    } content;
    verity::resume::Service service(
        verity::resume::Settings{}, verity::db::MakeMysqlConnection(asUser()), content,
        [] { return std::int64_t{1800000000}; }, [](const std::string&) {});
    EXPECT_NO_THROW(service.start());
}
#endif

} // namespace
