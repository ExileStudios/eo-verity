#include "Ledger.h"

#include "test_folder.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace verity::ledger;
using verity::tools::test::Folder;

TEST(Ledger, BlocksAreSplitAtBlankLines)
{
    const Ledger ledger = ParseLedger("# a comment\r\n\r\n@@ A.cpp A-X removed\n\n  \t\n@@ B.cpp A-Y\n-old\n+new\n"
                                      "# inside\n+more\n\n@@ B.cpp A-Z\n-old\n+new\n+more\n");
    ASSERT_EQ(ledger.removed.size(), 1U);
    EXPECT_EQ(ledger.removed.at("A.cpp"), "A-X");
    ASSERT_EQ(ledger.entries.size(), 1U); // listed twice: one entry, the last id
    EXPECT_EQ(ledger.entries[0].first, (Hunk{"B.cpp", {"old"}, {"new", "more"}}));
    EXPECT_EQ(ledger.entries[0].second, "A-Z");
    EXPECT_THROW((void)ParseLedger("@@ A.cpp\n-x\n"), std::runtime_error);
    EXPECT_TRUE(ParseLedger(" \n\n").entries.empty());
}

TEST(Ledger, IdsAreTheAdaptationTableRows)
{
    EXPECT_EQ(AdaptationIds("| A-APP | x |\n| A-CLOSURE-2 | y |\n|A-NO | z |\n| A- | w |\n| A-lower | v |\n"),
              (std::vector<std::string>{"A-APP", "A-CLOSURE-2"}));
}

TEST(Ledger, UnitsAreComparedLineByLine)
{
    EXPECT_EQ(UnitLines("a\r\nb\rc\n"), (std::vector<std::string>{"a", "b\rc", ""}));
    const Folder f;
    f.write("archive/src/Kept.cpp", "int a;\r\nint b;\r\nint c;\r\n");
    f.write("archive/src/Same.h", "x\r\n");
    f.write("archive/src/Gone.cpp", "y\r\n");
    f.write("archive/src/notes.txt", "not a unit\r\n");
    f.write("port/Kept.cpp", "int a;\nint b2;\nint c;\n");
    f.write("port/Same.h", "x\n");
    f.write("port/New.cpp", "z\n");
    Ledger ledger = ParseLedger("@@ Kept.cpp A-ONE\n-int b;\n+int b2;\n\n@@ Kept.cpp A-ONE\n+gone\n\n"
                                "@@ Gone.cpp A-NONE removed\n");
    const Result result = Check(f.path() / "archive" / "src", f.path() / "port", ledger, {"A-ONE"});
    EXPECT_EQ(result.units, 3U);
    EXPECT_EQ(result.hunks.size(), 1U);
    EXPECT_TRUE(result.unlisted.empty());
    EXPECT_EQ(result.hunksPerId.at("A-ONE"), 1U);
    EXPECT_EQ(Report(result), "source ledger: 3 units, 1 hunks, 3 problems\n"
                              "  A-ONE: 1 hunk(s)\n"
                              "ERROR New.cpp: not in the archive (new code belongs outside server/src/game)\n"
                              "ERROR Kept.cpp: ledger entry matches nothing (stale)\n@@ Kept.cpp A-ONE\n+gone\n"
                              "ERROR adaptation id A-NONE is not defined in ADAPTATIONS.md\n");

    ledger.entries.clear();
    const Result unlisted = Check(f.path() / "archive" / "src", f.path() / "port", ledger, {"A-ONE", "A-NONE"});
    EXPECT_EQ(Proposal(unlisted), "@@ Kept.cpp A-?\n-int b;\n+int b2;\n");
}

} // namespace
