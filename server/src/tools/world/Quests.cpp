#include "tools/world/Quests.h"

#include "tools/world/Eqf.h"

#include "verity/tools/Text.h"

#include <algorithm>
#include <map>
#include <variant>

namespace verity::tools::world {

namespace {

constexpr std::int64_t kIntMax = 2147483647;
constexpr std::int64_t kMaxQuest = 64000; // the original loads quests 1 to maxquests, at most 64,000 [code]
constexpr std::size_t kCounterSlots = 5;  // [code: Playerquest.h QUEST_COUNTER_SLOTS]
constexpr std::size_t kArgSlots = 4;      // [code: Queststate.h QUEST_ACTION_ARGS]

// The original's words [code: Questengine.cpp].
const std::set<std::string>& actionWords()
{
    static const std::set<std::string> table{
        "AddNpcText", "AddNpcInput", "AddNpcChat", "SetMap",         "GiveItem",      "RemoveItem", "End",
        "Reset",      "SetClass",    "PlayMusic",  "PlaySound",      "ShowHint",      "GiveExp",    "RemoveExp",
        "GiveKarma",  "RemoveKarma", "Quake",      "EffectOnPlayer", "EffectOnCoord", "ResetDaily"};
    return table;
}
const std::set<std::string>& ruleWords()
{
    static const std::set<std::string> table{"TalkedToNpc", "InputNpc",    "GotItems",   "LostItems",     "Die",
                                             "Disconnect",  "TimeElapsed", "KilledNpcs", "KilledPlayers", "EnterCoord",
                                             "EnterMap",    "LeaveMap",    "Always",     "DoneDaily"};
    return table;
}

// The index of the one text argument of an action, if it has one.
std::optional<std::size_t> textArg(const std::string& name)
{
    if (name == "AddNpcText" || name == "AddNpcChat") {
        return 1;
    }
    if (name == "AddNpcInput") {
        return 2;
    }
    if (name == "ShowHint") {
        return 0;
    }
    return std::nullopt;
}

using Range = std::pair<std::size_t, std::size_t>;

// EOSERV's own check of a quest at load ([E] quest.cpp validate_state): name -> (fewest, most) arguments.
const std::map<std::string, Range>& eoservActions()
{
    static const std::map<std::string, Range> table{
        {"setstate", {1, 1}},    {"reset", {0, 0}},       {"resetdaily", {0, 0}},    {"end", {0, 0}},
        {"startquest", {1, 2}},  {"resetquest", {1, 1}},  {"setqueststate", {2, 2}}, {"addnpctext", {2, 2}},
        {"addnpcinput", {3, 3}}, {"addnpcchat", {2, 2}},  {"showhint", {1, 1}},      {"quake", {0, 1}},
        {"quakeworld", {0, 1}},  {"setmap", {3, 3}},      {"setcoord", {3, 3}},      {"playsound", {1, 1}},
        {"giveexp", {1, 1}},     {"giveitem", {1, 2}},    {"removeitem", {1, 2}},    {"setclass", {1, 1}},
        {"setrace", {1, 1}},     {"removekarma", {1, 1}}, {"givekarma", {1, 1}},     {"settitle", {1, 1}},
        {"setfiance", {1, 1}},   {"setpartner", {1, 1}},  {"sethome", {1, 1}},       {"setstat", {2, 2}},
        {"givestat", {2, 2}},    {"removestat", {2, 2}},  {"roll", {1, 1}},
    };
    return table;
}
const std::map<std::string, Range>& eoservRules()
{
    static const std::map<std::string, Range> table{
        {"inputnpc", {1, 1}},    {"talkedtonpc", {1, 1}},   {"always", {0, 0}},      {"donedaily", {1, 1}},
        {"entermap", {1, 1}},    {"entercoord", {3, 3}},    {"leavemap", {1, 1}},    {"leavecoord", {3, 3}},
        {"killednpcs", {1, 2}},  {"killedplayers", {1, 1}}, {"gotitems", {1, 2}},    {"lostitems", {1, 2}},
        {"useditem", {1, 2}},    {"isgender", {1, 1}},      {"isclass", {1, 1}},     {"israce", {1, 1}},
        {"iswearing", {1, 1}},   {"gotspell", {1, 2}},      {"lostspell", {1, 1}},   {"usedspell", {1, 2}},
        {"citizenof", {1, 1}},   {"rolled", {1, 2}},        {"statis", {2, 2}},      {"statnot", {2, 2}},
        {"statgreater", {2, 2}}, {"statless", {2, 2}},      {"statbetween", {3, 3}}, {"statrpn", {1, 1}},
    };
    return table;
}

// An argument the source may leave out has its default; one it may not has none.
using Defaults = std::vector<std::optional<std::int64_t>>;
struct Simple {
    std::string name; // the original's
    Defaults defaults;
};

const std::map<std::string, Simple>& simpleActions()
{
    static const std::map<std::string, Simple> table{
        {"addnpctext", {"AddNpcText", {std::nullopt, std::nullopt}}},
        {"addnpcinput", {"AddNpcInput", {std::nullopt, std::nullopt, std::nullopt}}},
        {"showhint", {"ShowHint", {std::nullopt}}},
        {"playsound", {"PlaySound", {std::nullopt}}},
        {"giveexp", {"GiveExp", {std::nullopt}}},
        {"givekarma", {"GiveKarma", {std::nullopt}}},
        {"removekarma", {"RemoveKarma", {std::nullopt}}},
        {"setclass", {"SetClass", {std::nullopt}}},
        {"setmap", {"SetMap", {std::nullopt, std::nullopt, std::nullopt}}},
        {"setcoord", {"SetMap", {std::nullopt, std::nullopt, std::nullopt}}},
        {"giveitem", {"GiveItem", {std::nullopt, 1}}},
        {"removeitem", {"RemoveItem", {std::nullopt, 1}}},
        {"quake", {"Quake", {5}}},
    };
    return table;
}
const std::map<std::string, Simple>& simpleRules()
{
    static const std::map<std::string, Simple> table{
        {"talkedtonpc", {"TalkedToNpc", {std::nullopt}}},
        {"inputnpc", {"InputNpc", {std::nullopt}}},
        {"always", {"Always", {}}},
        {"donedaily", {"DoneDaily", {std::nullopt}}},
        {"entermap", {"EnterMap", {std::nullopt}}},
        {"entercoord", {"EnterCoord", {std::nullopt, std::nullopt, std::nullopt}}},
        {"leavemap", {"LeaveMap", {std::nullopt}}},
        {"gotitems", {"GotItems", {std::nullopt, 1}}},
        {"lostitems", {"LostItems", {std::nullopt, 1}}},
        {"killednpcs", {"KilledNpcs", {std::nullopt, 1}}},
    };
    return table;
}

bool isFinisher(const std::string& name)
{
    return name == "end" || name == "reset" || name == "resetdaily";
}

// begin's actions that only show
const std::set<std::string>& shownOnly()
{
    static const std::set<std::string> table{"showhint", "playsound", "quake"};
    return table;
}
// Rules the original checks on any event; in begin EOSERV checks them as the quest starts, the original at the
// player's next event.
const std::set<std::string>& anyEventRules()
{
    static const std::set<std::string> table{"Always",     "GotItems", "LostItems", "EnterMap",
                                             "EnterCoord", "LeaveMap", "DoneDaily"};
    return table;
}

const std::map<std::string, std::string>& noCounterpart()
{
    static const std::map<std::string, std::string> table{
        {"startquest", "a cross-quest action"},
        {"resetquest", "a cross-quest action"},
        {"setqueststate", "a cross-quest action"},
        {"quakeworld", "a quake on every map"},
        {"setrace", "a race change"},
        {"settitle", "a title change"},
        {"setfiance", "a fiance change"},
        {"setpartner", "a partner change"},
        {"sethome", "a home change"},
        {"setstat", "a stat change"},
        {"givestat", "a stat change"},
        {"removestat", "a stat change"},
        {"roll", "a random roll"},
        {"leavecoord", "a leave-tile rule"},
        {"useditem", "an item-use rule"},
        {"usedspell", "a spell-use rule"},
        {"gotspell", "a spell rule"},
        {"lostspell", "a spell rule"},
        {"isgender", "a gender rule"},
        {"isclass", "a class rule"},
        {"israce", "a race rule"},
        {"iswearing", "an equipment rule"},
        {"citizenof", "a home rule"},
        {"rolled", "a random roll"},
        {"statis", "a stat rule"},
        {"statnot", "a stat rule"},
        {"statgreater", "a stat rule"},
        {"statless", "a stat rule"},
        {"statbetween", "a stat rule"},
        {"statrpn", "a stat rule"},
        {"equippeditem", "an equipment rule"},
        {"unequippeditem", "an equipment rule"},
        {"killedplayers", "KilledPlayers, which the original counts on every event, not on player kills"},
    };
    return table;
}
// the original's keywords anywhere
const std::set<std::string>& reservedNames()
{
    static const std::set<std::string> table{"questname", "version", "state"};
    return table;
}

// A source function's name as quest files write it (the parser keeps it lower case).
std::string word(const std::string& name)
{
    static const std::map<std::string, std::string> words = [] {
        std::map<std::string, std::string> out;
        for (const char* w :
             {"SetState",      "Reset",       "ResetDaily",  "End",         "StartQuest",    "ResetQuest",
              "SetQuestState", "AddNpcText",  "AddNpcInput", "AddNpcChat",  "ShowHint",      "Quake",
              "QuakeWorld",    "SetMap",      "SetCoord",    "PlaySound",   "GiveExp",       "GiveItem",
              "RemoveItem",    "SetClass",    "SetRace",     "RemoveKarma", "GiveKarma",     "SetTitle",
              "SetFiance",     "SetPartner",  "SetHome",     "SetStat",     "GiveStat",      "RemoveStat",
              "Roll",          "InputNpc",    "TalkedToNpc", "Always",      "DoneDaily",     "EnterMap",
              "EnterCoord",    "LeaveMap",    "LeaveCoord",  "KilledNpcs",  "KilledPlayers", "GotItems",
              "LostItems",     "UsedItem",    "IsGender",    "IsClass",     "IsRace",        "IsWearing",
              "GotSpell",      "LostSpell",   "UsedSpell",   "CitizenOf",   "Rolled",        "StatIs",
              "StatNot",       "StatGreater", "StatLess",    "StatBetween", "StatRpn",       "EquippedItem",
              "UnequippedItem"}) {
            out.emplace(Lower(w), w);
        }
        return out;
    }();
    const auto found = words.find(name);
    return found == words.end() ? name : found->second;
}

bool asciiDigits(const std::string& text)
{
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

// Decimal digits as a number; past INT_MAX, INT_MAX + 1 (only "too large" matters).
std::int64_t digitsValue(const std::string& digits)
{
    std::int64_t value = 0;
    for (const char c : digits) {
        value = std::min<std::int64_t>(value * 10 + (c - '0'), kIntMax + 1);
    }
    return value;
}

std::string argText(const EqfArg& value)
{
    if (const std::int64_t* number = std::get_if<std::int64_t>(&value)) {
        return std::to_string(*number);
    }
    return std::get<std::string>(value);
}

std::string joined(const std::vector<std::string>& items, const char* between)
{
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        out += (i == 0 ? "" : between) + items[i];
    }
    return out;
}

// The reason a quest cannot be expressed in the original's engine.
class NotTranslated : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

using Action = std::pair<std::string, std::vector<EqfArg>>;
using Rule = std::tuple<std::string, std::vector<EqfArg>, std::string>;

struct Built {
    std::string name;
    std::string desc;
    std::vector<Action> actions;
    std::vector<Rule> rules;
};

class Translation {
public:
    Translation(const EqfQuest& quest, std::int64_t questId, std::string source, const std::set<std::int64_t>& vendors,
                std::int64_t mapCount)
        : quest_(quest), questId_(questId), source_(std::move(source)), vendors_(vendors), mapCount_(mapCount)
    {
    }

    TranslatedQuest Translate();

private:
    void note(const std::string& text)
    {
        if (std::find(notes_.begin(), notes_.end(), text) == notes_.end()) {
            notes_.push_back(text);
        }
    }

    std::string server() const { return source_ == "eoserv" ? "EOSERV" : source_ == "etheos" ? "etheos" : "REOSERV"; }

    const std::string* written(const std::string& name) const
    {
        for (const auto& [from, to] : names_) {
            if (from == name) {
                return &to;
            }
        }
        return nullptr;
    }

    std::string stateName(const std::string& name)
    {
        if (const std::string* known = written(name)) {
            return *known;
        }
        std::string fresh = name;
        if (reservedNames().count(fresh) != 0) {
            fresh = freeName(name + "_state");
            note("state " + name + " is written as " + fresh + ": the original's reader takes " + Quoted(name) +
                 " as a keyword");
        }
        names_.emplace_back(name, fresh);
        return fresh;
    }

    std::string freeName(const std::string& wanted) const
    {
        std::set<std::string> taken;
        for (const auto& entry : names_) {
            taken.insert(entry.second);
        }
        for (const EqfState& state : quest_.states) {
            taken.insert(state.name);
        }
        for (const Built& state : extra_) {
            taken.insert(state.name);
        }
        std::string name = wanted;
        for (int n = 2; taken.count(name) != 0; ++n) {
            name = wanted + std::to_string(n);
        }
        return name;
    }

    std::int64_t number(const EqfArg& value, const std::string& what) const
    {
        if (const std::int64_t* n = std::get_if<std::int64_t>(&value)) {
            return *n;
        }
        const std::string& text = std::get<std::string>(value);
        if (asciiDigits(text)) {
            return std::min(digitsValue(text), kIntMax);
        }
        throw NotTranslated(what + ": the text " + Quoted(text) + " where a number goes");
    }

    // A text as the original's reader keeps it whole: a " (which would end it) becomes ', a CR a space, and a text
    // the reader would take as something else gets a trailing space.
    std::string text(const EqfArg& arg, const std::string& what, bool inArgs = true)
    {
        std::string value = argText(arg);
        if (value.find('"') != std::string::npos) {
            std::replace(value.begin(), value.end(), '"', '\'');
            note(what + ": a double quote becomes ' (the original's texts cannot hold one)");
        }
        if (value.find_first_of("\r\n") != std::string::npos) {
            std::replace(value.begin(), value.end(), '\r', ' ');
            std::replace(value.begin(), value.end(), '\n', ' ');
            note(what + ": a carriage return becomes a space");
        }
        if (inArgs && (value == ")" || (asciiDigits(value) && digitsValue(value) > kIntMax))) {
            note(what + ": " + Quoted(value) +
                 " gets a trailing space, or the original's reader would take it as the end of the arguments or a "
                 "number too large");
            value += ' ';
        }
        return value;
    }

    std::vector<EqfArg> args(const EqfCall& call, const std::string& name, const Defaults& defaults,
                             const std::string& where)
    {
        if (call.args.size() > defaults.size()) {
            throw NotTranslated(where + ": " + word(call.name) + " with " + std::to_string(call.args.size()) +
                                " arguments");
        }
        std::vector<EqfArg> out;
        const std::optional<std::size_t> textAt = textArg(name);
        for (std::size_t i = 0; i < defaults.size(); ++i) {
            EqfArg value;
            if (i < call.args.size()) {
                value = call.args[i];
            } else if (const std::optional<std::int64_t>& fallback = defaults[i]; fallback.has_value()) {
                value = *fallback;
            } else {
                const auto needed = std::count(defaults.begin(), defaults.end(), std::nullopt);
                throw NotTranslated(where + ": " + word(call.name) + " needs " + std::to_string(needed) +
                                    " argument(s)");
            }
            const std::string what = where + ": " + word(call.name);
            if (textAt && *textAt == i) {
                out.emplace_back(text(value, what));
            } else {
                out.emplace_back(number(value, what));
            }
        }
        return out;
    }

    // EOSERV's own load check (validate_state): a quest that fails it never ran there.
    void checkLoads() const
    {
        if (source_ == "reoserv") {
            return;
        }
        for (const EqfState& state : quest_.states) {
            for (const EqfEntry& entry : state.entries) {
                std::vector<std::pair<const char*, const EqfCall*>> calls;
                if (entry.kind == "action" || entry.kind == "else") {
                    calls.emplace_back("action", &entry.first);
                } else if (entry.second) {
                    calls.emplace_back("rule", &entry.first);
                    calls.emplace_back("action", &*entry.second);
                }
                for (const auto& [kind, call] : calls) {
                    const auto& table = std::string(kind) == "action" ? eoservActions() : eoservRules();
                    const auto found = table.find(call->name);
                    if (found == table.end()) {
                        throw NotTranslated("state " + state.name + ": " + server() + " does not know the " + kind +
                                            " " + word(call->name) + ", and does not load the quest either");
                    }
                    const auto [low, high] = found->second;
                    if (call->args.size() < low || call->args.size() > high) {
                        throw NotTranslated("state " + state.name + ": " + word(call->name) + " with " +
                                            std::to_string(call->args.size()) + " argument(s); " + server() +
                                            " does not load the quest either");
                    }
                    if (call->name == "setstate" && quest_.State(Lower(argText(call->args[0]))) == nullptr) {
                        throw NotTranslated("state " + state.name + ": goto " + argText(call->args[0]) +
                                            ", which is not a state; " + server() + " does not load the quest either");
                    }
                }
            }
        }
    }

    void checkFunction(const EqfCall& call, const std::string& where, const std::string& kind) const
    {
        const auto none = noCounterpart().find(call.name);
        if (none != noCounterpart().end()) {
            throw NotTranslated(where + ": " + word(call.name) + " (" + none->second +
                                ") has no counterpart in the original");
        }
        const auto& table = kind == "action" ? simpleActions() : simpleRules();
        const bool special =
            kind == "action" && (call.name == "setstate" || call.name == "addnpcchat" || isFinisher(call.name));
        if (table.count(call.name) == 0 && !special) {
            throw NotTranslated(where + ": the original has no " + kind + " " + word(call.name));
        }
    }

    std::optional<Action> action(const EqfCall& call, const std::string& where)
    {
        checkFunction(call, where, "action");
        if (call.name == "addnpcchat") {
            note(where + ": AddNpcChat is left out (" + server() +
                 " does nothing with it; the original would have the NPC say it)");
            return std::nullopt;
        }
        const Simple& simple = simpleActions().at(call.name);
        std::vector<EqfArg> out = args(call, simple.name, simple.defaults, where);
        if (simple.name == "SetMap") {
            const std::int64_t map = std::get<std::int64_t>(out[0]);
            const bool noWarp = map == 80 || map == 81; // the original's warp ignores these [code: Player_Warp]
            if (map < 1 || map > mapCount_ || noWarp) {
                const std::string why = noWarp ? "the original ignores a warp there"
                                               : "a map the world does not have, where the original's warp fails";
                throw NotTranslated(where + ": SetMap to map " + std::to_string(map) + ", " + why);
            }
        }
        if (simple.name == "Quake") { // EOSERV keeps the strength within 1 and 8
            out[0] = std::max<std::int64_t>(1, std::min<std::int64_t>(8, std::get<std::int64_t>(out[0])));
        }
        return Action{simple.name, std::move(out)};
    }

    std::string extraState(const std::string& wanted, const std::vector<Action>& actions)
    {
        for (const Built& state : extra_) {
            if (state.actions == actions) {
                return state.name;
            }
        }
        Built state;
        state.name = freeName(wanted);
        state.actions = actions;
        extra_.push_back(state);
        return state.name;
    }

    std::vector<Action> doneActions()
    {
        std::vector<Action> out;
        for (const EqfEntry& entry : quest_.State("done")->entries) {
            const EqfCall& call = entry.first;
            if (isFinisher(call.name) || call.name == "setstate") {
                throw NotTranslated("state done moves on by itself; the original's ended quest has no state");
            }
            if (std::optional<Action> made = action(call, "state done")) {
                out.push_back(std::move(*made));
            }
        }
        return out;
    }

    // The state a rule moves to for End(), Reset() or ResetDaily(): the source's end or done when it has one (its
    // actions, then the end), else one of the translation's own that only ends the quest.
    std::string finisherState(const std::string& finisher)
    {
        if (finisher == "end" && quest_.State("end") != nullptr) {
            return stateName("end");
        }
        if (finisher == "reset" && quest_.State("done") != nullptr && usesDaily_) {
            return stateName("done");
        }
        if (finisher == "resetdaily" && quest_.State("done") != nullptr) {
            std::vector<Action> actions = doneActions();
            actions.emplace_back("ResetDaily", std::vector<EqfArg>{});
            return extraState("done_daily", actions);
        }
        const std::string ending = finisher == "end" ? "End" : finisher == "reset" ? "Reset" : "ResetDaily";
        const std::string wanted = finisher == "end" ? "end" : finisher == "reset" ? "done" : "done_daily";
        return extraState(wanted, {Action{ending, {}}});
    }

    // (kind, target) for an action that leaves the state: setstate and the state, or a finisher. A goto end or done
    // the quest does not define ends it as End() or Reset() would (EOSERV's SetState, eoplus/context.cpp).
    std::pair<std::string, std::string> leave(const EqfCall& call, const std::string& where) const
    {
        if (call.name != "setstate") {
            return {call.name, ""};
        }
        if (call.args.empty()) {
            throw NotTranslated(where + ": SetState with no state");
        }
        // eoplus lowers a SetState target with std::tolower in the C locale: A to Z only.
        const std::string target = Lower(argText(call.args[0]));
        if (quest_.State(target) != nullptr) {
            return {"setstate", target};
        }
        if (target == "end" || target == "done") {
            return {target == "end" ? "end" : "reset", ""};
        }
        throw NotTranslated(where + ": goto " + target + ", which is not a state of the quest");
    }

    std::string desc(const std::optional<std::string>& value, const std::string& where)
    {
        if (!value || value->empty()) {
            return "";
        }
        std::string out = text(*value, where + ": desc", false);
        if (Lower(out) == "desc") {
            note(where + ": the desc " + Quoted(out) +
                 " gets a trailing space, or the original's reader takes it as the word desc");
            out += ' ';
        }
        return out;
    }

    Built buildState(const EqfState& source, bool first);
    std::string render(const std::vector<Built>& states, std::int64_t version);
    void readBack(const std::string& text, const std::vector<Built>& states, std::int64_t version) const;

    const EqfQuest& quest_;
    std::int64_t questId_;
    std::string source_;
    const std::set<std::int64_t>& vendors_;
    std::int64_t mapCount_;
    std::vector<std::string> notes_;
    std::vector<std::pair<std::string, std::string>> names_; // source state name -> written name
    std::vector<Built> extra_;                               // states of the translation's own (end, done ...)
    bool usesDaily_ = false;
};

Built Translation::buildState(const EqfState& source, bool first)
{
    Built state;
    state.name = stateName(source.name);
    const std::string where = "state " + source.name;
    state.desc = desc(source.desc, where);
    std::optional<std::pair<std::string, std::string>> move; // the action that leaves the state
    std::vector<std::string> movedPast;
    for (const EqfEntry& entry : source.entries) {
        if (entry.kind != "action") {
            continue;
        }
        const EqfCall& call = entry.first;
        checkFunction(call, where, "action");
        if (first && call.name != "addnpctext" && call.name != "addnpcinput" && call.name != "addnpcchat") {
            if (shownOnly().count(call.name) != 0) {
                note(where + ": " + word(call.name) + " is left out: " + server() +
                     " runs begin's actions as the quest starts, the original none of its first state's");
                continue;
            }
            throw NotTranslated("begin runs " + word(call.name) + ": " + server() +
                                " runs begin's actions as the quest starts, the original none of its first state's "
                                "(only its dialog)");
        }
        if (call.name == "setstate" || isFinisher(call.name)) {
            if (move) {
                throw NotTranslated(where + ": two actions that leave the state (" + word(move->first) + " and " +
                                    word(call.name) + ")");
            }
            move = leave(call, where);
            continue;
        }
        if (std::optional<Action> made = action(call, where)) {
            if (move) {
                movedPast.push_back(word(call.name));
            }
            state.actions.push_back(std::move(*made));
        }
    }
    if (move && !movedPast.empty()) {
        note(where + ": " + joined(movedPast, ", ") + " after " + word(move->first) +
             " run before the state is left (" + server() + " runs them after)");
    }
    if ((source.name == "end" || source.name == "done") && !move) {
        state.actions.emplace_back(source.name == "end" ? "End" : "Reset", std::vector<EqfArg>{});
        return state;
    }
    if (move) {
        const auto& [kind, target] = *move;
        if (kind == "setstate") {
            const std::string targetName = stateName(target);
            note(where + ": goto " + target + " as an action becomes the rule Always() goto " + targetName);
            state.rules = {Rule{"Always", {}, targetName}};
            return state;
        }
        const bool direct = (kind == "end" && quest_.State("end") == nullptr) ||
                            (kind == "reset" && !(quest_.State("done") != nullptr && usesDaily_)) ||
                            (kind == "resetdaily" && quest_.State("done") == nullptr);
        if (direct) {
            state.actions.emplace_back(kind == "end"     ? "End"
                                       : kind == "reset" ? "Reset"
                                                         : "ResetDaily",
                                       std::vector<EqfArg>{});
            return state;
        }
        const std::string targetName = finisherState(kind);
        note(where + ": " + word(kind) + "() as an action becomes the rule Always() goto " + targetName);
        state.rules = {Rule{"Always", {}, targetName}};
        return state;
    }
    for (const EqfEntry& entry : source.entries) {
        if ((entry.kind != "rule" && entry.kind != "goal") || !entry.second) {
            continue;
        }
        const EqfCall& cond = entry.first;
        const EqfCall& act = *entry.second;
        checkFunction(cond, where, "rule");
        const Simple& simple = simpleRules().at(cond.name);
        const std::vector<EqfArg> ruleArgs = args(cond, simple.name, simple.defaults, where);
        std::string target;
        if (act.name == "setstate" || isFinisher(act.name)) {
            const auto [kind, to] = leave(act, where);
            target = kind == "setstate" ? stateName(to) : finisherState(kind);
        } else {
            throw NotTranslated(where + ": the rule " + word(cond.name) + " runs " + word(act.name) +
                                "; the original's rules only go to a state");
        }
        if (first && anyEventRules().count(simple.name) != 0) {
            note(where + ": " + simple.name + " is checked as " + server() +
                 " starts the quest; the original checks it at the player's next event");
        }
        if (simple.name == "LeaveMap") {
            note(where + ": LeaveMap(" + argText(ruleArgs[0]) + ") holds in " + server() +
                 " whenever the player is off that map; in the original once the player leaves it");
        }
        state.rules.emplace_back(simple.name, ruleArgs, target);
        if (simple.name == "Always") {
            break; // the rules after it are never reached in either engine
        }
    }
    return state;
}

std::string Translation::render(const std::vector<Built>& states, std::int64_t version)
{
    std::string name = text(quest_.name, "questname", false);
    if (reservedNames().count(Lower(name)) != 0 || name == "{" || name == "}") {
        note("questname " + Quoted(name) + " gets a trailing space, or the original's reader takes it as a keyword");
        name += ' ';
    }
    if (name.empty()) {
        name = " ";
    }
    const auto argsText = [](const std::string& function, const std::vector<EqfArg>& values) {
        std::string out;
        const std::optional<std::size_t> textAt = textArg(function);
        for (std::size_t i = 0; i < values.size(); ++i) {
            out += i == 0 ? "" : ", ";
            out += textAt && *textAt == i ? "\"" + argText(values[i]) + "\"" : argText(values[i]);
        }
        return out;
    };
    std::vector<std::string> lines{"// Quest " + std::to_string(questId_) + " from " + server() + ", " +
                                       kTranslatedHeader,
                                   "",
                                   "Main",
                                   "{",
                                   "\tquestname\t\"" + name + "\"",
                                   "\tversion\t\t" + std::to_string(version),
                                   "}"};
    for (const Built& state : states) {
        lines.insert(lines.end(), {"", "state " + state.name, "{"});
        if (!state.desc.empty()) {
            lines.push_back("\tdesc\t\t\"" + state.desc + "\"");
        }
        for (const auto& [function, values] : state.actions) {
            std::string line = "\taction\t\t";
            line.append(function).append("(").append(argsText(function, values)).append(");");
            lines.push_back(std::move(line));
        }
        for (const auto& [function, values, target] : state.rules) {
            std::string line = "\trule\t\t";
            line.append(function).append("(").append(argsText(function, values)).append(") goto ").append(target);
            lines.push_back(std::move(line));
        }
        lines.push_back("}");
    }
    std::string out;
    for (const std::string& line : lines) {
        out += line + "\r\n";
    }
    return out;
}

// The written file, read as the original reads it, must be the quest meant: else it is not translated (the tool
// never writes a quest the original would read differently).
void Translation::readBack(const std::string& text, const std::vector<Built>& states, std::int64_t version) const
{
    OriginalQuest back;
    try {
        back = ReadOriginalQuest(text);
    } catch (const OriginalQuestError& error) {
        throw NotTranslated(std::string("the translation does not load in the original: ") + error.what());
    }
    const auto slots = [](const std::vector<EqfArg>& values) {
        std::array<std::string, 4> out{};
        for (std::size_t i = 0; i < values.size() && i < kArgSlots; ++i) {
            out[i] = argText(values[i]);
        }
        return out;
    };
    bool same = back.states.size() == states.size();
    for (std::size_t i = 0; same && i < states.size(); ++i) {
        const Built& want = states[i];
        const OriginalQuestState& got = back.states[i];
        same = got.name == want.name && got.desc == want.desc && got.actions.size() == want.actions.size() &&
               got.rules.size() == want.rules.size();
        for (std::size_t a = 0; same && a < want.actions.size(); ++a) {
            same = got.actions[a].first == want.actions[a].first && want.actions[a].second.size() <= kArgSlots &&
                   got.actions[a].second == slots(want.actions[a].second);
        }
        for (std::size_t r = 0; same && r < want.rules.size(); ++r) {
            const auto& [name, values, target] = want.rules[r];
            same = std::get<0>(got.rules[r]) == name && values.size() <= kArgSlots &&
                   std::get<1>(got.rules[r]) == slots(values) && std::get<2>(got.rules[r]) == target;
        }
    }
    if (!same || back.version != version || !back.name) {
        throw NotTranslated("the translation does not read back as the quest meant in the original's reader");
    }
}

TranslatedQuest Translation::Translate()
{
    const EqfQuest& q = quest_;
    if (q.disabled) {
        throw NotTranslated("disabled in the source (" + server() + " never runs it)");
    }
    if (questId_ == 0) {
        throw NotTranslated("quest 0, which " + server() +
                            " starts by itself at login; the original starts a quest only from its quest NPC");
    }
    if (questId_ > kMaxQuest) {
        throw NotTranslated("quest " + std::to_string(questId_) + ": the original loads quests 1 to " +
                            std::to_string(kMaxQuest));
    }
    if (vendors_.count(questId_) == 0) {
        throw NotTranslated("no quest NPC (ENF type 15) has vendor id " + std::to_string(questId_) +
                            ", so nothing starts it");
    }
    if (q.State("begin") == nullptr) {
        throw NotTranslated("no begin state: " + server() + " starts a quest at begin");
    }
    checkLoads();
    for (const EqfState& state : q.states) {
        for (const EqfEntry& entry : state.entries) {
            if (entry.kind == "if" || entry.kind == "elseif" || entry.kind == "else") {
                throw NotTranslated("state " + state.name + ": `" + entry.kind +
                                    "` (a branch); the original's states have no branches");
            }
        }
    }
    for (const EqfState& state : q.states) {
        for (const EqfEntry& entry : state.entries) {
            for (const EqfCall* call : {&entry.first, entry.second ? &*entry.second : nullptr}) {
                usesDaily_ =
                    usesDaily_ || (call != nullptr && (call->name == "donedaily" || call->name == "resetdaily"));
            }
        }
    }
    for (const char* name : {"end", "done"}) {
        const EqfState* state = q.State(name);
        if (state != nullptr && std::any_of(state->entries.begin(), state->entries.end(),
                                            [](const EqfEntry& e) { return e.kind != "action"; })) {
            throw NotTranslated(std::string("state ") + name + " has rules, which " + server() +
                                " keeps checking after the quest has " +
                                (std::string(name) == "end" ? "ended" : "been reset") +
                                "; the original's ended quest has no state");
        }
    }
    if (q.hidden) {
        note("hidden: " + server() + " keeps it out of the quest list; the original lists every quest");
    }
    if (q.hiddenEnd) {
        note("hidden_end: " + server() + " drops it from the list once ended; the original keeps it in the history");
    }
    for (const EqfState& state : q.states) {
        stateName(state.name);
    }
    std::vector<const EqfState*> order{q.State("begin")};
    for (const EqfState& state : q.states) {
        if (state.name != "begin") {
            order.push_back(&state);
        }
    }
    std::vector<Built> built;
    built.reserve(order.size() + extra_.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        built.push_back(buildState(*order[i], i == 0));
    }
    built.insert(built.end(), extra_.begin(), extra_.end());
    for (const Built& state : built) {
        for (std::size_t i = 0; i < state.rules.size(); ++i) {
            const std::string& name = std::get<0>(state.rules[i]);
            if ((name == "GotItems" || name == "KilledNpcs") && i >= kCounterSlots) {
                throw NotTranslated("state " + state.name + ": " + name + " is rule " + std::to_string(i + 1) +
                                    "; the original keeps counters for the first " + std::to_string(kCounterSlots) +
                                    " rules only");
            }
        }
    }
    std::int64_t version = 0;
    if (q.version) { // the major version as it is, and EOSERV's own number for a major.minor one
        const auto [major, minor] = *q.version; // both 0 to 2147483647, as the reader caps them
        const auto packed = (static_cast<std::uint64_t>(major) << 16U) | static_cast<std::uint64_t>(minor);
        version = std::min(minor == 0 ? major : static_cast<std::int64_t>(packed), kIntMax);
    }
    const std::string written = render(built, version);
    readBack(written, built, version);
    TranslatedQuest out;
    out.cls = notes_.empty() ? "exact" : "approximate";
    out.differences = notes_;
    out.text = written;
    out.version = version;
    for (std::size_t i = 0; i < built.size(); ++i) {
        out.states.emplace_back(built[i].name, static_cast<std::int64_t>(i));
        std::vector<std::int64_t> kills;
        for (std::size_t r = 0; r < built[i].rules.size(); ++r) {
            if (std::get<0>(built[i].rules[r]) == "KilledNpcs") {
                kills.push_back(static_cast<std::int64_t>(r));
            }
        }
        if (kills.size() == 1) {
            out.counters.emplace_back(built[i].name, kills[0]);
        }
    }
    // The database import looks a character's progress up by the source's state names (EOSERV keeps the name,
    // REOSERV its index in source_states): a state written under another name (a keyword of the original's) is
    // found by its source name as well. No written name is a source name, so none is taken twice.
    const auto valueOf = [](const std::vector<std::pair<std::string, std::int64_t>>& list,
                            const std::string& key) -> const std::int64_t* {
        for (const auto& [name, value] : list) {
            if (name == key) {
                return &value;
            }
        }
        return nullptr;
    };
    for (const auto& [from, to] : names_) {
        if (from == to) {
            continue;
        }
        out.states.emplace_back(from, *valueOf(out.states, to));
        if (const std::int64_t* slot = valueOf(out.counters, to)) {
            out.counters.emplace_back(from, *slot);
        }
    }
    for (const EqfState& state : q.states) {
        out.sourceStates.push_back(state.name);
    }
    return out;
}

// ParseInt: 0 unless every character is a digit; StrToInt throws past INT_MAX, and the quest fails to load.
void checkNumber(const std::string& token)
{
    if (asciiDigits(token) && digitsValue(token) > kIntMax) {
        throw OriginalQuestError("the number " + token +
                                 " is too large: the original's loader stops, and the quest does not load");
    }
}

// The version as Borland's StrToInt reads it (Val): spaces first, a sign, then decimal digits, or hexadecimal after
// $ or 0x; the whole token, within 32 bits. Anything else leaves the version unread.
std::optional<std::int64_t> strToInt(const std::string& token)
{
    std::size_t i = token.find_first_not_of(' ');
    if (i == std::string::npos) {
        return std::nullopt;
    }
    bool negative = false;
    if (token[i] == '+' || token[i] == '-') {
        negative = token[i] == '-';
        ++i;
    }
    int base = 10;
    if (i < token.size() && token[i] == '$') {
        base = 16;
        ++i;
    } else if (i + 1 < token.size() && token[i] == '0' && (token[i + 1] == 'x' || token[i + 1] == 'X')) {
        base = 16;
        i += 2;
    }
    if (i >= token.size()) {
        return std::nullopt;
    }
    std::int64_t value = 0;
    for (; i < token.size(); ++i) {
        const char c = token[i];
        int digit = -1;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (base == 16 && c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else if (base == 16 && c >= 'A' && c <= 'F') {
            digit = c - 'A' + 10;
        }
        if (digit < 0) {
            return std::nullopt;
        }
        value = value * base + digit;
        if (value > kIntMax + 1) {
            return std::nullopt;
        }
    }
    value = negative ? -value : value;
    if (value > kIntMax) {
        return std::nullopt;
    }
    return value;
}

} // namespace

TranslatedQuest TranslateQuest(const std::string& text, std::int64_t questId, const std::string& source,
                               const std::set<std::int64_t>& questVendors, std::int64_t mapCount)
{
    TranslatedQuest out;
    EqfQuest quest;
    try {
        quest = ParseEqf(text);
    } catch (const EqfError& error) {
        out.cls = "untranslatable";
        out.reason = std::string("does not parse (") + error.what() + "); the source server does not load it either";
        return out;
    }
    try {
        return Translation(quest, questId, source, questVendors, mapCount).Translate();
    } catch (const NotTranslated& why) {
        out.cls = "untranslatable";
        out.reason = why.what();
        return out;
    }
}

std::vector<std::string> OriginalQuestTokens(const std::string& text)
{
    std::vector<std::string> out;
    std::size_t s = 0;
    std::size_t pos = 1;
    const std::size_t n = text.size();
    bool inQuote = false;
    bool inComment = false;
    while (n > s) {
        const std::size_t left = n - s;
        const char c = text[s + pos - 1];
        if (inQuote) {
            if (c == '"' || c == '\n') {
                inQuote = false;
                const std::ptrdiff_t keep =
                    static_cast<std::ptrdiff_t>(pos) - (c == '"' ? 1 : 2); // a line end drops the character before it
                if (keep > 0) {
                    out.push_back(text.substr(s, static_cast<std::size_t>(keep)));
                }
                s += pos;
                pos = 1;
            } else if (left == pos) {
                break;
            } else {
                ++pos;
            }
        } else if (inComment) {
            if (c == '\n') {
                inComment = false;
                s += pos;
                pos = 1;
            } else if (left == pos) {
                break;
            } else {
                ++pos;
            }
        } else if (c == '"') {
            inQuote = true;
            s += pos;
            pos = 1;
        } else if (c == '/' && left != pos && text[s + pos] == '/') {
            inComment = true;
            s += pos + 1;
            pos = 1;
        } else if (c == ' ' || c == ',' || c == ';' || c == '\t') {
            if (pos > 1) {
                out.push_back(text.substr(s, pos - 1));
            }
            s += pos;
            pos = 1;
        } else if (c == '(' || c == ')' || c == '{' || c == '}') {
            if (pos > 1) {
                out.push_back(text.substr(s, pos - 1));
            }
            out.emplace_back(1, c);
            s += pos;
            pos = 1;
        } else if (c == '\n') {
            if (pos > 2) {
                out.push_back(text.substr(s, pos - 2));
            }
            s += pos;
            pos = 1;
        } else if (left == pos) {
            out.push_back(text.substr(s));
            break;
        } else {
            ++pos;
        }
    }
    return out;
}

OriginalQuest ReadOriginalQuest(const std::string& text)
{
    OriginalQuest q;
    bool inState = false;
    std::string action;
    bool inActionArgs = false;
    std::string rule;
    bool inRuleArgs = false;
    bool expectGoto = false;
    bool expectGotoName = false;
    bool expectDesc = false;
    bool expectName = false;
    bool expectVersion = false;
    bool expectBrace = false;
    bool expectStateName = false;
    std::optional<OriginalQuestState> state;
    // The current action and rule: their places in the state's lists.
    std::size_t currentAction = 0;
    std::size_t currentRule = 0;
    const auto fill = [](std::array<std::string, 4>& data, const std::string& token) {
        for (std::string& slot : data) {
            if (slot.empty()) {
                slot = token;
                checkNumber(token);
                return true;
            }
        }
        return false;
    };
    for (const std::string& token : OriginalQuestTokens(text)) {
        if (inState) {
            if (!action.empty()) {
                if (token == ")") {
                    action.clear();
                    inActionArgs = false;
                    continue;
                }
                if (inActionArgs && fill(state->actions[currentAction].second, token)) {
                    continue;
                }
                if (token == "(") {
                    state->actions.emplace_back(action, std::array<std::string, 4>{});
                    currentAction = state->actions.size() - 1;
                    inActionArgs = true;
                    continue;
                }
            }
            if (expectGoto) {
                if (expectGotoName) {
                    std::get<2>(state->rules[currentRule]) = token;
                    expectGoto = false;
                    continue;
                }
                if (token == "goto") {
                    expectGotoName = true;
                    continue;
                }
                expectGoto = false;
            }
            if (!rule.empty()) {
                if (token == ")") {
                    rule.clear();
                    inRuleArgs = false;
                    expectGoto = true;
                    continue;
                }
                if (inRuleArgs && fill(std::get<1>(state->rules[currentRule]), token)) {
                    continue;
                }
                if (token == "(") {
                    state->rules.emplace_back(rule, std::array<std::string, 4>{}, "");
                    currentRule = state->rules.size() - 1;
                    inRuleArgs = true;
                    expectGotoName = false;
                    expectGoto = false;
                    continue;
                }
            }
            // The original's reader lowers a keyword with Borland's LowerCase: A to Z only.
            if (Lower(token) == "desc") {
                expectDesc = true;
                continue;
            }
            if (expectDesc) {
                state->desc = token;
                expectDesc = false;
                continue;
            }
            if (token.size() >= 3 && actionWords().count(token) != 0) {
                action = token;
                inActionArgs = false;
                continue;
            }
            if (token.size() >= 3 && ruleWords().count(token) != 0) {
                rule = token;
                inRuleArgs = false;
                continue;
            }
        }
        const std::string low = Lower(token);
        if (low == "questname") {
            expectName = true;
            continue;
        }
        if (low == "version") {
            expectVersion = true;
            continue;
        }
        if (low == "state") {
            expectBrace = true;
            expectStateName = true;
            continue;
        }
        if (expectName) {
            q.name = token;
            expectName = false;
        }
        if (expectVersion) {
            if (const std::optional<std::int64_t> value = strToInt(token)) {
                q.version = *value;
            }
            expectVersion = false;
        }
        if (expectStateName) {
            state = OriginalQuestState{token, "", {}, {}};
            expectStateName = false;
        }
        if (token == "{") {
            inState = expectBrace;
            expectBrace = false;
        } else if (token == "}" && inState) {
            q.states.push_back(*state);
            expectDesc = false;
            inState = false;
        }
    }
    return q;
}

bool IsTranslatedQuest(const std::string& data)
{
    return data.substr(0, data.find('\n')).find(kTranslatedHeader) != std::string::npos;
}

std::vector<std::string> OriginalQuestProblems(const std::string& data)
{
    std::vector<std::string> problems;
    for (std::size_t i = 0; i < data.size(); ++i) {
        if (data[i] == '\n' && (i == 0 || data[i - 1] != '\r')) {
            problems.emplace_back(
                "a line ends without a carriage return: the original drops the character before the line end");
            break;
        }
    }
    OriginalQuest quest;
    try {
        quest = ReadOriginalQuest(data);
    } catch (const OriginalQuestError& error) {
        problems.emplace_back(error.what());
        return problems;
    }
    if (quest.states.empty()) {
        problems.emplace_back("no state: the quest does nothing");
    }
    std::set<std::string> names;
    for (const OriginalQuestState& state : quest.states) {
        names.insert(state.name);
    }
    for (const OriginalQuestState& state : quest.states) {
        for (const auto& [name, args, target] : state.rules) {
            if (names.count(target) == 0) {
                problems.push_back("state " + state.name + ": " + name + " goes to " +
                                   Quoted(target.empty() ? "no state" : target) +
                                   ", which is not a state of the quest");
            }
        }
    }
    return problems;
}

} // namespace verity::tools::world
