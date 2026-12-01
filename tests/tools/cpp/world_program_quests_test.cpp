// EOSERV's quests in the original's language (EOSERV_IMPORT.md 6), through the built program: every fixture quest in
// its class, the golden translations the database import's quest test loads (D3), and each rule of the translation,
// each written quest read back by the test's own copy of the original's quest reader.
#include "world_program.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <regex>
#include <set>

namespace {

using namespace verity::worldprogram;
using verity::tools::JsonValue;

bool Contains(const std::string& text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}

std::string QuestFile(int id, std::string_view extension)
{
    std::string name = std::to_string(id);
    name.insert(0, 5 - std::min<std::size_t>(name.size(), 5), '0');
    return name + std::string(extension);
}

Arguments Args(std::initializer_list<const char*> given)
{
    Arguments args;
    std::size_t i = 0;
    for (const char* arg : given) {
        args[i++] = arg;
    }
    return args;
}

std::vector<std::string> NamesOf(const std::vector<OriginalState>& states)
{
    std::vector<std::string> names;
    names.reserve(states.size());
    for (const OriginalState& state : states) {
        names.push_back(state.name);
    }
    return names;
}

std::vector<std::string> ActionNames(const OriginalState& state)
{
    std::vector<std::string> names;
    names.reserve(state.actions.size());
    for (const OriginalAction& action : state.actions) {
        names.push_back(action.name);
    }
    return names;
}

// One quest's result, as an import gives it: its class, the reason it is not translated or the number of its
// differences and their text, the file written and world-map.json's entry.
struct Translated {
    std::string cls;
    std::string reason;
    int differences = 0;
    std::string detail;
    std::string text;
    JsonValue entry = JsonValue::Object();

    std::map<std::string, std::int64_t> States() const { return Numbers("states"); }
    std::map<std::string, std::int64_t> Counters() const { return Numbers("counters"); }
    std::vector<std::string> SourceStates() const { return Json(&entry)["source_states"].Strings(); }
    // The written quest as the original's loader reads it.
    OriginalQuest Back() const { return ReadOriginal(text); }

private:
    std::map<std::string, std::int64_t> Numbers(const char* key) const
    {
        std::map<std::string, std::int64_t> out;
        const Json map = Json(&entry)[key];
        for (const std::string& name : map.Keys()) {
            out[name] = map[name].Int();
        }
        return out;
    }
};

const std::string& beginState()
{
    static const std::string text = "state begin { action AddNpcText(1, \"Hi\") rule TalkedToNpc(1) goto two }\n";
    return text;
}
const std::string& mainBlock()
{
    static const std::string text = "main { questname \"Q\" version 1 }";
    return text;
}

class QuestTest : public ProgramTest {
protected:
    // Each quest (its id -> its states, or a whole file when it starts with "main" or its id is in `whole`) translated
    // by an import of the fixture world whose quests are just these, with a quest NPC for each id (or for `vendors`).
    std::map<int, Translated> Translate(const std::map<int, std::string>& bodies, const std::string& source = "eoserv",
                                        const std::string& header = mainBlock(),
                                        const std::optional<std::set<int>>& vendors = std::nullopt,
                                        const std::set<int>& whole = {})
    {
        if (source == "reoserv") {
            src = tmp / "reoserv";
            fx::MakeReoserv(src);
        } else {
            Source();
            std::vector<std::string> npcs;
            std::set<int> have;
            for (const fx::NpcSpec& npc : fx::Npcs()) {
                npcs.push_back(fx::Npc(npc.name, npc.type, npc.vendor));
                if (npc.type == fx::kNpcQuest) {
                    have.insert(npc.vendor);
                }
            }
            std::set<int> wanted;
            if (vendors) {
                wanted = *vendors;
            } else {
                for (const auto& [id, body] : bodies) {
                    wanted.insert(id);
                }
            }
            for (const int id : wanted) {
                if (id != 0 && !have.contains(id)) {
                    npcs.push_back(fx::Npc("Quest " + std::to_string(id), fx::kNpcQuest, id));
                }
            }
            fx::WritePub(src / "data" / "pub", "dtn001.enf", "enf", npcs, 5);
        }
        const fs::path folder = src / "data" / "quests";
        fs::remove_all(folder);
        static const std::regex kMain(R"(^\s*(//[^\n]*\n\s*)*main\b)", std::regex::icase); // its own main block
        for (const auto& [id, body] : bodies) {
            const bool isWhole = std::regex_search(body, kMain) || whole.contains(id);
            std::string text = isWhole ? body : header;
            if (!isWhole) {
                text.append("\n").append(body);
            }
            fx::WriteBytes(folder / QuestFile(id, ".eqf"), text);
        }
        const ImportRun run = RunImport({"--accept-loss"}, source);
        EXPECT_EQ(run.code, 0) << run.err;
        const JsonValue map = ParseJson(Read("import/world-map.json"));
        std::map<int, Translated> out;
        for (const auto& [id, body] : bodies) {
            const std::string rel = "data/quests/" + QuestFile(id, ".eqf");
            Translated t;
            bool dropped = false;
            for (const Json& issue : Issues(run.Report(), "quest_not_carried")) {
                if (issue["file"].Str() == rel) {
                    t.cls = "untranslatable";
                    t.reason = issue["detail"].Str();
                    dropped = true;
                    break;
                }
            }
            if (!dropped) {
                for (const Json& issue : Issues(run.Report(), "quest_approximate")) {
                    if (issue["file"].Str() == rel) {
                        t.detail = issue["detail"].Str();
                        break;
                    }
                }
                t.cls = t.detail.empty() ? "exact" : "approximate";
                std::smatch count;
                if (std::regex_search(t.detail, count, std::regex("^translated with ([0-9]+) difference"))) {
                    t.differences = std::stoi(count[1].str());
                }
                t.text = Read("quests/" + QuestFile(id, ".txt"));
                if (const JsonValue* entry = Json(&map)["quests"][std::to_string(id)].get()) {
                    t.entry = *entry;
                }
            }
            out[id] = t;
        }
        return out;
    }

    Translated Quest(const std::string& body, const std::string& header = mainBlock(),
                     const std::string& source = "eoserv")
    {
        return Translate({{1, body}}, source, header)[1];
    }
};

TEST_F(QuestTest, EveryFixtureQuestLandsInItsClass)
{
    Source();
    const ImportRun run = RunImport({"--accept-loss"});
    ASSERT_EQ(run.code, 0) << run.err;
    const Json expected(&ExpectedQuests());
    std::vector<std::string> files;
    for (const std::string& source : expected.Keys()) {
        if (expected[source].Has("file")) {
            const std::string file = expected[source]["file"].Str();
            files.push_back(file.substr(file.find('/') + 1));
        }
    }
    std::sort(files.begin(), files.end());
    const std::vector<std::string> written = Names(to / "quests");
    EXPECT_EQ(written, files);
    for (const std::string& name : written) { // the base's 00001.txt is gone: the source's quest 1 takes its place
        EXPECT_EQ(Read("quests/" + name), GoldenQuest(name)) << name;
    }
    const JsonValue map = ParseJson(Read("import/world-map.json"));
    const Json quests = Json(&map)["quests"];
    for (const std::string& source : expected.Keys()) {
        const Json entry = expected[source];
        const std::string rel = "data/quests/" + source;
        if (entry["class"].Str() == "untranslatable") {
            EXPECT_FALSE(quests.Has(std::to_string(std::stoi(source.substr(0, 5))))) << source;
            EXPECT_TRUE(fs::is_regular_file(to / "quests-source" / source)) << source;
            std::vector<Json> found;
            for (const Json& issue : Issues(run.Report(), "quest_not_carried")) {
                if (issue["file"].Str() == rel) {
                    found.push_back(issue);
                }
            }
            ASSERT_EQ(found.size(), 1u) << source;
            EXPECT_TRUE(Contains(found[0]["detail"].Str(), entry["reason"].Str())) << source;
            continue;
        }
        const Json mapped = quests[std::to_string(entry["id"].Int())];
        ASSERT_NE(mapped.get(), nullptr) << source;
        JsonValue rest = *mapped.get();
        RemoveMember(rest, "source_states");
        JsonValue want = JsonValue::Object();
        for (const char* key : {"id", "version", "states", "counters"}) {
            want.set(key, *entry[key].get());
        }
        EXPECT_TRUE(SameJson(rest, want)) << source;
        const std::vector<std::string> sourceStates = mapped["source_states"].Strings();
        EXPECT_FALSE(sourceStates.empty()) << source;
        for (const std::string& name : sourceStates) {
            EXPECT_TRUE(mapped["states"].Has(name)) << source << ": " << name;
        }
        std::size_t approximate = 0;
        for (const Json& issue : Issues(run.Report(), "quest_approximate")) {
            approximate += issue["file"].Str() == rel ? 1U : 0U;
        }
        const bool isApproximate = entry["class"].Str() == "approximate";
        EXPECT_EQ(approximate, isApproximate ? 1u : 0u) << source;
        EXPECT_EQ(fs::is_regular_file(to / "quests-source" / source), isApproximate) << source;
    }
    EXPECT_TRUE(Contains(Read("import/server.ini.proposed"), "maxquests=250\r\n"));
}

TEST_F(QuestTest, TheGoldenTranslationsReadAsTheOriginalReadsThem)
{
    // What D3's import_quest_test loads in the original's engine: here, through its tokenizer and ParseToken. verify
    // checks each translated quest the way the original reads it (the C++ OriginalQuestProblems).
    Source();
    ASSERT_EQ(RunImport({"--accept-loss"}).code, 0);
    EXPECT_EQ(VerifyProblems(to), std::vector<std::string>{});
    const Json expected(&ExpectedQuests());
    for (const std::string& source : expected.Keys()) {
        const Json entry = expected[source];
        if (!entry.Has("file")) {
            continue;
        }
        const std::string file = entry["file"].Str();
        const std::string name = file.substr(file.find('/') + 1);
        const std::string data = GoldenQuest(name);
        EXPECT_EQ(Read("quests/" + name), data) << source;
        std::string bare = data; // CR LF throughout
        for (std::size_t at = bare.find("\r\n"); at != std::string::npos; at = bare.find("\r\n", at)) {
            bare.erase(at, 2);
        }
        EXPECT_EQ(bare.find('\n'), std::string::npos) << source;
        const OriginalQuest loaded = ReadOriginal(data);
        std::map<std::string, std::int64_t> indexes;
        std::set<std::string> names;
        for (std::size_t i = 0; i < loaded.states.size(); ++i) {
            indexes.emplace(loaded.states[i].name, static_cast<std::int64_t>(i));
            names.insert(loaded.states[i].name);
        }
        std::map<std::string, std::int64_t> want;
        for (const std::string& state : entry["states"].Keys()) {
            want[state] = entry["states"][state].Int();
        }
        EXPECT_EQ(indexes, want) << source;
        for (const OriginalState& state : loaded.states) {
            for (const OriginalRule& rule : state.rules) {
                EXPECT_TRUE(names.contains(rule.next)) << source << ": " << rule.next;
            }
        }
        EXPECT_EQ(loaded.version, entry["version"].Int()) << source;
        for (const std::string& state : entry["counters"].Keys()) {
            const std::int64_t slot = entry["counters"][state].Int();
            const auto& rules = loaded.states.at(static_cast<std::size_t>(entry["states"][state].Int())).rules;
            EXPECT_EQ(rules.at(static_cast<std::size_t>(slot)).name, "KilledNpcs") << source;
            EXPECT_LT(slot, kCounterSlots) << source;
        }
    }
    const OriginalQuest fetch = ReadOriginal(GoldenQuest("00001.txt"));
    EXPECT_EQ(fetch.name, "Fetch");
    ASSERT_GE(fetch.states.size(), 5u);
    EXPECT_EQ(fetch.states[0].actions.at(2), (OriginalAction{"AddNpcInput", Args({"1", "1", "Yes, I will"})}));
    EXPECT_EQ(fetch.states[0].rules.at(1), (OriginalRule{"InputNpc", Args({"2"}), "done"}));
    // Reset() as a rule's action
    EXPECT_EQ(fetch.states[4].actions, (std::vector<OriginalAction>{{"Reset", {}}}));
}

TEST_F(QuestTest, SkipLeavesTheBaseQuests)
{
    Source();
    const ImportRun run = RunImport({"--accept-loss", "--quests", "skip"});
    ASSERT_EQ(run.code, 0) << run.err;
    EXPECT_EQ(Read("quests/00001.txt").substr(0, 4), "Main"); // the base's own
    EXPECT_EQ(Names(to / "quests-source").size(), 8u);
    const Json quests = run.Report()["quests"];
    EXPECT_EQ(quests.Size(), 4u);
    EXPECT_EQ(quests["exact"].Int(), 0);
    EXPECT_EQ(quests["approximate"].Int(), 0);
    EXPECT_EQ(quests["untranslatable"].Int(), 0);
    EXPECT_EQ(quests["skipped"].Int(), 8);
    const JsonValue map = ParseJson(Read("import/world-map.json"));
    EXPECT_EQ(Json(&map)["quests"].Size(), 0u);
    EXPECT_FALSE(Contains(Read("import/server.ini.proposed"), "maxquests="));
}

TEST_F(QuestTest, FileNamesEoservDoesNotLoad)
{
    Source();
    Write("data/quests/7.eqf", "main { questname \"Seven\" version 1 }\n");
    Write("data/quests/notes.txt", "not a quest");
    const ImportRun run = RunImport({"--accept-loss"});
    std::vector<Json> found;
    for (const Json& issue : Issues(run.Report(), "quest_not_carried")) {
        if (issue["file"].Str() == "data/quests/7.eqf") {
            found.push_back(issue);
        }
    }
    ASSERT_FALSE(found.empty());
    EXPECT_TRUE(Contains(found[0]["detail"].Str(), "loads only quests named NNNNN.eqf")) << found[0]["detail"].Str();
    EXPECT_TRUE(fs::is_regular_file(to / "quests-source" / "7.eqf"));
    EXPECT_FALSE(fs::is_regular_file(to / "quests-source" / "notes.txt"));
}

TEST_F(QuestTest, ReoservNamesAndASecondFileForOneQuest)
{
    src = tmp / "reoserv";
    fx::MakeReoserv(src);
    const fs::path folder = src / "data" / "quests";
    fs::copy_file(folder / "7.eqf", folder / "007.eqf");
    const ImportRun run = RunImport({"--accept-loss"}, "reoserv");
    ASSERT_EQ(run.code, 0) << run.err;
    std::vector<Json> found;
    for (const Json& issue : Issues(run.Report(), "quest_not_carried")) {
        if (issue["file"].Str() == "data/quests/007.eqf") {
            found.push_back(issue);
        }
    }
    ASSERT_FALSE(found.empty());
    EXPECT_TRUE(Contains(found[0]["detail"].Str(), "a second file for quest 7; REOSERV uses 7.eqf"));
    const JsonValue map = ParseJson(Read("import/world-map.json"));
    EXPECT_TRUE(Json(&map)["quests"].Has("7"));
}

TEST_F(QuestTest, VerifyReadsTheTranslatedQuestsOnly)
{
    Source();
    ASSERT_EQ(RunImport({"--accept-loss"}).code, 0);
    fx::WriteBytes(to / "quests" / "00009.txt", "Main\n{\nquestname \"Hand made\"\n}\n");
    EXPECT_EQ(RunTool({"verify", "--server", Text(to)}).code, 0); // the operator's own: not the import's
    const fs::path path = to / "quests" / "00001.txt";
    std::string data = ReadBytes(path);
    for (std::size_t at = data.find("\r\n"); at != std::string::npos; at = data.find("\r\n", at)) {
        data.erase(at, 1); // saved with LF line ends
    }
    fx::WriteBytes(path, data);
    const ToolRun run = RunTool({"verify", "--server", Text(to)});
    EXPECT_EQ(run.code, 1);
    EXPECT_TRUE(Contains(run.out, "quests/00001.txt: a line ends without a carriage return")) << run.out;
}

// -- the translation, rule by rule --

TEST_F(QuestTest, AnExactQuestAndItsStateTable)
{
    const Translated t =
        Quest(beginState() + "state two { desc \"Kill\" rule GotItems(3) goto three\n"
                             "goal KilledNpcs(9) goto three }\nstate three { action GiveItem(4) action End() }");
    EXPECT_EQ(t.cls, "exact");
    EXPECT_EQ(t.differences, 0);
    EXPECT_EQ(t.States(), (std::map<std::string, std::int64_t>{{"begin", 0}, {"two", 1}, {"three", 2}}));
    EXPECT_EQ(t.Counters(), (std::map<std::string, std::int64_t>{{"two", 1}}));
    const OriginalQuest back = t.Back();
    ASSERT_GE(back.states.size(), 3u);
    EXPECT_EQ(back.states[1].rules, (std::vector<OriginalRule>{{"GotItems", Args({"3", "1"}), "three"}, // the default 1
                                                               {"KilledNpcs", Args({"9", "1"}), "three"}}));
    EXPECT_EQ(back.states[2].actions, (std::vector<OriginalAction>{{"GiveItem", Args({"4", "1"})}, {"End", {}}}));
}

TEST_F(QuestTest, TextsTheOriginalWouldReadAsSomethingElse)
{
    const Translated t =
        Quest("state begin { desc \"DESC\" action AddNpcText(1, \")\") action AddNpcText(1, \"99999999999\")\n"
              "action AddNpcText(1, \"say \\\"hi\\\"\") action AddNpcInput(1, 1, \"a, b; (c) {d}\")\n"
              "rule InputNpc(1) goto state }\nstate state { action End() }",
              "main { questname \"Version\" version 3 }");
    EXPECT_EQ(t.cls, "approximate");
    const OriginalQuest back = t.Back();
    EXPECT_EQ(back.name, "Version ");
    ASSERT_FALSE(back.states.empty());
    EXPECT_EQ(back.states[0].desc, "DESC ");
    ASSERT_GE(back.states[0].actions.size(), 4u);
    std::vector<std::string> texts;
    texts.reserve(3);
    for (std::size_t i = 0; i < 3; ++i) {
        texts.push_back(back.states[0].actions[i].args[1]);
    }
    EXPECT_EQ(texts, (std::vector<std::string>{") ", "99999999999 ", "say 'hi'"}));
    EXPECT_EQ(back.states[0].actions[3].args[2], "a, b; (c) {d}"); // kept whole inside its quotes
    // A state named like a keyword is renamed, and found by its source name as well.
    EXPECT_EQ(t.States(), (std::map<std::string, std::int64_t>{{"begin", 0}, {"state_state", 1}, {"state", 1}}));
    EXPECT_EQ(t.SourceStates(), (std::vector<std::string>{"begin", "state"}));
    EXPECT_EQ(t.differences, 6);
}

TEST_F(QuestTest, SourceStatesAreTheSourceFilesOrder)
{
    // REOSERV keeps a character's progress as the index of its state in the source file: source_states is that order,
    // before the translation moves begin first and adds its own states; each name maps through states.
    const Translated t = Quest("state Two { desc \"Two\" action ShowHint(\"two\") rule TalkedToNpc(1) goto Version }\n"
                               "state begin { desc \"Begin\" rule TalkedToNpc(1) goto two }\n"
                               "state version { desc \"Last\" action End() }");
    EXPECT_NE(t.cls, "untranslatable") << t.reason;
    EXPECT_EQ(t.SourceStates(), (std::vector<std::string>{"two", "begin", "version"}));
    const auto states = t.States();
    EXPECT_EQ(states.at("begin"), 0); // the original starts at its first state
    for (const std::string& name : t.SourceStates()) {
        EXPECT_TRUE(states.contains(name)) << name;
    }
    EXPECT_EQ(states.at("version"), states.at("version_state")); // renamed, found by both names
    std::set<std::int64_t> indexes;
    for (const auto& [name, index] : states) {
        indexes.insert(index);
    }
    EXPECT_EQ(indexes.size(), states.size() - 1); // only the renamed state has two names
}

TEST_F(QuestTest, WhatCannotBeExpressed)
{
    // One import of quests 10 on, each with its quest NPC; the fixture world has 3 maps.
    const std::vector<std::pair<std::string, std::string>> cases = {
        {beginState() + "state two { if IsClass(1) GiveExp(1) }", "a branch"},
        {beginState() + "state two { action ResetQuest(2) }", "ResetQuest (a cross-quest action)"},
        {beginState() + "state two { rule StatIs(\"level\", 5) goto begin }", "StatIs (a stat rule)"},
        {beginState() + "state two { rule KilledPlayers(1) goto begin }", "KilledPlayers"},
        {beginState() + "state two { rule GotItems(1) GiveExp(5) }", "rules only go to a state"},
        {"state begin { action GiveItem(1) rule Always() goto begin }", "begin runs GiveItem"},
        {beginState() + "state two { action SetMap(80, 1, 1) }", "the original ignores a warp there"},
        {beginState() + "state two { action SetMap(0, 1, 1) }", "a map the world does not have"},
        {beginState() + "state two { action SetMap(6, 1, 1) }", "a map the world does not have"},
        {beginState() + "state two { action End() action Reset() }", "two actions that leave the state"},
        {beginState() + "state two { action Teleport(1) }", "EOSERV does not know the action teleport"},
        {beginState() + "state two { action GiveExp(1, 2) }", "EOSERV does not load the quest either"},
        {beginState() + "state two { action SetState(\"nowhere\") }", "goto nowhere, which is not a state"},
        {"state start { action End() }", "no begin state"},
        {beginState() + "state two { action End() }\nstate end { rule Always() goto begin }", "state end has rules"},
        {beginState() + "state two {" +
             [] {
                 std::string rules;
                 for (int i = 0; i < 5; ++i) {
                     rules += " rule InputNpc(1) goto begin";
                 }
                 return rules;
             }() +
             " rule KilledNpcs(1, 2) goto begin }",
         "KilledNpcs is rule 6"},
        {beginState() + "state two { action GiveExp(true) }", "does not parse"},
        {"main { questname \"Q\" disabled }\n" + beginState(), "disabled"},
    };
    std::map<int, std::string> bodies;
    std::set<int> vendors;
    for (std::size_t i = 0; i < cases.size(); ++i) {
        bodies[10 + static_cast<int>(i)] = cases[i].first;
        vendors.insert(10 + static_cast<int>(i));
    }
    bodies[0] = beginState(); // quest 0, and quest 5, which no quest NPC starts
    bodies[5] = beginState();
    std::map<int, Translated> results = Translate(bodies, "eoserv", mainBlock(), vendors);
    for (std::size_t i = 0; i < cases.size(); ++i) {
        const Translated& t = results[10 + static_cast<int>(i)];
        EXPECT_EQ(t.cls, "untranslatable") << cases[i].second;
        EXPECT_TRUE(Contains(t.reason, cases[i].second)) << cases[i].second << ": " << t.reason;
    }
    EXPECT_TRUE(Contains(results[0].reason, "quest 0")) << results[0].reason;
    EXPECT_TRUE(Contains(results[5].reason, "no quest NPC")) << results[5].reason;
    fs::remove_all(to);
    const Translated reo =
        Quest(beginState() + "state two { rule EquippedItem(1) goto begin }", mainBlock(), "reoserv");
    EXPECT_TRUE(Contains(reo.reason, "EquippedItem (an equipment rule) has no counterpart")) << reo.reason;
}

TEST_F(QuestTest, MovesAndEndings)
{
    // A goto as an action is the state's only rule; End(), Reset() and ResetDaily() as a rule's action go through a
    // state that does just that; the source's end and done states run their actions, then end the quest.
    std::map<int, Translated> results = Translate(
        {{1, beginState() +
                 "state two { action GiveExp(1) action SetState(\"three\") action GiveKarma(2) }\n"
                 "state three { rule TalkedToNpc(1) End() rule InputNpc(1) Reset() rule InputNpc(2) ResetDaily()\n"
                 "rule Always() goto two rule InputNpc(3) goto two }"},
         {2, beginState() + "state two { rule InputNpc(1) End() rule InputNpc(2) ResetDaily() }\n"
                            "state end { action GiveExp(9) }\nstate done { action ShowHint(\"again\") }"}});
    const Translated& t = results[1];
    const Translated& own = results[2];
    OriginalQuest back = t.Back();
    EXPECT_EQ(NamesOf(back.states), (std::vector<std::string>{"begin", "two", "three", "end", "done", "done_daily"}));
    ASSERT_EQ(back.states.size(), 6u);
    EXPECT_EQ(back.states[1].actions,
              (std::vector<OriginalAction>{{"GiveExp", Args({"1"})}, {"GiveKarma", Args({"2"})}}));
    EXPECT_EQ(back.states[1].rules, (std::vector<OriginalRule>{{"Always", {}, "three"}}));
    std::vector<std::string> gotos;
    for (const OriginalRule& rule : back.states[2].rules) {
        gotos.push_back(rule.next);
    }
    EXPECT_EQ(gotos, (std::vector<std::string>{"end", "done", "done_daily", "two"})); // none after
    std::vector<std::string> firsts;
    for (std::size_t i = 3; i < back.states.size(); ++i) {
        firsts.push_back(back.states[i].actions.at(0).name);
    }
    EXPECT_EQ(firsts, (std::vector<std::string>{"End", "Reset", "ResetDaily"}));
    EXPECT_TRUE(Contains(t.detail, "GiveKarma after SetState run before")) << t.detail;
    back = own.Back();
    std::vector<std::pair<std::string, std::vector<std::string>>> shape;
    shape.reserve(back.states.size());
    for (const OriginalState& state : back.states) {
        shape.emplace_back(state.name, ActionNames(state));
    }
    EXPECT_EQ(shape, (std::vector<std::pair<std::string, std::vector<std::string>>>{
                         {"begin", {"AddNpcText"}},
                         {"two", {}},
                         {"end", {"GiveExp", "End"}},
                         {"done", {"ShowHint", "Reset"}},
                         {"done_daily", {"ShowHint", "ResetDaily"}}}));
    EXPECT_EQ(own.cls, "exact");
}

TEST_F(QuestTest, BeginRunsNoActionsInTheOriginal)
{
    const Translated t =
        Quest("state begin { action ShowHint(\"hi\") action AddNpcChat(1, \"psst\") action AddNpcText(1, \"Hi\")\n"
              "rule DoneDaily(2) goto two rule TalkedToNpc(1) goto two }\nstate two { action End() }");
    EXPECT_EQ(t.cls, "approximate");
    EXPECT_EQ(t.differences, 3); // ShowHint and AddNpcChat left out, DoneDaily checked later
    const OriginalQuest back = t.Back();
    ASSERT_FALSE(back.states.empty());
    EXPECT_EQ(ActionNames(back.states[0]), std::vector<std::string>{"AddNpcText"});
}

TEST_F(QuestTest, EqfAsEoservReadsIt)
{
    // EOSERV's reader (eoplus) through what the import makes of a quest: keywords in any case, a quoted text's escapes,
    // a number past INT_MAX cut to it, "goto X" as SetState; a quest EOSERV refuses is not translated.
    const std::string good = "// a comment\nMAIN { QuestName \"A \\\"b\\\"\" Version 1 }\n"
                             "State Begin { Action AddNpcText(1, \"x\"); ; Rule TalkedToNpc(99999999999) GOTO Next }\n"
                             "state next { desc \"multi\\\nline\" action End() }";
    const std::vector<std::string> broken = {"main { questname \"x }",
                                             "state begin { }",
                                             "main { } main { }",
                                             "main { version x }",
                                             "main { } state a { } state A { }",
                                             "main { hidden hidden_end }",
                                             "main { } state a { \xe9 }"};
    std::map<int, std::string> bodies = {{1, good}};
    std::set<int> whole = {1};
    for (std::size_t i = 0; i < broken.size(); ++i) {
        bodies[10 + static_cast<int>(i)] = broken[i];
        whole.insert(10 + static_cast<int>(i));
    }
    // each file as written: "state begin { }" has no main
    std::map<int, Translated> results = Translate(bodies, "eoserv", mainBlock(), std::nullopt, whole);
    const Translated& t = results[1];
    EXPECT_NE(t.cls, "untranslatable") << t.reason;
    EXPECT_EQ(t.SourceStates(), (std::vector<std::string>{"begin", "next"}));
    const OriginalQuest back = t.Back();
    EXPECT_EQ(back.name, "A 'b'");
    ASSERT_FALSE(back.states.empty());
    EXPECT_EQ(back.states[0].rules, (std::vector<OriginalRule>{{"TalkedToNpc", Args({"2147483647"}), "next"}}));
    for (std::size_t i = 0; i < broken.size(); ++i) {
        const Translated& r = results[10 + static_cast<int>(i)];
        EXPECT_EQ(r.cls, "untranslatable") << broken[i];
        EXPECT_TRUE(Contains(r.reason, "the source server does not load it either")) << broken[i] << ": " << r.reason;
    }
}

TEST_F(QuestTest, AQuestFromReoservInWindows1252)
{
    src = tmp / "reoserv";
    fx::MakeReoserv(src);
    fx::WriteBytes(src / "data" / "quests" / "00004.eqf",
                   "main { questname \"Caf\xc3\xa9 \xe2\x98\x85\" version 1 }\nstate begin { action AddNpcText(4, "
                   "\"Ol\xc3\xa1\") rule TalkedToNpc(4) End() }");
    const ImportRun run = RunImport({"--accept-loss"}, "reoserv");
    const std::string data = Read("quests/00004.txt");
    EXPECT_TRUE(Contains(data, "questname\t\"Caf\xe9 ?\"")) << data;
    EXPECT_TRUE(Contains(data, "AddNpcText(4, \"Ol\xe1\")")) << data;
    const std::vector<Json> unmappable = Issues(run.Report(), "text_unmappable");
    EXPECT_TRUE(std::any_of(unmappable.begin(), unmappable.end(),
                            [](const Json& issue) { return issue["file"].Str() == "data/quests/00004.eqf"; }));
}

} // namespace
