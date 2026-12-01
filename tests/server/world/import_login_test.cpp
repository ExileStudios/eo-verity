// ADAPTATIONS.md A-IMPORTPW (docs/server/EOSERV_IMPORT.md 2.3, 8.4): an account carried from EOSERV logs in once with
// its EOSERV password, as the player types it; that login stores the Argon2id of the original's form of it
// (A-PWHASH), and from then on only that hash is checked.
#include "world/Flows.h"
#include "world/Protocol.h"
#include "world/World.h"

#include "Packets.h"
#include "db/Database.h"
#include "db/ImportTables.h"
#include "db/PasswordStore.h"
#include "security/ImportedPassword.h"
#include "security/Password.h"
#include "verity_port.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace verity::test {
namespace {

security::PasswordPolicy fastArgon2id()
{
    security::PasswordPolicy p;
    p.scheme = security::Scheme::Argon2id;
    p.memoryKib = 8192;
    p.iterations = 1;
    return p;
}

std::unique_ptr<db::Connection> open(const World& world)
{
    auto c = db::MakeSqliteConnection(world.database().string());
    c->open();
    return c;
}

std::optional<std::string> storedHash(const World& world, const std::string& account)
{
    const auto r = open(world)->query("SELECT password_hash FROM endl_accounts WHERE account = '" + account + "'");
    return r->rows.empty() ? std::nullopt : r->rows[0][0];
}

// A world under argon2id with the account `alice`, imported: no password of the original's and no hash, and its
// EOSERV value "Secret#1" (salt "pepper") in endl_import_passwords, read as verity-server reads it at start-up.
class Imported {
public:
    Imported() : world_(options())
    {
        Client& c = world_.connect("10.0.0.9");
        c.init();
        EXPECT_EQ(CreateAccount(world_, c, {"alice"}), AccountReply_Created);
        auto db = open(world_);
        // the reply comes before the database thread writes the row: wait for it (settle gives up after a second)
        const std::string find = "SELECT ident FROM endl_accounts WHERE account = 'alice'";
        for (int tries = 0; tries < 30 && db->query(find)->rows.empty(); ++tries) {
            world_.settle();
        }
        const auto found = db->query(find);
        if (found->rows.empty()) {
            ADD_FAILURE() << "the account alice was never written";
            return;
        }
        db->exec("UPDATE endl_accounts SET password = '', password_hash = NULL WHERE account = 'alice'");
        const std::string ident = found->rows[0][0].value_or("");
        db->exec("INSERT INTO endl_import_passwords (ident_account, scheme, salt, stored) VALUES (" + ident +
                 ", 'eoserv-sha256', 'pepper', '" +
                 security::WrapEoservSha256(security::Sha256Hex("pepperaliceSecret#1"), fastArgon2id()) + "')");
        security::SetPolicy(fastArgon2id());
        std::vector<port::ImportedPassword> carried;
        for (const auto& row : db::TakeImportedPasswords(*db)) {
            carried.push_back({static_cast<int>(row.ident), row.account, row.scheme, row.salt, row.stored});
        }
        port::SetImportedPasswords(carried);
    }
    ~Imported()
    {
        port::SetImportedPasswords({});
        security::SetPolicy(security::PasswordPolicy{});
    }
    Imported(const Imported&) = delete;
    Imported& operator=(const Imported&) = delete;
    Imported(Imported&&) = delete;
    Imported& operator=(Imported&&) = delete;

    World& world() { return world_; }

    int login(const std::string& address, const std::string& password)
    {
        Client& c = world_.connect(address);
        c.init();
        const int code = Login(c, "alice", password).code;
        world_.settle(); // A-PWHASH's write
        return code;
    }

private:
    static World::Options options()
    {
        World::Options o;
        o.prepareDatabase = [](const std::filesystem::path& sqlite) {
            auto c = db::MakeSqliteConnection(sqlite.string());
            c->open();
            db::AddPasswordHashColumn(*c);
            db::CreateImportTables(*c);
        };
        // NOLINTNEXTLINE(clang-analyzer-core.StackAddressEscape): MSVC's std::function points into its own buffer
        return o;
    }

    World world_;
};

// The password a login sent was accepted: Ok, or (on a second connection while the first is still logged in) the
// account's "logged in already", which the server answers only after the password check.
bool accepted(int code)
{
    return code == LoginReply_Ok || code == LoginReply_LoggedIn;
}

TEST(ImportedLogin, TheCarriedPasswordIsCheckedAsThePlayerTypedIt)
{
    Imported imported;
    ASSERT_EQ(port::ImportedPasswordCount(), 1U);
    // the original's sanitised form ("secret1") is not the EOSERV password: refused before the first login
    EXPECT_EQ(imported.login("10.0.0.1", "secret1"), LoginReply_WrongUserPassword);
    EXPECT_EQ(imported.login("10.0.0.2", "Wrong#9"), LoginReply_WrongUserPassword);
    EXPECT_FALSE(storedHash(imported.world(), "alice").has_value());
    EXPECT_EQ(port::ImportedPasswordCount(), 1U);
    EXPECT_EQ(imported.login("10.0.0.3", "Secret#1"), LoginReply_Ok);
    // the next login finds the hash that one wrote, and the carried value goes
    EXPECT_TRUE(accepted(imported.login("10.0.0.4", "secret1")));
    EXPECT_EQ(port::ImportedPasswordCount(), 0U);
}

// The password is checked before the ban and the other refusals: a refused login writes no hash, so the carried value
// must still be there for the next one
TEST(ImportedLogin, ALoginRefusedAfterThePasswordKeepsTheCarriedPassword)
{
    Imported imported;
    open(imported.world())->exec("UPDATE endl_accounts SET banned = 1 WHERE account = 'alice'");
    EXPECT_EQ(imported.login("10.0.0.1", "Secret#1"), LoginReply_Banned);
    EXPECT_FALSE(storedHash(imported.world(), "alice").has_value());
    EXPECT_EQ(port::ImportedPasswordCount(), 1U);
    open(imported.world())->exec("UPDATE endl_accounts SET banned = 0 WHERE account = 'alice'");
    EXPECT_EQ(imported.login("10.0.0.2", "Secret#1"), LoginReply_Ok);
    EXPECT_TRUE(storedHash(imported.world(), "alice").has_value());
}

TEST(ImportedLogin, TheHashTheFirstLoginStoresIsOfTheOriginalsFormOfThePassword)
{
    Imported imported;
    ASSERT_EQ(imported.login("10.0.0.1", "Secret#1"), LoginReply_Ok);
    const auto hash = storedHash(imported.world(), "alice");
    if (!hash.has_value()) {
        FAIL() << "the first login stores a hash";
    }
    EXPECT_TRUE(security::Verify(*hash, "secret1"));
    EXPECT_FALSE(security::Verify(*hash, "Secret#1"));
    // from now on the original's rule: the sanitised form of what is typed, against the hash
    EXPECT_TRUE(accepted(imported.login("10.0.0.2", "secret1")));
    EXPECT_TRUE(accepted(imported.login("10.0.0.3", "Secret#1")));
    EXPECT_EQ(imported.login("10.0.0.4", "Wrong#9"), LoginReply_WrongUserPassword);
    // the next start-up deletes the carried row
    auto db = open(imported.world());
    EXPECT_TRUE(db::TakeImportedPasswords(*db).empty());
    EXPECT_EQ(db->query("SELECT COUNT(*) FROM endl_import_passwords")->rows[0][0].value_or(""), "0");
}

TEST(ImportedLogin, WithoutTheCarriedPasswordTheAccountHasNoWayIn)
{
    Imported imported;
    port::SetImportedPasswords({});
    EXPECT_EQ(imported.login("10.0.0.1", "Secret#1"), LoginReply_WrongUserPassword);
    EXPECT_EQ(imported.login("10.0.0.2", "secret1"), LoginReply_WrongUserPassword);
    EXPECT_EQ(imported.login("10.0.0.3", ""), LoginReply_WrongUserPassword);
}

} // namespace
} // namespace verity::test
