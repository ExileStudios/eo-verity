// SEMANTICS.md S-PWHASH: Argon2id through libsodium, the legacy mirror, the operator's parameter checks, and the
// port functions the units call (verity_port.h), under both schemes.
#include "security/Password.h"

#include <compat/AnsiString.h>
#include <verity_port.h>

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

using System::AnsiString;

namespace {

using verity::security::PasswordPolicy;
using verity::security::Scheme;

// Small parameters keep the suite fast; the defaults are checked separately.
PasswordPolicy fast(Scheme scheme = Scheme::Argon2id)
{
    PasswordPolicy p;
    p.scheme = scheme;
    p.memoryKib = 8192;
    p.iterations = 1;
    return p;
}

std::string validationError(const PasswordPolicy& p)
{
    try {
        verity::security::ValidatePolicy(p);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return "";
}

std::string str(const AnsiString& s)
{
    return s.c_str();
}

// Restores the process-wide policy after each test.
class PortPassword : public ::testing::Test {
protected:
    void TearDown() override { verity::security::SetPolicy(PasswordPolicy{}); }
};

} // namespace

TEST(Password, HashVerifiesTheRightPasswordOnly)
{
    const std::string hash = verity::security::Hash("secret12", fast());
    EXPECT_EQ(hash.rfind("$argon2id$v=19$m=8192,t=1,p=1$", 0), 0U);
    EXPECT_TRUE(verity::security::Verify(hash, "secret12"));
    EXPECT_FALSE(verity::security::Verify(hash, "secret13"));
    EXPECT_FALSE(verity::security::Verify(hash, ""));
    EXPECT_FALSE(verity::security::Verify("", "secret12"));
    EXPECT_FALSE(verity::security::Verify("not a hash", "secret12"));
    EXPECT_NE(verity::security::Hash("secret12", fast()), hash); // a new salt every time
}

TEST(Password, BytesAboveAsciiAreHashedAsBytes)
{
    const std::string latin1 = "p\xE4\xDF w\xF6rd";
    const std::string hash = verity::security::Hash(latin1, fast());
    EXPECT_TRUE(verity::security::Verify(hash, latin1));
    EXPECT_FALSE(verity::security::Verify(hash, "p w rd"));
}

TEST(Password, NeedsRehashWhenTheParametersChange)
{
    const std::string hash = verity::security::Hash("secret12", fast());
    EXPECT_FALSE(verity::security::NeedsRehash(hash, fast()));
    PasswordPolicy stronger = fast();
    stronger.iterations = 2;
    EXPECT_TRUE(verity::security::NeedsRehash(hash, stronger));
    EXPECT_TRUE(verity::security::NeedsRehash("not a hash", fast()));
}

TEST(Password, ConstantTimeEqualsIsPlainEquality)
{
    EXPECT_TRUE(verity::security::ConstantTimeEquals("", ""));
    EXPECT_TRUE(verity::security::ConstantTimeEquals("abc", "abc"));
    EXPECT_FALSE(verity::security::ConstantTimeEquals("abc", "abd"));
    EXPECT_FALSE(verity::security::ConstantTimeEquals("abc", "abcd"));
    EXPECT_FALSE(verity::security::ConstantTimeEquals("", "a"));
}

// Account_EncodePassword / Account_DecodePassword (Packets.cpp): reversed, digits and lower case letters mirrored,
// everything else kept. The stored bytes it leads to are checked against the live server's in database_test
// (LegacyMirrorGivesTheServersStoredBytes).
TEST(Password, LegacyMirrorIsTheOriginalsMirror)
{
    EXPECT_EQ(verity::security::LegacyMirror("Pass9az0"), "9az0hhzP");
    EXPECT_EQ(verity::security::LegacyMirror("secret12"), "78gvixvh");
    EXPECT_EQ(verity::security::LegacyMirror("AZ !~\xE4"), "\xE4~! ZA");
    EXPECT_EQ(verity::security::LegacyMirror(""), "");
    EXPECT_EQ(verity::security::LegacyMirror(verity::security::LegacyMirror("Pass9az0")), "Pass9az0");
}

TEST(Password, TheDefaultsAreValidAndLegacy)
{
    const PasswordPolicy defaults;
    EXPECT_EQ(defaults.scheme, Scheme::Legacy);
    EXPECT_EQ(defaults.memoryKib, 19456U);
    EXPECT_EQ(defaults.iterations, 2U);
    EXPECT_EQ(defaults.parallelism, 1U);
    EXPECT_TRUE(defaults.upgradeOnLogin);
    EXPECT_EQ(validationError(defaults), "");
    EXPECT_TRUE(verity::security::Verify(verity::security::Hash("x", defaults), "x"));
}

TEST(Password, BadParametersAreRefusedWithTheDocumentedMessage)
{
    PasswordPolicy p;
    p.memoryKib = 8191;
    EXPECT_EQ(validationError(p), "[security] memory_kib must be from 8192 to 1048576, got 8191");
    p.memoryKib = 1048577;
    EXPECT_EQ(validationError(p), "[security] memory_kib must be from 8192 to 1048576, got 1048577");
    p = PasswordPolicy{};
    p.iterations = 0;
    EXPECT_EQ(validationError(p), "[security] iterations must be from 1 to 32, got 0");
    p.iterations = 33;
    EXPECT_EQ(validationError(p), "[security] iterations must be from 1 to 32, got 33");
    p = PasswordPolicy{};
    p.parallelism = 4;
    EXPECT_EQ(validationError(p), "[security] parallelism must be 1 (libsodium's Argon2id uses one lane), got 4");
}

// legacy: every port function gives the original's text and comparison.
TEST_F(PortPassword, LegacyIsTheOriginal)
{
    verity::security::SetPolicy(fast(Scheme::Legacy));
    EXPECT_FALSE(verity::port::PasswordHashing());
    EXPECT_EQ(str(verity::port::PasswordHashColumn()), "");
    EXPECT_EQ(str(verity::port::LegacyPasswordText("78gvixvh")), "78gvixvh");
    EXPECT_EQ(str(verity::port::PasswordHashValue("secret12")), "");
    EXPECT_EQ(str(verity::port::PasswordHashAssignment("secret12")), "");
    AnsiString upgraded = "left over";
    EXPECT_TRUE(verity::port::PasswordMatches("secret12", "secret12", "", upgraded));
    EXPECT_EQ(str(upgraded), "");
    EXPECT_FALSE(verity::port::PasswordMatches("secret13", "secret12", "", upgraded));
    // A stored hash is not even looked at under legacy.
    EXPECT_FALSE(
        verity::port::PasswordMatches("secret12", "", verity::security::Hash("secret12", fast()).c_str(), upgraded));
}

TEST_F(PortPassword, Argon2idWritesHashesAndNoLegacyValue)
{
    verity::security::SetPolicy(fast());
    EXPECT_TRUE(verity::port::PasswordHashing());
    EXPECT_EQ(str(verity::port::PasswordHashColumn()), "password_hash, ");
    EXPECT_EQ(str(verity::port::LegacyPasswordText("78gvixvh")), "");
    const std::string value = verity::port::PasswordHashValue("secret12").c_str();
    ASSERT_EQ(value.rfind("'$argon2id$", 0), 0U);
    ASSERT_EQ(value.substr(value.size() - 2), "',");
    EXPECT_TRUE(verity::security::Verify(value.substr(1, value.size() - 3), "secret12"));
    const std::string assignment = verity::port::PasswordHashAssignment("new").c_str();
    ASSERT_EQ(assignment.rfind(", password_hash = '$argon2id$", 0), 0U);
    EXPECT_TRUE(verity::security::Verify(assignment.substr(19, assignment.size() - 20), "new"));
}

TEST_F(PortPassword, Argon2idChecksTheHash)
{
    verity::security::SetPolicy(fast());
    const AnsiString hash = verity::security::Hash("secret12", fast()).c_str();
    AnsiString upgraded;
    EXPECT_TRUE(verity::port::PasswordMatches("secret12", "", hash, upgraded));
    EXPECT_EQ(str(upgraded), ""); // same parameters: nothing to rewrite
    EXPECT_FALSE(verity::port::PasswordMatches("secret13", "", hash, upgraded));
    // A hash wins over a legacy value that is still there.
    EXPECT_FALSE(verity::port::PasswordMatches("legacy", "legacy", hash, upgraded));
}

TEST_F(PortPassword, Argon2idUpgradesLegacyAccountsOnLogin)
{
    verity::security::SetPolicy(fast());
    AnsiString upgraded;
    EXPECT_TRUE(verity::port::PasswordMatches("secret12", "secret12", "", upgraded));
    EXPECT_TRUE(verity::security::Verify(upgraded.c_str(), "secret12"));
    EXPECT_FALSE(verity::port::PasswordMatches("secret13", "secret12", "", upgraded));
    EXPECT_EQ(str(upgraded), "");
    // An account without either value never logs in.
    EXPECT_FALSE(verity::port::PasswordMatches("", "", "", upgraded));

    PasswordPolicy off = fast();
    off.upgradeOnLogin = false;
    verity::security::SetPolicy(off);
    EXPECT_TRUE(verity::port::PasswordMatches("secret12", "secret12", "", upgraded));
    EXPECT_EQ(str(upgraded), "");
}

TEST_F(PortPassword, Argon2idRehashesOlderParametersOnLogin)
{
    PasswordPolicy stronger = fast();
    stronger.iterations = 2;
    verity::security::SetPolicy(stronger);
    const AnsiString weak = verity::security::Hash("secret12", fast()).c_str();
    AnsiString upgraded;
    EXPECT_TRUE(verity::port::PasswordMatches("secret12", "", weak, upgraded));
    EXPECT_EQ(std::string(upgraded.c_str()).rfind("$argon2id$v=19$m=8192,t=2,p=1$", 0), 0U);
}
