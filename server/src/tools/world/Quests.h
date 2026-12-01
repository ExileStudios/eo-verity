// EOSERV, etheos and REOSERV quests (.eqf) as the original's quests/NNNNN.txt (docs/server/EOSERV_IMPORT.md 6).
//
// Two engines, side by side ([E] = EOSERV's src/quest.cpp, eoplus/context.cpp, handlers/Quest.cpp; [code] = the
// original's Questengine.cpp and Packets.cpp Player_EvaluateQuestRules / Player_ApplyQuestActions):
//
//   start      both: talking to a quest NPC (type 15) starts the quest whose id is the NPC's vendor (behaviour) id.
//              EOSERV enters `begin` and runs its actions; the original creates the quest at its first state and runs
//              none of them, only serving its dialog. So a translated quest's first state is `begin`, and begin may
//              hold only dialog (or what only shows: ShowHint, PlaySound, Quake, which are left out and reported).
//   a state    both: entering it starts its counters over and runs its actions in order, then checks its rules.
//              EOSERV's rule runs any action; the original's rule can only `goto` a state. So `rule C goto X` stays,
//              `End()`, `Reset()` and `ResetDaily()` as a rule's action go through a state of their own that does
//              just that, and an action `SetState("x")` (`goto x`) becomes the state's only rule, `Always() goto x`
//              (EOSERV never checks the state's own rules once it has moved on).
//   end, done  EOSERV's `End()` moves to state `end` (kept in the history), `Reset()` and `ResetDaily()` to `done`
//              (hidden, and restarted at begin by the quest NPC); the original's End() and Reset() / ResetDaily() end
//              the quest the same ways. A source state named end or done runs its actions, then ends the quest.
//   counters   the original keeps 5 a quest, one per rule by its place among the state's rules: a KilledNpcs or
//              GotItems rule past the 5th never counts there (or writes past them), so such a quest is not translated.
//   text       the original's tokenizer splits on spaces, commas, ; and brackets outside quotes, ends every line at
//              CR LF, reads a quoted string to the next " and takes ")" as the end of an action's arguments. The
//              written file is read back with that tokenizer (ReadOriginalQuest) and must give exactly the quest meant.
//
// What cannot be expressed is left out with the reason: `if`/`elseif`/`else`, cross-quest actions, stat, class, race,
// spell and roll words, KilledPlayers (which the original counts on every event), quest 0 (which EOSERV starts at
// login), a quest no quest NPC starts, and a quest EOSERV itself refuses to load. Text is latin-1 throughout.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace verity::tools::world {

inline constexpr std::int64_t kDefaultMaxQuests = 250; // server.ini maxquests [code: Settings.cpp]

// The first line of every quest the import writes holds this.
inline constexpr const char* kTranslatedHeader = "translated by verity-worldtool import";

// One source quest's result.
struct TranslatedQuest {
    std::string cls; // exact, approximate or untranslatable
    std::string reason;
    std::vector<std::string> differences;
    std::string text; // the original's quest file
    std::int64_t version = 0;
    std::vector<std::pair<std::string, std::int64_t>> states;   // state name -> index
    std::vector<std::pair<std::string, std::int64_t>> counters; // state name -> counter slot of its one KilledNpcs
    std::vector<std::string> sourceStates; // the source's state names, lower case, in its file's order
};

// A source quest's text (one character a byte, as the original's file will hold it) as the original's. `source` is
// eoserv, etheos or reoserv; `questVendors` the vendor ids of the world's quest NPCs.
TranslatedQuest TranslateQuest(const std::string& text, std::int64_t questId, const std::string& source,
                               const std::set<std::int64_t>& questVendors, std::int64_t mapCount);

// The original's loader fails on the file: the quest does not load.
class OriginalQuestError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct OriginalQuestState {
    std::string name;
    std::string desc;
    std::vector<std::pair<std::string, std::array<std::string, 4>>> actions;
    std::vector<std::tuple<std::string, std::array<std::string, 4>, std::string>> rules; // name, args, goto
};

struct OriginalQuest {
    std::optional<std::string> name;
    std::optional<std::int64_t> version;
    std::vector<OriginalQuestState> states;
};

// The tokens of a quest file as Questengine.cpp LoadQuest cuts them.
std::vector<std::string> OriginalQuestTokens(const std::string& text);

// A quest file as the original's ParseToken builds it [code: Questengine.cpp]. Throws OriginalQuestError.
OriginalQuest ReadOriginalQuest(const std::string& text);

// A quest file the import wrote (verify checks those; the base's own quests are the operator's).
bool IsTranslatedQuest(const std::string& data);

// What would go wrong with a quest file in the original: a line that ends without CR (its last character is lost), a
// number too large (the quest does not load), no state, a goto to no state. Latin-1.
std::vector<std::string> OriginalQuestProblems(const std::string& data);

} // namespace verity::tools::world
