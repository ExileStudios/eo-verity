#include "Schema.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

namespace {

using namespace verity::schema;

constexpr const char* kScript = "-- install\n"
                                "CREATE TABLE  `endless_db`.`endl_t` (\n"
                                "  `ident` int(012) unsigned NOT NULL auto_increment,\n"
                                "  `name` char(16) NOT NULL default '',\n"
                                "  `born` date default NULL,\n"
                                "  `level` tinyint(3) NOT NULL default '0',\n"
                                "  PRIMARY KEY  (`ident`,`name`)\n"
                                ") ENGINE=MyISAM DEFAULT CHARSET=latin1;\n"
                                "CREATE TABLE `endless_db`.`endl_words` (\n"
                                "  `word` char(32) NOT NULL,\n"
                                "  PRIMARY KEY (`word`)\n"
                                ") ENGINE=MyISAM;\n";

TEST(Schema, TheInstallScriptIsReadColumnByColumn)
{
    const auto tables = Parse(kScript);
    ASSERT_EQ(tables.size(), 2U);
    ASSERT_EQ(tables[0].columns.size(), 4U);
    const Column& ident = tables[0].columns[0];
    EXPECT_EQ(ident.name, "ident");
    EXPECT_EQ(ident.type, "int");
    EXPECT_EQ(ident.size, "12"); // as a number: without its leading zero
    EXPECT_TRUE(ident.isUnsigned && ident.notNull && ident.autoIncrement);
    EXPECT_EQ(tables[0].columns[1].defaultValue, "''");
    EXPECT_EQ(tables[0].columns[2].defaultValue, "NULL");
    EXPECT_EQ(tables[0].primaryKey, (std::vector<std::string>{"ident", "name"}));
    EXPECT_EQ(tables[1].name, "endl_words");
}

TEST(Schema, SqliteTablesKeepMysqlsStorageRules)
{
    const std::string sqlite = SqliteSchema(Parse(kScript));
    EXPECT_NE(sqlite.find("CREATE TABLE endl_t (\n  ident INTEGER PRIMARY KEY AUTOINCREMENT,\n"
                          "  name CHAR(16) COLLATE MYSQL_CI NOT NULL DEFAULT '',\n  born DATE,\n"
                          "  level TINYINT(3) NOT NULL DEFAULT '0',\n  UNIQUE (ident, name)\n);"),
              std::string::npos);
    EXPECT_NE(sqlite.find("CREATE TRIGGER endl_t_mysql_update AFTER UPDATE ON endl_t BEGIN\n  UPDATE endl_t SET "
                          "name = MYSQL_CHAR(name, 16), born = MYSQL_DATE(born), level = MYSQL_INT(level, -128, 127) "
                          "WHERE rowid = NEW.rowid;\nEND;"),
              std::string::npos);
    EXPECT_NE(sqlite.find("  word CHAR(32) COLLATE MYSQL_CI NOT NULL,\n  PRIMARY KEY (word)\n);"), std::string::npos);
    EXPECT_EQ(sqlite.back(), '\n');
}

TEST(Schema, MysqlTablesAreRebuiltFromTheColumns)
{
    const std::string mysql = MysqlSchema(Parse(kScript));
    EXPECT_NE(mysql.find("CREATE TABLE IF NOT EXISTS `endl_t` (\n  `ident` int(12) unsigned NOT NULL auto_increment,\n"
                         "  `name` char(16) NOT NULL default '',\n  `born` date default NULL,\n"
                         "  `level` tinyint(3) NOT NULL default '0',\n  PRIMARY KEY (`ident`, `name`)\n"
                         ") ENGINE=MyISAM DEFAULT CHARSET=latin1;\n"),
              std::string::npos);
}

TEST(Schema, ATypeWithNoRuleStopsTheGenerator)
{
    const auto tables = Parse("CREATE TABLE `e`.`t` (\n  `f` FLOAT(4) NOT NULL\n) ENGINE=MyISAM;\n");
    ASSERT_EQ(tables.size(), 1U);
    try {
        (void)SqliteSchema(tables);
        FAIL() << "no error";
    } catch (const std::runtime_error& e) {
        EXPECT_STREQ(e.what(), "unhandled MySQL type float for f");
    }
}

} // namespace
