// verity-worldtool's quests: EOSERV's quest language as eoplus reads it, the original's quest reader, and the
// translation of the fixture quests (tests/fixtures/import/quests: source/ against the golden translated/). The
// whole import on the fixture worlds is worldtool_program_tests', on the built program.
#include "tools/world/Eqf.h"
#include "tools/world/Files.h"
#include "tools/world/Quests.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <optional>
#include <string>

namespace world = verity::tools::world;

namespace {

std::filesystem::path fixtures()
{
    return std::filesystem::path(VERITY_SOURCE_DIR) / "tests" / "fixtures" / "import" / "quests";
}

} // namespace

TEST(WorldEqf, ReadsAsEoplusDoes)
{
    const world::EqfQuest quest = world::ParseEqf("Main { questname \"A \\\"b\\\"\" version 2.1 hidden }\n"
                                                  "state Begin { desc \"x\"; action AddNpcText(1, \"hi\"); "
                                                  "rule TalkedToNpc(1) goto Next }\n"
                                                  "state next { action End() // done\n }");
    EXPECT_EQ(quest.name, "A \"b\"");
    if (!quest.version) {
        FAIL() << "the version is read";
    }
    EXPECT_EQ(quest.version->first, 2);
    EXPECT_EQ(quest.version->second, 1);
    EXPECT_TRUE(quest.hidden);
    ASSERT_EQ(quest.states.size(), 2u);
    EXPECT_EQ(quest.states[0].name, "begin");
    ASSERT_EQ(quest.states[0].entries.size(), 2u);
    const std::optional<world::EqfCall>& goal = quest.states[0].entries[1].second;
    if (!goal) {
        FAIL() << "the rule has its goto";
    }
    EXPECT_EQ(goal->name, "setstate");
    EXPECT_EQ(std::get<std::string>(goal->args[0]), "next");
}

TEST(WorldEqf, RefusesWhatEoplusRefuses)
{
    EXPECT_THROW(world::ParseEqf("state begin { }"), world::EqfError);                  // no main
    EXPECT_THROW(world::ParseEqf("main { } main { }"), world::EqfError);                // two
    EXPECT_THROW(world::ParseEqf("main { questname \"open\n\" }"), world::EqfError);    // string past its line
    EXPECT_THROW(world::ParseEqf("main { hidden hidden_end }"), world::EqfError);       // both
    EXPECT_THROW(world::ParseEqf("main { } state a { } state A { }"), world::EqfError); // twice
    try {
        world::ParseEqf("main { } @");
        FAIL();
    } catch (const world::EqfError& error) {
        EXPECT_STREQ(error.what(), "line 1: unknown token \"@\"");
    }
}

TEST(WorldEqf, NumbersSaturateAtIntMax)
{
    const world::EqfQuest quest = world::ParseEqf("main { version 99999999999 }");
    if (!quest.version) {
        FAIL() << "the version is read";
    }
    EXPECT_EQ(quest.version->first, 2147483647);
}

TEST(WorldQuoted, QuotesAsTheMessagesShowText)
{
    EXPECT_EQ(world::Quoted("abc"), "\"abc\"");
    EXPECT_EQ(world::Quoted("it's \"x\""), "\"it's \\\"x\\\"\"");
    EXPECT_EQ(world::Quoted("a\\b\tc\n\x01\x7f\x85\xad\xe9"), "\"a\\\\b\\x09c\\x0A\\x01\\x7F\\x85\xad\xe9\"");
}

TEST(WorldQuests, NamesAreLoweredInAsciiOnly)
{
    // eoplus lowers words and SetState targets with std::tolower in the C locale, and the original's reader lowers
    // its keywords with Borland's LowerCase: A to Z only, so a latin-1 capital never matches a lower-case name.
    const auto quest = [](const std::string& target) {
        return "main { questname \"q\" version 1 }\nstate begin { rule TalkedToNpc(1) SetState(\"NEXT\"); }\n"
               "state next { rule TalkedToNpc(1) SetState(\"" +
               target + "\"); }\nstate end2 { }\n";
    };
    const world::TranslatedQuest ascii = world::TranslateQuest(quest("END2"), 1, "eoserv", {1}, 1);
    EXPECT_NE(ascii.cls, "untranslatable") << ascii.reason;
    const world::TranslatedQuest latin1 = world::TranslateQuest(quest("\xc9ND2"), 1, "eoserv", {1}, 1);
    EXPECT_EQ(latin1.cls, "untranslatable");
    EXPECT_NE(latin1.reason.find("which is not a state"), std::string::npos) << latin1.reason;
}

TEST(WorldOriginalQuest, TokensAreCutAsTheLoaderCutsThem)
{
    EXPECT_EQ(world::OriginalQuestTokens("rule Always() goto x\r\naction AddNpcText(1, \"a b\");// c\r\nend"),
              (std::vector<std::string>{"rule", "Always", "(", ")", "goto", "x", "action", "AddNpcText", "(", "1",
                                        "a b", ")", "end"}));
}

TEST(WorldOriginalQuest, ATooLargeNumberStopsTheLoader)
{
    EXPECT_THROW(world::ReadOriginalQuest("state a { action GiveExp(2147483648); }"), world::OriginalQuestError);
    const world::OriginalQuest quest = world::ReadOriginalQuest("Main { questname \"Q\" version 3 }\r\n"
                                                                "state a { rule Always() goto b }\r\nstate b { }\r\n");
    if (!quest.name || !quest.version) {
        FAIL() << "the main block is read";
    }
    EXPECT_EQ(*quest.name, "Q");
    EXPECT_EQ(*quest.version, 3);
    ASSERT_EQ(quest.states.size(), 2u);
    EXPECT_EQ(std::get<2>(quest.states[0].rules[0]), "b");
}

TEST(WorldOriginalQuest, ProblemsNameTheMissingState)
{
    const auto problems = world::OriginalQuestProblems("state a { rule Always() goto nowhere }\n");
    ASSERT_EQ(problems.size(), 2u);
    EXPECT_EQ(problems[0], "a line ends without a carriage return: the original drops the character before the line "
                           "end");
    EXPECT_EQ(problems[1], "state a: Always goes to \"nowhere\", which is not a state of the quest");
}

TEST(WorldTranslateQuest, TheFixtureQuestsTranslateAsTheirGoldens)
{
    const std::set<std::int64_t> vendors{1, 2, 3, 4, 6, 7};
    for (const char* id : {"00001", "00002", "00007"}) {
        const std::string source = world::ReadBytes(fixtures() / "source" / (std::string(id) + ".eqf"));
        const world::TranslatedQuest result = world::TranslateQuest(source, std::stoll(id), "eoserv", vendors, 3);
        EXPECT_NE(result.cls, "untranslatable") << id << ": " << result.reason;
        EXPECT_EQ(result.text, world::ReadBytes(fixtures() / "translated" / (std::string(id) + ".txt"))) << id;
        EXPECT_TRUE(world::OriginalQuestProblems(result.text).empty()) << id;
        EXPECT_TRUE(world::IsTranslatedQuest(result.text)) << id;
    }
    const world::TranslatedQuest zero =
        world::TranslateQuest(world::ReadBytes(fixtures() / "source" / "00000.eqf"), 0, "eoserv", vendors, 3);
    EXPECT_EQ(zero.cls, "untranslatable");
    EXPECT_EQ(zero.reason, "quest 0, which EOSERV starts by itself at login; the original starts a quest only from "
                           "its quest NPC");
}
