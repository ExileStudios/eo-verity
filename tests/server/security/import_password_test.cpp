// ADAPTATIONS.md A-IMPORTPW, docs/server/EOSERV_IMPORT.md 2.3: the EOSERV SHA-256 value, wrapped in Argon2id at
// import, etheos's bcrypt and REOSERV's Argon2id values, kept as they are, and their checks against the password as
// typed.
#include "security/ImportedPassword.h"
#include "security/Password.h"

#include <gtest/gtest.h>

#include <cctype>
#include <string>

namespace {

using verity::security::PasswordPolicy;
using verity::security::Scheme;
namespace security = verity::security;

PasswordPolicy fast()
{
    PasswordPolicy p;
    p.scheme = Scheme::Argon2id;
    p.memoryKib = 8192;
    p.iterations = 1;
    return p;
}

// What EOSERV stores for `password` (World::LoginCheck: sha256(PasswordSalt + username + password)).
std::string eoservValue(const std::string& salt, const std::string& username, const std::string& password)
{
    return security::Sha256Hex(salt + username + password);
}

TEST(ImportedPassword, Sha256HexIsTheStandardDigestInLowerCase)
{
    // FIPS 180-2's test vectors
    EXPECT_EQ(security::Sha256Hex(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(security::Sha256Hex("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST(ImportedPassword, OnlyAHexDigestIsTakenAsAnEoservValue)
{
    EXPECT_TRUE(security::IsSha256Hex(security::Sha256Hex("x")));
    EXPECT_TRUE(security::IsSha256Hex("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"));
    EXPECT_FALSE(security::IsSha256Hex("abc"));
    EXPECT_FALSE(security::IsSha256Hex(std::string(64, 'g')));
}

TEST(ImportedPassword, TheWrappedValueHoldsNoFastHash)
{
    const std::string value = eoservValue("ChangeMe", "alice", "Secret#1");
    const std::string wrapped = security::WrapEoservSha256(value, fast());
    EXPECT_EQ(wrapped.rfind("$argon2id$", 0), 0U);
    EXPECT_EQ(wrapped.find(value), std::string::npos);
}

TEST(ImportedPassword, ThePlaceholderHasTheWrappedValuesParametersAndLength)
{
    const std::string wrapped = security::WrapEoservSha256(eoservValue("ChangeMe", "alice", "Secret#1"), fast());
    const std::string placeholder = security::EoservSha256Placeholder(fast());
    ASSERT_EQ(placeholder.size(), wrapped.size());
    const std::size_t settings = wrapped.find('$', std::string("$argon2id$v=19$").size());
    EXPECT_EQ(placeholder.substr(0, settings), wrapped.substr(0, settings)); // $argon2id$v=19$m=8192,t=1,p=1
    EXPECT_TRUE(security::IsArgon2idPhc(placeholder));
}

TEST(ImportedPassword, AValueAskingTooMuchOfALoginIsNamed)
{
    const std::string salted = "CCCCCCCCCCCCCCCCCCCCC.Z.CamBxenusdW9gQq00ejt2U002moNS";
    EXPECT_EQ(security::CarriedCostTooHigh("$2y$16$" + salted), "");
    EXPECT_NE(security::CarriedCostTooHigh("$2y$17$" + salted), "");
    const std::string tail = "$cmVvc2VydmZpeHR1cmUwMQ$/I8S3CBmv2t/b2I14kkCPjGJhsjnJh2yHj0G0hBeLeo";
    EXPECT_EQ(security::CarriedCostTooHigh("$argon2id$v=19$m=1048576,t=10,p=1" + tail), "");
    EXPECT_NE(security::CarriedCostTooHigh("$argon2id$v=19$m=1048577,t=1,p=1" + tail), "");
    EXPECT_NE(security::CarriedCostTooHigh("$argon2id$v=19$m=19456,t=11,p=1" + tail), "");
    EXPECT_NE(security::CarriedCostTooHigh("$argon2id$v=19$m=19456x,t=2,p=1" + tail), "");
}

TEST(ImportedPassword, TheTypedPasswordIsCheckedAsTypedWithTheSaltAndTheLowerCaseName)
{
    const std::string stored = security::WrapEoservSha256(eoservValue("pepper", "alice", "Secret#1"), fast());
    EXPECT_TRUE(security::VerifyImported("eoserv-sha256", "pepper", stored, "alice", "Secret#1"));
    EXPECT_TRUE(security::VerifyImported("eoserv-sha256", "pepper", stored, "ALICE", "Secret#1"));
    // EOSERV passwords are case-sensitive and keep every character: the original's sanitised form is not the one
    EXPECT_FALSE(security::VerifyImported("eoserv-sha256", "pepper", stored, "alice", "secret1"));
    EXPECT_FALSE(security::VerifyImported("eoserv-sha256", "pepper", stored, "alice", "secret#1"));
    EXPECT_FALSE(security::VerifyImported("eoserv-sha256", "other", stored, "alice", "Secret#1"));
    EXPECT_FALSE(security::VerifyImported("eoserv-sha256", "pepper", stored, "bob", "Secret#1"));
}

TEST(ImportedPassword, AnUpperCaseStoredDigestWrapsLikeItsLowerCase)
{
    std::string value = eoservValue("s", "alice", "pw1234");
    for (char& c : value) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    const std::string stored = security::WrapEoservSha256(value, fast());
    EXPECT_TRUE(security::VerifyImported("eoserv-sha256", "s", stored, "alice", "pw1234"));
}

TEST(ImportedPassword, AnUnknownSchemeNeverMatches)
{
    const std::string stored = security::WrapEoservSha256(eoservValue("s", "a", "b"), fast());
    EXPECT_FALSE(security::VerifyImported("etheos-sha512", "s", stored, "a", "b"));
    EXPECT_FALSE(security::VerifyImported("", "s", stored, "a", "b"));
}

// bcrypt values made by Ubuntu 24.04's libxcrypt (perl's crypt()), not by the vendored code.
constexpr const char* kUU = "$2a$05$CCCCCCCCCCCCCCCCCCCCC.E5YPO9kmyuRGyh0XouQYb4YMJKvyOeW";         // "U*U"
constexpr const char* kUUb = "$2b$05$CCCCCCCCCCCCCCCCCCCCC.E5YPO9kmyuRGyh0XouQYb4YMJKvyOeW";        // "U*U"
constexpr const char* kUUy = "$2y$05$CCCCCCCCCCCCCCCCCCCCC.E5YPO9kmyuRGyh0XouQYb4YMJKvyOeW";        // "U*U"
constexpr const char* kEmpty = "$2a$05$CCCCCCCCCCCCCCCCCCCCC.7uG0VCzI2bS7j6ymqJi9CdcdxiRTWNy";      // ""
constexpr const char* kLong = "$2a$05$abcdefghijklmnopqrstuu5s2v8.iXieOjg/.AySBTTZIIVFJeBui";       // 98 bytes, below
constexpr const char* kSeventyOne = "$2a$05$abcdefghijklmnopqrstuua4cI5kRltpWhR1kYKGZBo9ct1SFvSem"; // 71 bytes
constexpr const char* kEtheos = "$2y$04$CCCCCCCCCCCCCCCCCCCCC.Z.CamBxenusdW9gQq00ejt2U002moNS"; // pepperaliceSecret#1
const std::string& seventyTwo()
{
    static const std::string table = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    return table;
}

TEST(ImportedPassword, BcryptChecksTheKnownVectorsUnderEveryPrefixLibbcryptReads)
{
    EXPECT_TRUE(security::VerifyBcrypt(kUU, "U*U"));
    EXPECT_TRUE(security::VerifyBcrypt(kUUb, "U*U"));
    EXPECT_TRUE(security::VerifyBcrypt(kUUy, "U*U"));
    EXPECT_TRUE(security::VerifyBcrypt(kEmpty, ""));
    EXPECT_TRUE(security::VerifyBcrypt(kLong, seventyTwo() + "chars after 72 are ignored"));
    EXPECT_TRUE(security::VerifyBcrypt(kSeventyOne, seventyTwo().substr(0, 71)));
    EXPECT_FALSE(security::VerifyBcrypt(kUU, "U*U*"));
    EXPECT_FALSE(security::VerifyBcrypt(kUU, "u*u"));
    EXPECT_FALSE(security::VerifyBcrypt(kEmpty, "x"));
    EXPECT_FALSE(security::VerifyBcrypt(kSeventyOne, seventyTwo().substr(0, 70)));
}

TEST(ImportedPassword, BcryptReadsSeventyTwoBytesOnly)
{
    // Whatever follows the 72nd byte is not read: the source accepted it, and so does the check.
    EXPECT_TRUE(security::VerifyBcrypt(kLong, seventyTwo()));
    EXPECT_TRUE(security::VerifyBcrypt(kLong, seventyTwo() + "anything"));
    // So salt + name that fill the 72 leave no byte to the password: such an account is not carried.
    EXPECT_TRUE(security::BcryptCarries(std::string(60, 's'), std::string(11, 'n')));
    EXPECT_FALSE(security::BcryptCarries(std::string(60, 's'), std::string(12, 'n')));
    EXPECT_FALSE(security::BcryptCarries(std::string(72, 's'), ""));
    EXPECT_TRUE(security::BcryptCarries("", ""));
}

TEST(ImportedPassword, OnlyAWellFormedBcryptStringIsTakenAsOne)
{
    EXPECT_TRUE(security::IsBcrypt(kUU));
    EXPECT_TRUE(security::IsBcrypt(kUUb));
    EXPECT_TRUE(security::IsBcrypt(kUUy));
    std::string value = kUU;
    value[2] = 'x'; // the marker of the hashes the sign-extension bug made
    EXPECT_FALSE(security::IsBcrypt(value));
    EXPECT_FALSE(security::IsBcrypt("$2a$03$CCCCCCCCCCCCCCCCCCCCC.E5YPO9kmyuRGyh0XouQYb4YMJKvyOeW"));
    EXPECT_FALSE(security::IsBcrypt("$2a$32$CCCCCCCCCCCCCCCCCCCCC.E5YPO9kmyuRGyh0XouQYb4YMJKvyOeW"));
    EXPECT_FALSE(security::IsBcrypt("$2a$05$CCCCCCCCCCCCCCCCCCCCC.E5YPO9kmyuRGyh0XouQYb4YMJKvyOe"));
    EXPECT_FALSE(security::IsBcrypt("$2a$05$CCCCCCCCCCCCCCCCCCCCC.E5YPO9kmyuRGyh0XouQYb4YMJKvyOe!"));
    EXPECT_FALSE(security::IsBcrypt(security::Sha256Hex("x")));
    EXPECT_FALSE(security::VerifyBcrypt(value, "U*U"));
}

TEST(ImportedPassword, AnEtheosBcryptPasswordIsCheckedWithTheSaltAndTheLowerCaseName)
{
    // etheos: bcrypt(PasswordSalt + username + password), here PasswordSalt "pepper", "alice", "Secret#1".
    EXPECT_TRUE(security::VerifyImported("etheos-bcrypt", "pepper", kEtheos, "alice", "Secret#1"));
    EXPECT_TRUE(security::VerifyImported("etheos-bcrypt", "pepper", kEtheos, "Alice", "Secret#1"));
    EXPECT_FALSE(security::VerifyImported("etheos-bcrypt", "pepper", kEtheos, "alice", "secret#1"));
    EXPECT_FALSE(security::VerifyImported("etheos-bcrypt", "other", kEtheos, "alice", "Secret#1"));
    EXPECT_FALSE(security::VerifyImported("etheos-bcrypt", "pepper", kEtheos, "bob", "Secret#1"));
    EXPECT_FALSE(security::VerifyImported("eoserv-sha256", "pepper", kEtheos, "alice", "Secret#1"));
}

TEST(ImportedPassword, AReoservPasswordIsCheckedWithTheNameAsReoservStoredIt)
{
    const std::string stored = security::Hash(std::string("Alice") + "Secret#1", fast());
    EXPECT_TRUE(security::IsArgon2idPhc(stored));
    EXPECT_TRUE(security::VerifyImported("reoserv-argon2id", "Alice", stored, "alice", "Secret#1"));
    EXPECT_FALSE(security::VerifyImported("reoserv-argon2id", "alice", stored, "alice", "Secret#1"));
    EXPECT_FALSE(security::VerifyImported("reoserv-argon2id", "Alice", stored, "alice", "secret#1"));
    EXPECT_FALSE(security::IsArgon2idPhc(kUU));
    EXPECT_FALSE(security::IsArgon2idPhc("$argon2i$v=19$m=8192,t=1,p=1$c2FsdA$aGFzaA"));
    EXPECT_FALSE(security::IsArgon2idPhc("$argon2id$v=16$m=8192,t=1,p=1$c2FsdA$aGFzaA"));
}

} // namespace
