// docs/server/EOSERV_IMPORT.md 10.3 and 14.2 (D3): every golden quest the world tool translated from EOSERV
// (tests/fixtures/import/quests/, W3) loads in the original's quest engine, inside the in-process server, with the
// states, version and counter slots its classification gives world-map.json. A quest the engine does not load as the
// classification expects is a translator bug: the engine is the original's and is not changed for it.
#include "MainForm.h"
#include "Packets.h"
#include "Player.h"
#include "Players.h"
#include "Questengine.h"
#include "Queststate.h"
#include "verity/tools/Json.h"
#include "world/Game.h"
#include "world/World.h"
#include <cctype>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace verity::test {
namespace {

namespace fs = std::filesystem;
using tools::JsonValue;

const fs::path& questFixtures()
{
    static const fs::path folder = VERITY_QUEST_FIXTURES;
    return folder;
}

std::string bytesOf(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string lowerCase(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

// One translated quest of expected.json: its file, its id (the file's number) and what world-map.json says of it.
// NOLINTNEXTLINE(bugprone-exception-escape): only MSVC's noexcept std::map() allocating its sentinel can throw here
struct Golden {
    std::string source; // the .eqf it came from
    std::string file;
    int id = 0;
    int version = 0;
    std::map<std::string, int> states;   // state name -> index
    std::map<std::string, int> counters; // state name -> the counter slot of its KilledNpcs rule
};

std::vector<Golden> Goldens()
{
    const JsonValue doc = tools::ParseJson(bytesOf(questFixtures() / "expected.json"));
    std::vector<Golden> out;
    const JsonValue* quests = doc.find("quests");
    if (quests == nullptr) {
        return out;
    }
    for (const auto& [source, quest] : quests->members) {
        const JsonValue* file = quest.find("file");
        if (file == nullptr) {
            continue; // untranslatable: nothing to load
        }
        Golden g;
        g.source = source;
        g.file = file->text;
        g.id = static_cast<int>(quest.find("id")->number);
        g.version = static_cast<int>(quest.find("version")->number);
        for (const auto& [name, index] : quest.find("states")->members) {
            g.states[name] = static_cast<int>(index.number);
        }
        for (const auto& [name, slot] : quest.find("counters")->members) {
            g.counters[name] = static_cast<int>(slot.number);
        }
        out.push_back(std::move(g));
    }
    return out;
}

// The server folder's quests/NNNNN.txt, numbered by the quest's id, byte for byte (CR LF: the tokenizer needs it).
World::Options WithQuests(const std::vector<Golden>& goldens)
{
    World::Options o;
    o.data.items = {{"Gold", {}, {}}, {"Filler", {}, {}}};
    o.prepareFolder = [goldens = goldens](const fs::path& root) {
        fs::create_directories(root / "quests");
        for (const Golden& g : goldens) {
            std::string name = std::to_string(g.id);
            name.insert(0, 5 - name.size(), '0');
            fs::copy_file(questFixtures() / g.file, root / "quests" / (name + ".txt"));
        }
    };
    // NOLINTNEXTLINE(clang-analyzer-core.StackAddressEscape): MSVC's std::function points into its own buffer
    return o;
}

TEST(ImportQuests, TheFixtureHasTranslatedQuestsOfEachLoadingClass)
{
    const std::vector<Golden> goldens = Goldens();
    ASSERT_FALSE(goldens.empty()) << "no translated quest in " << (questFixtures() / "expected.json").string();
    bool killCounter = false;
    for (const Golden& g : goldens) {
        killCounter = killCounter || !g.counters.empty();
    }
    EXPECT_TRUE(killCounter) << "no golden quest has a KilledNpcs counter to check";
}

TEST(ImportQuests, EveryGoldenQuestLoadsInTheOriginalsEngineAsItsClassificationSays)
{
    const std::vector<Golden> goldens = Goldens();
    World world(WithQuests(goldens));
    QuestContainer* engine = world.gui().server_ctrl->quest_engine;
    for (const Golden& g : goldens) {
        SCOPED_TRACE(g.source + " as quest " + std::to_string(g.id));
        ASSERT_TRUE(engine->GetQuestLoaded(g.id)) << "the original's engine did not load " << g.file;
        EXPECT_EQ(engine->GetQuestVersion(g.id), g.version);
        // every state at the index world-map.json gives it, and no other
        std::map<std::string, int> loaded;
        for (int index = 0;; ++index) {
            QuestState* state = engine->GetState(g.id, index);
            if (state == nullptr) {
                break;
            }
            loaded[lowerCase(state->name.c_str())] = index;
            EXPECT_EQ(state->state_index, index);
        }
        EXPECT_EQ(loaded, g.states);
        for (const auto& [name, index] : g.states) {
            QuestState* state = engine->GetState(g.id, index);
            ASSERT_NE(state, nullptr) << "state " << name;
            // each rule's goto names a state of the quest, and the engine resolved it to that state
            for (const QuestRule* rule : state->rules) {
                const std::string to = lowerCase(rule->goto_name.c_str());
                const auto target = g.states.find(to);
                ASSERT_NE(target, g.states.end()) << "state " << name << ": goto " << to << " names no state";
                EXPECT_EQ(rule->goto_state_index, target->second) << "state " << name << ": goto " << to;
            }
        }
        // a counter slot is the place of the state's KilledNpcs rule among its rules (Packets.cpp's kill count)
        for (const auto& [name, slot] : g.counters) {
            QuestState* state = engine->GetState(g.id, g.states.at(name));
            ASSERT_NE(state, nullptr) << "state " << name;
            ASSERT_LT(static_cast<std::size_t>(slot), state->rules.size()) << "state " << name;
            EXPECT_EQ(state->rules[static_cast<std::size_t>(slot)]->rule, QuestCondition_KilledNpcs)
                << "state " << name << ": counter slot " << slot;
        }
    }
}

TEST(ImportQuests, APlayerCarriedAtAGoldenQuestsStateIsTrackedThere)
{
    // the progress import-eoserv writes (6.3): questcache "id:state:version:c0:...:c4:", here the counting state of
    // the quest with a kill counter, its count in that slot
    const std::vector<Golden> goldens = Goldens();
    const Golden* counting = nullptr;
    for (const Golden& g : goldens) {
        if (!g.counters.empty()) {
            counting = &g;
        }
    }
    ASSERT_NE(counting, nullptr);
    const auto& [name, slot] = *counting->counters.begin();
    const int index = counting->states.at(name);
    std::string cache =
        std::to_string(counting->id) + ":" + std::to_string(index) + ":" + std::to_string(counting->version) + ":";
    for (int c = 0; c < 5; ++c) {
        cache += (c == slot ? "3" : "0") + std::string(":");
    }
    World world(WithQuests(goldens));
    InGame p = Join(world, "carried", {{"questcache", cache + "EOF"}});
    Player* player = world.gui().players->GetById(p.client->playerId);
    ASSERT_NE(player, nullptr);
    ASSERT_EQ(player->quest_trackers.size(), 1U);
    EXPECT_EQ(player->quest_trackers[0].quest_id, counting->id);
    EXPECT_EQ(player->quest_trackers[0].state_index, index);
    EXPECT_EQ(player->quest_trackers[0].counters[slot], 3);
}

} // namespace
} // namespace verity::test
