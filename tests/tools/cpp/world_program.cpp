#include "world_program.h"

#include "verity/tools/Child.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <random>
#include <sstream>
#include <stdexcept>

namespace verity::worldprogram {

namespace {

using tools::JsonValue;

constexpr std::chrono::seconds kTimeout{300}; // one run of the program

fs::path Repository()
{
    return fs::path(VERITY_SOURCE_DIR);
}

fs::path Tool()
{
    if (const char* given = std::getenv("VERITY_WORLDTOOL"); given != nullptr && *given != '\0') {
        const fs::path path(given);
        return path.is_absolute() ? path : Repository() / path;
    }
    return fs::path(VERITY_WORLDTOOL_PROGRAM);
}

std::string Lower(std::string_view text)
{
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return out;
}

std::string Trimmed(const std::string& text)
{
    const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    std::size_t start = 0;
    std::size_t end = text.size();
    while (start < end && blank(text[start])) {
        ++start;
    }
    while (end > start && blank(text[end - 1])) {
        --end;
    }
    return text.substr(start, end - start);
}

std::vector<std::string> Lines(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    return lines;
}

struct Kind {
    std::string_view prefix;
    std::size_t fixed;
    bool twoNames; // a name and a shout
};

Kind KindOf(std::string_view kind)
{
    if (kind == "eif") {
        return {"dat", 58, false};
    }
    if (kind == "enf") {
        return {"dtn", 39, false};
    }
    if (kind == "esf") {
        return {"dsl", 51, true};
    }
    return {"dat", 14, false};
}

// AnsiString's SubString and Delete over a server pub's bytes after the magic, 1-based as the loaders use them; a
// SubString past the end gives what is there.
class Reader {
public:
    explicit Reader(std::string data) : data_(std::move(data)) {}

    std::string Sub(std::int64_t start, std::int64_t length) const
    {
        const auto from = static_cast<std::size_t>(std::max<std::int64_t>(start - 1, 0));
        if (from >= data_.size() || length <= 0) {
            return {};
        }
        return data_.substr(from, static_cast<std::size_t>(length));
    }
    std::int64_t Num(std::int64_t start, std::int64_t length) const { return Decode(Sub(start, length)); }
    void Delete(std::int64_t length) { data_.erase(0, std::min(static_cast<std::size_t>(length), data_.size())); }
    std::size_t Left() const { return data_.size(); }

private:
    std::string data_;
};

bool HasMagic(const std::string& data, std::string_view magic)
{
    if (data.compare(0, 3, magic) != 0) {
        ADD_FAILURE() << "not a server pub with the magic " << magic;
        return false;
    }
    return true;
}

bool Canonical(const JsonValue& a, const JsonValue& b);

bool SameMembers(const JsonValue& a, const JsonValue& b)
{
    if (a.members.size() != b.members.size()) {
        return false;
    }
    for (const auto& [key, value] : a.members) {
        const JsonValue* other = b.find(key);
        if (other == nullptr || !Canonical(value, *other)) {
            return false;
        }
    }
    return true;
}

bool Canonical(const JsonValue& a, const JsonValue& b)
{
    if (a.kind != b.kind) {
        return false;
    }
    switch (a.kind) {
    case JsonValue::Kind::Null:
        return true;
    case JsonValue::Kind::Bool:
        return a.boolean == b.boolean;
    case JsonValue::Kind::Number:
        return a.integral && b.integral ? a.numberText == b.numberText : a.real == b.real;
    case JsonValue::Kind::String:
        return a.text == b.text;
    case JsonValue::Kind::Array:
        return std::equal(a.items.begin(), a.items.end(), b.items.begin(), b.items.end(), Canonical);
    case JsonValue::Kind::Object:
        return SameMembers(a, b);
    }
    return false;
}

} // namespace

// -- the program ---------------------------------------------------------------------------------------------------

ToolRun RunTool(const std::vector<std::string>& args)
{
    std::vector<std::string> command = {Text(Tool())};
    command.insert(command.end(), args.begin(), args.end());
    tools::ChildProcess child(command, tools::ChildOptions{{}, nullptr, tools::ChildPriority::Idle});
    child.CloseInput();
    ToolRun run;
    const std::optional<int> code = child.Wait(kTimeout);
    if (!code) {
        child.Kill();
        ADD_FAILURE() << "verity-worldtool ran past " << kTimeout.count() << " s: " << tools::ShownCommand(command);
    }
    run.code = code.value_or(-1);
    run.out = child.Rest(tools::ChildProcess::Stream::Out);
    run.err = child.Rest(tools::ChildProcess::Stream::Err);
    return run;
}

std::vector<std::string> VerifyProblems(const fs::path& folder)
{
    const ToolRun run = RunTool({"verify", "--server", Text(folder)});
    if (run.code == 0) {
        return {};
    }
    std::vector<std::string> problems;
    for (const std::string& line : Lines(Trimmed(run.out))) {
        if (!line.starts_with("verify: ") && !line.starts_with("exit ")) {
            problems.push_back(line);
        }
    }
    if (problems.empty()) {
        problems.push_back("exit " + std::to_string(run.code) + ": " + run.out + run.err);
    }
    return problems;
}

std::string LastLine(const std::string& text)
{
    const std::vector<std::string> lines = Lines(Trimmed(text));
    return lines.empty() ? std::string() : lines.back();
}

std::string Text(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::string ReadBytes(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot read " + Text(path));
    }
    std::ostringstream bytes;
    bytes << file.rdbuf();
    return bytes.str();
}

std::vector<std::string> Names(const fs::path& folder)
{
    std::vector<std::string> names;
    for (const fs::directory_entry& entry : fs::directory_iterator(folder)) {
        names.push_back(Text(entry.path().filename()));
    }
    std::sort(names.begin(), names.end());
    return names;
}

// -- JSON ----------------------------------------------------------------------------------------------------------

Json Json::operator[](std::string_view key) const
{
    if (value_ == nullptr || value_->kind != JsonValue::Kind::Object) {
        return Json();
    }
    return Json(value_->find(std::string(key)));
}

Json Json::operator[](std::size_t index) const
{
    if (value_ == nullptr || value_->kind != JsonValue::Kind::Array || index >= value_->items.size()) {
        return Json();
    }
    return Json(&value_->items[index]);
}

bool Json::Has(std::string_view key) const
{
    return value_ != nullptr && value_->find(std::string(key)) != nullptr;
}

std::string Json::Str() const
{
    return value_ != nullptr && value_->kind == JsonValue::Kind::String ? value_->text : std::string();
}

std::int64_t Json::Int() const
{
    return value_ != nullptr && value_->kind == JsonValue::Kind::Number ? value_->number : 0;
}

bool Json::Bool() const
{
    return value_ != nullptr && value_->kind == JsonValue::Kind::Bool && value_->boolean;
}

std::size_t Json::Size() const
{
    if (value_ == nullptr) {
        return 0;
    }
    return value_->kind == JsonValue::Kind::Array ? value_->items.size() : value_->members.size();
}

std::vector<Json> Json::Items() const
{
    std::vector<Json> items;
    if (value_ != nullptr && value_->kind == JsonValue::Kind::Array) {
        for (const JsonValue& item : value_->items) {
            items.emplace_back(&item);
        }
    }
    return items;
}

std::vector<std::string> Json::Strings() const
{
    std::vector<std::string> out;
    for (const Json& item : Items()) {
        out.push_back(item.Str());
    }
    return out;
}

std::vector<std::string> Json::Keys() const
{
    std::vector<std::string> keys;
    if (value_ != nullptr && value_->kind == JsonValue::Kind::Object) {
        for (const auto& member : value_->members) {
            keys.push_back(member.first);
        }
    }
    return keys;
}

JsonValue ParseJson(const std::string& text)
{
    return tools::ParseJson(text, tools::JsonReading::Lenient());
}

bool SameJson(const JsonValue& a, const JsonValue& b)
{
    return Canonical(a, b);
}

JsonValue& Member(JsonValue& object, const std::string& key)
{
    for (auto& member : object.members) {
        if (member.first == key) {
            return member.second;
        }
    }
    return object.set(key, JsonValue::Null());
}

void RemoveMember(JsonValue& object, const std::string& key)
{
    std::erase_if(object.members, [&key](const auto& member) { return member.first == key; });
}

std::vector<Json> Issues(const Json& report, std::string_view code)
{
    std::vector<Json> found;
    for (const Json& issue : report["issues"].Items()) {
        if (issue["code"].Str() == code) {
            found.push_back(issue);
        }
    }
    return found;
}

std::array<std::int64_t, 3> Counts(const Json& report, std::string_view what)
{
    const Json counts = report["counts"][what];
    return {counts["read"].Int(), counts["written"].Int(), counts["skipped"].Int()};
}

// -- the original's files ------------------------------------------------------------------------------------------

std::int64_t Decode(std::string_view data)
{
    std::int64_t value = 0;
    std::int64_t scale = 1;
    for (const char c : data) {
        const auto digit = static_cast<unsigned char>(c);
        if (digit == 254 || digit == 0) {
            break;
        }
        value += (digit - 1) * scale;
        scale *= 253;
    }
    return value;
}

std::string PartName(std::string_view kind, int part)
{
    std::string number = std::to_string(part);
    number.insert(0, 3 - std::min<std::size_t>(number.size(), 3), '0');
    return std::string(KindOf(kind).prefix) + number + "." + std::string(kind);
}

std::size_t RecordSize(std::string_view kind, std::string_view data, std::size_t at)
{
    const Kind info = KindOf(kind);
    std::size_t size = 0;
    if (info.twoNames) {
        if (at + 2 <= data.size()) {
            size =
                2 + static_cast<std::size_t>(Decode(data.substr(at, 1)) + Decode(data.substr(at + 1, 1))) + info.fixed;
        }
    } else if (at + 1 <= data.size()) {
        size = 1 + static_cast<std::size_t>(Decode(data.substr(at, 1))) + info.fixed;
    }
    return size != 0 && at + size <= data.size() ? size : 0;
}

std::size_t RecordsIn(std::string_view kind, const fs::path& path)
{
    const std::string data = ReadBytes(path);
    std::size_t count = 0;
    for (std::size_t at = 10; at < data.size(); ++count) {
        const std::size_t size = RecordSize(kind, data, at);
        if (size == 0) {
            ADD_FAILURE() << Text(path) << ": record " << count + 1 << " runs past the end of the file";
            break;
        }
        at += size;
    }
    return count;
}

Pub::Pub(std::string_view pubKind, const fs::path& folder) : kind(pubKind)
{
    bool haveHeader = false;
    for (int part = 1; part < 1000; ++part) {
        const fs::path path = folder / PartName(kind, part);
        if (!fs::is_regular_file(path)) {
            break;
        }
        const std::string data = ReadBytes(path);
        if (!haveHeader) {
            header = data.substr(0, 10);
            haveHeader = true;
        }
        partsRead.push_back(path);
        const auto count = static_cast<std::size_t>(Decode(header.substr(std::min<std::size_t>(header.size(), 7), 2)));
        std::size_t at = 10;
        while (records.size() < count && at < data.size()) {
            const std::size_t size = RecordSize(kind, data, at);
            if (size == 0) {
                ADD_FAILURE() << Text(path) << ": record " << records.size() + 1 << " runs past the end of the file";
                return;
            }
            records.push_back(data.substr(at, size));
            at += size;
        }
        if (records.size() >= count) {
            break;
        }
    }
}

std::string Pub::NameOf(std::size_t index) const
{
    const std::string& record = records.at(index);
    const std::size_t start = KindOf(kind).twoNames ? 2 : 1;
    return record.substr(start, static_cast<std::size_t>(Decode(record.substr(0, 1))));
}

std::int64_t Pub::Field(std::size_t index, std::pair<std::size_t, int> at) const
{
    const std::string& record = records.at(index);
    const std::string fixed = record.substr(record.size() - KindOf(kind).fixed);
    return Decode(fixed.substr(at.first, static_cast<std::size_t>(at.second)));
}

std::vector<fx::Shop> ReadShops(const std::string& data)
{
    std::vector<fx::Shop> shops;
    if (!HasMagic(data, "ESF")) {
        return shops;
    }
    Reader r(data.substr(3));
    while (true) {
        const std::int64_t n = r.Num(3, 1);
        fx::Shop shop{r.Num(1, 2), r.Sub(4, n), r.Num(n + 4, 1), r.Num(n + 5, 1), r.Num(n + 6, 1), {}, {}};
        const std::int64_t trades = r.Num(n + 7, 2);
        const std::int64_t crafts = r.Num(n + 9, 1);
        r.Delete(n + 9);
        for (std::int64_t i = 0; i < trades; ++i) {
            shop.trades.push_back({r.Num(1, 2), r.Num(3, 3), r.Num(6, 3), r.Num(9, 1)});
            r.Delete(9);
        }
        for (std::int64_t i = 0; i < crafts; ++i) {
            fx::Craft craft{r.Num(1, 2), {}};
            for (std::int64_t k = 0; k < 4; ++k) {
                craft.ingredients[static_cast<std::size_t>(k)] = {r.Num(3 + 3 * k, 2), r.Num(5 + 3 * k, 1)};
            }
            shop.crafts.push_back(craft);
            r.Delete(14);
        }
        shops.push_back(shop);
        if (r.Left() <= 9) {
            return shops;
        }
    }
}

std::vector<fx::Master> ReadMasters(const std::string& data)
{
    std::vector<fx::Master> masters;
    if (!HasMagic(data, "EMF")) {
        return masters;
    }
    Reader r(data.substr(3));
    while (true) {
        const std::int64_t n = r.Num(3, 1);
        fx::Master master{r.Num(1, 2), r.Sub(4, n), r.Num(n + 4, 1), r.Num(n + 5, 1), r.Num(n + 6, 1), {}};
        const std::int64_t count = r.Num(n + 7, 2);
        r.Delete(n + 8);
        for (std::int64_t i = 0; i < count; ++i) {
            fx::Skill skill{r.Num(1, 2), r.Num(3, 1), r.Num(4, 1), r.Num(5, 4), {}, {}};
            for (std::int64_t k = 0; k < 4; ++k) {
                skill.spellReqs[static_cast<std::size_t>(k)] = r.Num(9 + 2 * k, 2);
            }
            for (std::int64_t k = 0; k < 6; ++k) {
                skill.statReqs[static_cast<std::size_t>(k)] = r.Num(17 + 2 * k, 2);
            }
            master.skills.push_back(skill);
            r.Delete(28);
        }
        masters.push_back(master);
        if (r.Left() <= 9) {
            return masters;
        }
    }
}

std::vector<fx::Inn> ReadInns(const std::string& data)
{
    std::vector<fx::Inn> inns;
    if (!HasMagic(data, "EID")) {
        return inns;
    }
    Reader r(data.substr(3));
    while (true) {
        std::int64_t n = r.Num(3, 1);
        fx::Inn inn;
        inn.vendor = r.Num(1, 2);
        inn.name = r.Sub(4, n);
        inn.spawn = {r.Num(n + 4, 2), r.Num(n + 6, 1), r.Num(n + 7, 1)};
        inn.sleep = {r.Num(n + 8, 2), r.Num(n + 10, 1), r.Num(n + 11, 1)};
        inn.alternateLevel = r.Num(n + 12, 1);
        inn.alternate = {r.Num(n + 13, 2), r.Num(n + 15, 1), r.Num(n + 16, 1)};
        for (std::size_t i = 0; i < 3; ++i) {
            const std::int64_t q = r.Num(n + 17, 1);
            inn.questions[i] = q > 0 ? r.Sub(n + 18, q) : std::string();
            n += q + 1;
            const std::int64_t a = r.Num(n + 17, 1);
            inn.answers[i] = a > 0 ? r.Sub(n + 18, a) : std::string();
            n += a + 1;
        }
        r.Delete(n + 16);
        inns.push_back(inn);
        if (r.Left() <= 15) {
            return inns;
        }
    }
}

std::map<std::int64_t, std::vector<fx::Drop>> ReadDrops(const std::string& data)
{
    std::map<std::int64_t, std::vector<fx::Drop>> drops;
    if (!HasMagic(data, "EDF")) {
        return drops;
    }
    Reader r(data.substr(3));
    while (true) {
        const std::int64_t npc = r.Num(1, 2);
        const std::int64_t count = r.Num(3, 2);
        r.Delete(4);
        for (std::int64_t i = 0; i < count; ++i) {
            drops[npc].push_back({r.Num(1, 2), r.Num(3, 3), r.Num(6, 3), r.Num(9, 2)});
            r.Delete(10);
        }
        if (r.Left() <= 3) {
            return drops;
        }
    }
}

std::vector<fx::Talk> ReadTalk(const std::string& data)
{
    std::vector<fx::Talk> talk;
    if (!HasMagic(data, "ETF")) {
        return talk;
    }
    Reader r(data.substr(3));
    while (true) {
        fx::Talk npc{r.Num(1, 2), r.Num(3, 1), {}};
        const std::int64_t count = r.Num(4, 1);
        r.Delete(4);
        for (std::int64_t i = 0; i < count; ++i) {
            const std::int64_t length = r.Num(1, 1);
            npc.messages.push_back(r.Sub(2, length));
            r.Delete(length + 1);
        }
        talk.push_back(npc);
        if (r.Left() <= 3) {
            return talk;
        }
    }
}

// -- the original's quest reader --------------------------------------------------------------------------------------

namespace {

constexpr std::array<std::string_view, 20> kActions = {
    "AddNpcText", "AddNpcInput", "AddNpcChat", "SetMap",         "GiveItem",      "RemoveItem", "End",
    "Reset",      "SetClass",    "PlayMusic",  "PlaySound",      "ShowHint",      "GiveExp",    "RemoveExp",
    "GiveKarma",  "RemoveKarma", "Quake",      "EffectOnPlayer", "EffectOnCoord", "ResetDaily"};
constexpr std::array<std::string_view, 14> kRules = {
    "TalkedToNpc", "InputNpc",      "GotItems",   "LostItems", "Die",      "Disconnect", "TimeElapsed",
    "KilledNpcs",  "KilledPlayers", "EnterCoord", "EnterMap",  "LeaveMap", "Always",     "DoneDaily"};

template <std::size_t N> bool Registered(const std::array<std::string_view, N>& words, const std::string& token)
{
    return token.size() >= 3 && std::find(words.begin(), words.end(), token) != words.end();
}

// The first empty argument slot, or none when all four are taken.
std::string* FreeSlot(Arguments& args)
{
    const auto free = std::find(args.begin(), args.end(), std::string());
    return free == args.end() ? nullptr : &*free;
}

} // namespace

std::vector<std::string> OriginalTokens(std::string_view text)
{
    std::vector<std::string> out;
    const std::size_t n = text.size();
    std::size_t s = 0;
    std::size_t pos = 1;
    bool inQuote = false;
    bool inComment = false;
    const auto take = [&](std::size_t length) { out.emplace_back(text.substr(s, length)); };
    while (s < n) {
        const std::size_t left = n - s;
        const char c = text[s + pos - 1];
        if (inQuote) {
            if (c == '"' || c == '\n') {
                inQuote = false;
                const std::size_t drop = c == '"' ? 1 : 2; // a line end also drops the character before it
                if (pos > drop) {
                    take(pos - drop);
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
                take(pos - 1);
            }
            s += pos;
            pos = 1;
        } else if (c == '(' || c == ')' || c == '{' || c == '}') {
            if (pos > 1) {
                take(pos - 1);
            }
            out.emplace_back(1, c);
            s += pos;
            pos = 1;
        } else if (c == '\n') {
            if (pos > 2) {
                take(pos - 2);
            }
            s += pos;
            pos = 1;
        } else if (left == pos) {
            out.emplace_back(text.substr(s));
            break;
        } else {
            ++pos;
        }
    }
    return out;
}

OriginalQuest ReadOriginal(std::string_view text)
{
    OriginalQuest q;
    bool inState = false;
    std::string action; // the action or rule whose arguments come next ("" for none)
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
    OriginalState state;
    for (const std::string& token : OriginalTokens(text)) {
        if (inState) {
            if (!action.empty()) {
                if (token == ")") {
                    action.clear();
                    inActionArgs = false;
                    continue;
                }
                if (inActionArgs && !state.actions.empty()) {
                    if (std::string* slot = FreeSlot(state.actions.back().args)) {
                        *slot = token;
                        continue;
                    }
                }
                if (token == "(") {
                    state.actions.push_back({action, {}});
                    inActionArgs = true;
                    continue;
                }
            }
            if (expectGoto) {
                if (expectGotoName) {
                    state.rules.back().next = token;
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
                if (inRuleArgs && !state.rules.empty()) {
                    if (std::string* slot = FreeSlot(state.rules.back().args)) {
                        *slot = token;
                        continue;
                    }
                }
                if (token == "(") {
                    state.rules.push_back({rule, {}, {}});
                    inRuleArgs = true;
                    expectGotoName = false;
                    expectGoto = false;
                    continue;
                }
            }
            if (Lower(token) == "desc") {
                expectDesc = true;
                continue;
            }
            if (expectDesc) {
                state.desc = token;
                expectDesc = false;
                continue;
            }
            if (Registered(kActions, token)) {
                action = token;
                inActionArgs = false;
                continue;
            }
            if (Registered(kRules, token)) {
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
            std::int64_t value = 0;
            const char* first = token.data() + (token.starts_with('+') ? 1 : 0);
            const char* last = token.data() + token.size();
            const auto [end, error] = std::from_chars(first, last, value);
            if (error == std::errc() && end == last && value >= std::numeric_limits<std::int32_t>::min() &&
                value <= std::numeric_limits<std::int32_t>::max()) {
                q.version = value;
            }
            expectVersion = false;
        }
        if (expectStateName) {
            state = OriginalState{token, {}, {}, {}};
            expectStateName = false;
        }
        if (token == "{") {
            inState = expectBrace;
            expectBrace = false;
        } else if (token == "}" && inState) {
            q.states.push_back(state);
            expectDesc = false;
            inState = false;
        }
    }
    return q;
}

std::string GoldenQuest(const std::string& name)
{
    return ReadBytes(fx::QuestFixtures() / "translated" / name);
}

const tools::JsonValue& ExpectedQuests()
{
    static const tools::JsonValue expected = [] {
        tools::JsonValue all = ParseJson(ReadBytes(fx::QuestFixtures() / "expected.json"));
        const tools::JsonValue* quests = all.find("quests");
        return quests == nullptr ? tools::JsonValue::Object() : *quests;
    }();
    return expected;
}

// -- the seeded corruption -------------------------------------------------------------------------------------------

std::string Corrupt(Seeded& rng, const fs::path& path)
{
    std::string data = ReadBytes(path);
    static const std::vector<std::string> kHow = {"truncate", "flip", "garbage"};
    const std::string how = rng.Choice(kHow);
    if (how == "truncate" && !data.empty()) {
        data.resize(rng.Below(data.size()));
    } else if (how == "flip" && !data.empty()) {
        for (int i = rng.Between(1, 8); i > 0; --i) {
            const auto byte = static_cast<char>(rng.Below(256)); // the byte, then its place
            data[rng.Below(data.size())] = byte;
        }
    } else {
        for (int i = rng.Between(1, 64); i > 0; --i) {
            data += static_cast<char>(rng.Below(256));
        }
    }
    fx::WriteBytes(path, data);
    return how;
}

void CopyTree(const fs::path& from, const fs::path& to)
{
    fs::copy(from, to, fs::copy_options::recursive);
}

// -- the tests' folder
// -------------------------------------------------------------------------------------------------

void ProgramTest::SetUp()
{
    std::random_device random;
    for (int attempt = 0;; ++attempt) {
        tmp = fs::temp_directory_path() / ("worldtool-test-" + std::to_string(random()));
        if (fs::create_directory(tmp)) {
            break;
        }
        ASSERT_LT(attempt, 100) << "no fresh temporary folder";
    }
    base = tmp / "base";
    src = tmp / "eoserv";
    to = tmp / "out";
    fx::MakeBase(base);
}

void ProgramTest::TearDown()
{
    std::error_code error;
    fs::remove_all(tmp, error);
}

void ProgramTest::Source(std::string_view kind)
{
    fx::MakeEoserv(src, kind);
}

void ProgramTest::Write(const std::string& rel, std::string_view text)
{
    fx::WriteBytes(src / rel, text);
}

ImportRun ProgramTest::RunImport(const std::vector<std::string>& extra, const std::string& kind)
{
    std::vector<std::string> args = {"import",   "--source", kind,     "--from",   Text(src), "--base",
                                     Text(base), "--to",     Text(to), "--report", "json"};
    args.insert(args.end(), extra.begin(), extra.end());
    ToolRun run = RunTool(args);
    ImportRun result{run.code, tools::JsonValue::Null(), std::move(run.err)};
    if (!Trimmed(run.out).empty()) {
        result.report = ParseJson(run.out);
    }
    return result;
}

std::string ProgramTest::Read(const std::string& rel) const
{
    return ReadBytes(to / rel);
}

bool ProgramTest::Exists(const std::string& rel) const
{
    return fs::exists(to / rel);
}

std::map<std::string, std::string> ProgramTest::Proposed() const
{
    std::map<std::string, std::string> keys;
    const std::string text = Read("import/server.ini.proposed");
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find("\r\n", start);
        if (end == std::string::npos) {
            end = text.size();
        }
        const std::string line = text.substr(start, end - start);
        if (!line.empty() && line[0] != '#') {
            const std::size_t equals = line.find('=');
            keys[line.substr(0, equals)] = equals == std::string::npos ? std::string() : line.substr(equals + 1);
        }
        start = end + 2;
    }
    return keys;
}

} // namespace verity::worldprogram
