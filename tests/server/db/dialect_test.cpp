// SEMANTICS.md S-SQL: the original's MySQL statements, as the SQLite backend receives them.
#include "db/MysqlCrypt.h"
#include "db/MysqlDialect.h"

#include <gtest/gtest.h>

using verity::db::TranslateMysql;

TEST(MysqlDialect, BackslashEscapesBecomeStandardLiterals)
{
    EXPECT_EQ(TranslateMysql(R"(SELECT 1 FROM t WHERE a = 'it\'s' AND b = 'x\\y')").sql,
              "SELECT 1 FROM t WHERE a = 'it''s' AND b = 'x\\y'");
    EXPECT_EQ(TranslateMysql(R"(UPDATE t SET a = "say ""hi""")").sql, "UPDATE t SET a = 'say \"hi\"'");
    EXPECT_EQ(TranslateMysql("SELECT 'a''b'").sql, "SELECT 'a''b'");
}

// mysqldump writes a NUL byte as \0; SQLite cannot hold one inside a literal, so it is concatenated in.
TEST(MysqlDialect, NulBytesSurviveAsConcatenation)
{
    EXPECT_EQ(TranslateMysql(R"(INSERT INTO t VALUES ('nul\0x','plain'))").sql,
              "INSERT INTO t VALUES (('nul' || char(0) || 'x'),'plain')");
}

TEST(MysqlDialect, GroupByDirectionMovesToOrderBy)
{
    const std::string original =
        "SELECT ident_guild, guild, SUM(level) as exptotal, MAX(level) as exphigh, COUNT(ident_guild) as members "
        "FROM endl_characters WHERE LENGTH(ident_guild) > 1 AND privilege = 0 GROUP BY ident_guild desc ORDER BY "
        "exptotal desc LIMIT 100";
    EXPECT_EQ(TranslateMysql(original).sql,
              "SELECT ident_guild, guild, SUM(level) as exptotal, MAX(level) as exphigh, COUNT(ident_guild) as "
              "members FROM endl_characters WHERE LENGTH(ident_guild) > 1 AND privilege = 0 GROUP BY ident_guild "
              "ORDER BY exptotal desc, ident_guild DESC LIMIT 100");
    EXPECT_EQ(TranslateMysql("SELECT a FROM t GROUP BY a asc").sql, "SELECT a FROM t GROUP BY a ORDER BY a ASC");
}

TEST(MysqlDialect, ShowTableStatusIsRecognised)
{
    EXPECT_TRUE(TranslateMysql("SHOW TABLE STATUS FROM endless_db").showTableStatus);
    EXPECT_FALSE(TranslateMysql("SELECT 'SHOW TABLE STATUS'").showTableStatus);
}

TEST(MysqlCrypt, DecodeInvertsEncode)
{
    const std::string key = "eoeokeyendl";
    const std::string samples[] = {"", "a", "password", "Zz9 ~!", std::string("\x00\xff\x80", 3)};
    for (const std::string& plain : samples) {
        const std::string crypt = verity::db::MysqlEncode(plain, key);
        EXPECT_EQ(crypt.size(), plain.size());
        EXPECT_EQ(verity::db::MysqlDecode(crypt, key), plain);
    }
    EXPECT_NE(verity::db::MysqlEncode("password", key), "password");
}
