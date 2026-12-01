#include "V03Flow.h"

#include "Flow.h"
#include "Play.h"
#include "Walk.h"

#include "verity/tools/EoNumber.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <thread>
#include <tuple>

namespace verity::flows::v03 {

namespace fs = std::filesystem;
using walk::AC_DO;
using walk::Client;
using walk::Columns;
using walk::Game;
using walk::View;
using SteadyClock = std::chrono::steady_clock;

namespace {

inline constexpr int OP_MAGIC = 12;
inline constexpr int OP_CHAT = 18;
inline constexpr int OP_PLAYERS = 22;
inline constexpr int OP_PLAYER = 23;
inline constexpr int OP_PAPERDOLL = 30;
inline constexpr int OP_BARBER = 38;
inline constexpr int OP_GAMEBAR = 42;
inline constexpr int OP_M_NPC = 44; // a spell's hit on an npc (Playercommand.h)
inline constexpr int AC_ADD = 7;
inline constexpr int AC_BUY = 11;
inline constexpr int AC_OPEN = 13;
inline constexpr int AC_CLOSE = 14;
inline constexpr int AC_PRIVATE = 20;
inline constexpr int AC_SYSTEM = 23;
inline constexpr int AC_JUNK = 25;
inline constexpr int AC_TARGET = 31;
inline constexpr int CHARACTER_EXISTS = 1; // CharacterReply_Exists
inline constexpr int BARBER_TYPE = 10;
inline constexpr long long DISCOVER_SPELL = 5; // Small Thunder, retyped to K's discover spell (skill type 3)
inline constexpr long long ATTACK_SPELL = 4;   // Small Fire, skill type 1
inline constexpr long long ITEM_TYPE_STATIC = 0;
inline constexpr long long ITEM_TYPE_WEAPON = 10;
inline constexpr long long BOSS_HP = 3;
inline constexpr Seconds kQuiet{1.5};
inline constexpr Seconds kSave{30.0};
inline constexpr Version kV03 = {0, 3, 29};
// A saved title that only the original's entry cut changes (A-V03-TITLE): a quote, a ';', capitals
inline constexpr std::string_view kSavedTitle = "Ann's;X";
// A title K's box can give that would end its literal in the save query: stored as typed (A-SQLTEXT's escape)
inline constexpr std::string_view kTypedTitle = "Bob's \\ x";
const std::string& BreakText()
{
    static const std::string breakText(1, static_cast<char>(kBreak));
    return breakText;
}
const std::map<std::string, std::string>& MixedClients()
{
    static const std::map<std::string, std::string> mixedClients{{"VERITY_GAME_CLIENTS", "0.0.28, 0.3.29"}};
    return mixedClients;
}

struct Options {
    fs::path exe;
    fs::path dbtool;
    fs::path root;
};

// data[from:to], as a slice cuts it: short or empty past the end.
std::string_view Slice(std::string_view data, std::size_t from, std::size_t to)
{
    from = std::min(from, data.size());
    to = std::min(std::max(to, from), data.size());
    return data.substr(from, to - from);
}

long long Num(std::string_view data, std::size_t from, std::size_t to)
{
    return static_cast<long long>(tools::DecodeEoNumber(Slice(data, from, to)));
}

std::size_t At(long long value)
{
    return static_cast<std::size_t>(value);
}

std::string Enc(long long value, int width)
{
    return tools::EncodeEoNumber(static_cast<std::uint64_t>(value), width);
}

// The parts of `data` between its breaks, empty ones too.
std::vector<std::string> Split(std::string_view data)
{
    std::vector<std::string> parts;
    for (;;) {
        const std::size_t end = data.find(static_cast<char>(kBreak));
        parts.emplace_back(data.substr(0, end));
        if (end == std::string_view::npos) {
            return parts;
        }
        data.remove_prefix(end + 1);
    }
}

bool Contains(std::string_view data, std::string_view part)
{
    return data.find(part) != std::string_view::npos;
}

// What the checks show of the values they compare, written as the values' literals.
std::string Text(std::string_view bytes, bool asBytes = true)
{
    const bool doubled = Contains(bytes, "'") && !Contains(bytes, "\"");
    const char quote = doubled ? '"' : '\'';
    std::string out = asBytes ? "b" : "";
    out += quote;
    for (const char ch : bytes) {
        const auto c = static_cast<unsigned char>(ch);
        if (ch == '\\' || ch == quote) {
            out += '\\';
            out += ch;
        } else if (ch == '\t') {
            out += "\\t";
        } else if (ch == '\n') {
            out += "\\n";
        } else if (ch == '\r') {
            out += "\\r";
        } else if (c < 32 || c >= 127) {
            char hex[5];
            std::snprintf(hex, sizeof hex, "\\x%02x", c);
            out += hex;
        } else {
            out += ch;
        }
    }
    return out + quote;
}

std::string Joined(const std::vector<std::string>& items, const char* open, const char* close)
{
    std::string out = open;
    for (std::size_t i = 0; i < items.size(); ++i) {
        out += (i == 0 ? "" : ", ") + items[i];
    }
    if (items.size() == 1 && std::string_view(open) == "(") {
        out += ',';
    }
    return out + close;
}

std::string List(const std::vector<std::string>& items)
{
    return Joined(items, "[", "]");
}

std::string Tuple(const std::vector<std::string>& items)
{
    return Joined(items, "(", ")");
}

std::string Ints(const std::vector<long long>& values, bool tuple = false)
{
    std::vector<std::string> items;
    items.reserve(values.size());
    for (const long long v : values) {
        items.push_back(std::to_string(v));
    }
    return tuple ? Tuple(items) : List(items);
}

std::string Texts(const std::vector<std::string>& values)
{
    std::vector<std::string> items;
    items.reserve(values.size());
    for (const std::string& v : values) {
        items.push_back(Text(v));
    }
    return List(items);
}

std::string Shown(const std::optional<long long>& value)
{
    return value ? std::to_string(*value) : "None";
}

std::string Shown(const std::optional<std::pair<long long, long long>>& value)
{
    return value ? Ints({value->first, value->second}, true) : "None";
}

std::string Kinds(const std::vector<Packet>& packets)
{
    std::vector<std::string> items;
    items.reserve(packets.size());
    for (const Packet& p : packets) {
        items.push_back(Ints({p.family, p.action}, true));
    }
    return List(items);
}

std::string Shown(const std::vector<Packet>& packets)
{
    std::vector<std::string> items;
    items.reserve(packets.size());
    for (const Packet& p : packets) {
        items.push_back(Tuple({std::to_string(p.family), std::to_string(p.action), Text(p.data)}));
    }
    return List(items);
}

// (action, data) pairs.
using Replies = std::vector<std::pair<int, std::string>>;
std::string Shown(const Replies& replies)
{
    std::vector<std::string> items;
    for (const auto& [action, data] : replies) {
        items.push_back(Tuple({std::to_string(action), Text(data)}));
    }
    return List(items);
}

std::string SpacedHex(std::string_view bytes)
{
    std::string out;
    for (const char ch : bytes) {
        char hex[4];
        std::snprintf(hex, sizeof hex, out.empty() ? "%02x" : " %02x", static_cast<unsigned char>(ch));
        out += hex;
    }
    return out;
}

std::vector<Packet> Of(const std::vector<Packet>& packets, const std::set<int>& families)
{
    std::vector<Packet> out;
    for (const Packet& p : packets) {
        if (families.count(p.family) != 0) {
            out.push_back(p);
        }
    }
    return out;
}

std::vector<std::string> Data(const std::vector<Packet>& packets, int family, int action)
{
    return walk::Has(packets, family, {action});
}

bool Answered(const std::vector<Packet>& packets)
{
    return !walk::Has(packets, walk::OP_NPC, {AC_RESULT, walk::AC_HIT, AC_CONFIRM}).empty();
}

bool Lost(const std::vector<Packet>& packets)
{
    return std::any_of(packets.begin(), packets.end(), [](const Packet& p) { return p.family == -1; });
}

Columns PlaceAt(long long y = 9)
{
    return {{"nav_map", Value(1LL)}, {"nav_x", Value(12LL)}, {"nav_y", Value(y)}};
}

Columns With(Columns columns, const Columns& more)
{
    columns.insert(columns.end(), more.begin(), more.end());
    return columns;
}

std::map<std::string, std::string> Mixed(const std::map<std::string, std::string>& more = {})
{
    std::map<std::string, std::string> env = MixedClients();
    env.insert(more.begin(), more.end());
    return env;
}

std::string Error(const char* kind, const std::exception& e)
{
    return std::string(" (") + kind + ": " + e.what() + ")";
}

// Runs a section's steps on its server. A connection that closes or a reply that does not come is a failed check,
// `stays` with the error, when the section names one; anything else prints the server's last log lines and goes on
// up. The server is stopped and its database removed whatever happened.
template <class Steps>
void Section(Checks& check, Server& server, const fs::path& db, const std::string& stays, Steps&& steps)
{
    Finally(
        [&] {
            try {
                steps();
            } catch (const ConnectionError& e) {
                if (stays.empty()) {
                    Checks::Line(walk::LastLog(server));
                    throw;
                }
                check(false, stays + Error("ConnectionError", e));
            } catch (const TimeoutError& e) {
                if (stays.empty()) {
                    Checks::Line(walk::LastLog(server));
                    throw;
                }
                check(false, stays + Error("TimeoutError", e));
            } catch (...) {
                Checks::Line(walk::LastLog(server));
                throw;
            }
        },
        [&] {
            server.Stop();
            Remove(db);
        });
}

// The same on a new game (walk::NewGame): its server and database.
template <class Steps> void Section(Checks& check, Game& game, const std::string& stays, Steps&& steps)
{
    Section(check, *game.started.server, game.db, stays, std::forward<Steps>(steps));
}

// Runs `steps` on a copy of the server folder, then removes the copy whatever happened.
template <class Steps> void OnCopy(const fs::path& copy, Steps&& steps)
{
    Finally(std::forward<Steps>(steps), [&] { Remove(copy); });
}

Game Play(const Options& o, const fs::path& root, const std::string& label,
          const std::map<std::string, std::string>& env, const Columns& columns, Version version = kVersion0028)
{
    return walk::NewGame(o.exe, o.dbtool, root, label, env, columns, version);
}

// A new database data/walk_flow_<label>.sqlite and a server on it, with no player yet.
struct Bare {
    account::Started started;
    fs::path db;
};
Bare BareServer(const Options& o, const fs::path& root, const std::string& label,
                const std::map<std::string, std::string>& env)
{
    const std::string dbName = "walk_flow_" + label + ".sqlite";
    const fs::path db = root / "data" / dbName;
    Remove(db);
    Dbtool(o.dbtool, {"init", Utf8(db)});
    return {walk::Start(o.exe, root, dbName, env), db};
}

void CheckStays(Checks& check, Client& c)
{
    const View after = c.Look();
    check(true, "the connection stays: the refresh still answers (the player at " + std::to_string(after.x) + "," +
                    std::to_string(after.y) + ")");
}

// A player who only watches: a thread of its own reads every packet it is sent (answering the server's pings, which
// remove a player who misses two) until Stop. A connection that fails ends the reading with a packet of family -1.
class Watcher {
public:
    explicit Watcher(Client& c) : c_(c)
    {
        c_.s.answerPings = true;
        thread_ = std::thread([this] { Run(); });
    }
    // NOLINTNEXTLINE(bugprone-exception-escape): join throws only when the OS cannot join; ~thread would terminate too
    ~Watcher() { Join(); }
    Watcher(const Watcher&) = delete;
    Watcher& operator=(const Watcher&) = delete;
    Watcher(Watcher&&) = delete;
    Watcher& operator=(Watcher&&) = delete;

    // What it read; the client is the caller's again.
    std::vector<Packet> Stop()
    {
        Join();
        return got_;
    }

private:
    void Join()
    {
        done_ = true;
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    void Run()
    {
        while (!done_) {
            try {
                for (Packet& p : c_.Packets(Seconds(0.2))) {
                    got_.push_back(std::move(p));
                }
            } catch (const std::exception& e) {
                got_.push_back({-1, -1, e.what()});
                return;
            }
        }
    }

    Client& c_;
    std::vector<Packet> got_;
    std::atomic<bool> done_{false};
    std::thread thread_;
};

// --- the server folder's copies -----------------------------------------------------------------------------------

// A copy of the server folder beside it, `suffix` after its name, without its databases.
fs::path CopyRoot(const fs::path& root, const std::string& suffix)
{
    fs::path base = root;
    if (!base.has_filename()) {
        base = base.parent_path();
    }
    const fs::path copy = base.parent_path() / PathOf(Utf8(base.filename()) + suffix);
    Remove(copy);
    CopyFolder(base, copy, [](const std::string& name) { return Contains(name, ".sqlite"); });
    return copy;
}

// server.ini's MaxClones line set to 20: the original refuses more than MaxClones connections from one address, and
// the flows run three players from 127.0.0.1. Each line keeps its end.
void TwentyClones(const fs::path& root)
{
    const fs::path ini = root / "config" / "server.ini";
    const std::string text = tools::ReadFile(ini);
    static const std::regex maxClones("^maxclones[ \\t]*=.*", std::regex::icase);
    std::string out;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t end = text.find('\n', pos);
        std::string line = text.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        const bool cr = !line.empty() && line.back() == '\r';
        if (cr) {
            line.pop_back();
        }
        if (std::regex_match(line, maxClones)) {
            line = "MaxClones = 20";
        }
        out += line + (cr ? "\r" : "") + (end == std::string::npos ? "" : "\n");
        pos = end == std::string::npos ? text.size() : end + 1;
    }
    tools::WriteFile(ini, out);
}

// The items of a type with no level, class or stat requirement in the server's first item file, as (id, the offset of
// its fields), read as the server reads it (Itemvalues.cpp Load): a 10-byte header with the count, then each record
// as a name length, the name and 58 bytes of fields.
std::vector<std::pair<long long, std::size_t>> FreeItems(const fs::path& pub, long long type)
{
    const std::string data = tools::ReadFile(pub / "dat001.eif");
    const long long total = Num(data, 7, 9);
    std::vector<std::pair<long long, std::size_t>> found;
    std::size_t offset = 10;
    for (long long id = 1; id <= std::min(total, 900LL); ++id) {
        const std::size_t fields = offset + 1 + At(Num(data, offset, offset + 1));
        const std::string_view record = Slice(data, fields, fields + 58);
        const std::string_view requirements = Slice(record, 37, 53);
        bool free = true;
        for (std::size_t i = 0; i < requirements.size(); ++i) {
            free = free && Num(requirements, i, i + 1) == 0;
        }
        if (Num(record, 2, 3) == type && free) {
            found.emplace_back(id, fields);
        }
        offset = fields + 58;
    }
    return found;
}

std::pair<long long, long long> FreeWeapons(const fs::path& pub)
{
    const auto weapons = FreeItems(pub, ITEM_TYPE_WEAPON);
    if (weapons.size() < 2) {
        throw FlowError("the item file has fewer than two weapons without requirements");
    }
    return {weapons[0].first, weapons[1].first};
}

} // namespace

Retyped RetypedRoot(const fs::path& root, const std::vector<std::pair<long long, long long>>& types)
{
    Retyped r{CopyRoot(root, "-v03items"), {}, {}, {}};
    const fs::path eif = r.root / "pub" / "dat001.eif";
    std::string data = tools::ReadFile(eif);
    const auto statics = FreeItems(r.root / "pub", ITEM_TYPE_STATIC);
    for (std::size_t i = 0; i < std::min(statics.size(), types.size()); ++i) {
        const auto [id, fields] = statics[i];
        const auto [type, spec] = types[i];
        data.replace(fields + 2, 1, Enc(type, 1));
        data.replace(fields + 32, 3, Enc(spec, 3));
        r.byType.emplace(type, id);
        r.bySpec[{type, spec}] = id;
        r.ids.push_back(id);
    }
    tools::WriteFile(eif, data);
    return r;
}

namespace {

// The fields of npc `npc` in the npc file's bytes (Npcvalues.cpp Load: a 10-byte header, then each record as a name
// length, the name and 39 bytes of fields).
std::size_t NpcFields(const std::string& data, long long npc)
{
    std::size_t offset = 10;
    for (long long i = 1; i < npc; ++i) {
        offset += 1 + At(Num(data, offset, offset + 1)) + 39;
    }
    return offset + 1 + At(Num(data, offset, offset + 1));
}

// A copy of the server folder whose npc file gives `npc` the boss value 1 and BOSS_HP hp: the record's 2 bytes after
// its graphic (2) and race (1), and its 3 bytes at 11. Its server.ini takes 20 connections from one address.
fs::path BossedRoot(const fs::path& root, long long npc)
{
    const fs::path copy = CopyRoot(root, "-v03boss");
    const fs::path enf = copy / "pub" / "dtn001.enf";
    std::string data = tools::ReadFile(enf);
    const std::size_t fields = NpcFields(data, npc);
    data.replace(fields + 3, 2, Enc(1, 2));
    data.replace(fields + 11, 3, Enc(BOSS_HP, 3)); // few enough for a level-0 player's hits of 0 or 1
    tools::WriteFile(enf, data);
    TwentyClones(copy);
    return copy;
}

// A copy of the server folder whose npc file gives `npc` the npc type 10, a barber (the record's 2 bytes at 7,
// Packets.cpp BARBER OPEN reads type 10). Its server.ini takes 20 connections from one address.
fs::path BarberRoot(const fs::path& root, long long npc)
{
    const fs::path copy = CopyRoot(root, "-v03barber");
    const fs::path enf = copy / "pub" / "dtn001.enf";
    std::string data = tools::ReadFile(enf);
    data.replace(NpcFields(data, npc) + 7, 2, Enc(BARBER_TYPE, 2));
    tools::WriteFile(enf, data);
    TwentyClones(copy);
    return copy;
}

// Quest 1 (version 7): 5000 experience at any event, with CRLF line ends as a quest file has them.
constexpr std::string_view kQuestLevel =
    "Main\r\n{\r\n\tquestname\t\"Verity level-up\"\r\n\tversion\t\t7\r\n}\r\n\r\n"
    "state Begin\r\n{\r\n\tdesc\t\t\"Any event\"\r\n\trule\t\tAlways() goto Reward\r\n}\r\n\r\n"
    "state Reward\r\n{\r\n\tdesc\t\t\"Done\"\r\n\taction\t\tGiveExp(5000)\r\n}\r\n";

// A copy of the server folder whose quest 1 (version 7) gives 5000 experience at any event.
fs::path QuestRoot(const fs::path& root)
{
    const fs::path copy = CopyRoot(root, "-v03quest");
    tools::WriteFile(copy / "quests" / "00001.txt", kQuestLevel);
    return copy;
}

// A copy of the server folder whose spell file gives DISCOVER_SPELL skill type 3: the record's 3 bytes at 11 behind
// its name and chant (Skillvalues.cpp Load: a 10-byte header, then each record as the name length, the chant length,
// the name, the chant and 51 bytes of fields).
fs::path DiscoverRoot(const fs::path& root)
{
    const fs::path copy = CopyRoot(root, "-v03spell");
    const fs::path esf = copy / "pub" / "dsl001.esf";
    std::string data = tools::ReadFile(esf);
    std::size_t offset = 10;
    auto lengths = [&] { return At(Num(data, offset, offset + 1) + Num(data, offset + 1, offset + 2)); };
    for (long long i = 1; i < DISCOVER_SPELL; ++i) {
        offset += 2 + lengths() + 51;
    }
    data.replace(offset + 2 + lengths() + 11, 3, Enc(3, 3));
    tools::WriteFile(esf, data);
    return copy;
}

// --- the sections ---------------------------------------------------------------------------------------------------

void InGamePairs(const Options& o, Checks& check)
{
    // The label names the account and the character (walkerkay): letters only, as the original's character create
    // drops a connection whose name has a digit in it
    Game game = Play(o, o.root, "kay", MixedClients(), PlaceAt(), kV03);
    Client& c = *game.client;
    Section(check, game, "the connection stays", [&] {
        c.Look();
        const struct {
            const char* label;
            int family;
            int action;
            std::string data;
        } requests[] = {
            {"ITEM PUBLIC", OP_ITEM, AC_PUBLIC, Enc(1, 2) + "Hero"},
            {"ADMIN GET (kind 3)", OP_ADMIN, AC_GET, Enc(3, 1) + Enc(1, 2)},
            {"CAPTCHA RESULT", OP_CAPTCHA, AC_RESULT, Enc(1, 2) + "abcde"},
            {"CAPTCHA REQUEST", OP_CAPTCHA, AC_REQUEST, Enc(1, 2)},
        };
        for (const auto& r : requests) {
            c.s.Send(r.family, r.action, r.data);
            const auto answers = Of(c.Packets(kQuiet), {OP_ITEM, OP_ADMIN, OP_CAPTCHA});
            check(answers.empty(), std::string(r.label) + " from a 0.3 player in the game gets no reply (" +
                                       std::to_string(answers.size()) + " packet(s))");
        }
        CheckStays(check, c);
    });
}

// PAPERDOLL SWAP as the 0.3.29K client reads it (Packetproces.cpp OP_PAPERDOLL): the player id, two flags, five
// looks; the item put on, the amount of it left, the slot; the item that came off and the amount of it held.
struct Swap {
    long long item = 0;
    long long left = 0;
    long long returned = 0;
    long long held = 0;
    long long length = 0;
    bool operator==(const Swap&) const = default;
};
Swap SwapFields(std::string_view d)
{
    return {Num(d, 14, 16), Num(d, 16, 19), Num(d, 20, 22), Num(d, 22, 25), static_cast<long long>(d.size())};
}
std::string Shown(const std::vector<Swap>& swaps)
{
    std::vector<std::string> items;
    items.reserve(swaps.size());
    for (const Swap& s : swaps) {
        items.push_back("{'item': " + std::to_string(s.item) + ", 'left': " + std::to_string(s.left) +
                        ", 'returned': " + std::to_string(s.returned) + ", 'held': " + std::to_string(s.held) +
                        ", 'length': " + std::to_string(s.length) + "}");
    }
    return List(items);
}
std::vector<Swap> Swaps(const std::vector<Packet>& packets)
{
    std::vector<Swap> out;
    for (const std::string& d : Data(packets, OP_PAPERDOLL, AC_SWAP)) {
        out.push_back(SwapFields(d));
    }
    return out;
}

std::vector<Packet> Equip(Client& c, long long item)
{
    c.s.Send(OP_PAPERDOLL, AC_ADD, Enc(item, 2) + Enc(0, 1));
    return Of(c.Packets(kQuiet), {OP_PAPERDOLL});
}

std::string Invblob(const std::vector<std::pair<long long, long long>>& held)
{
    std::string blob;
    for (const auto& [item, amount] : held) {
        blob += std::to_string(item) + ":" + std::to_string(amount) + ":";
    }
    return blob + "EOF";
}

void PaperdollSwap(const Options& o, Checks& check)
{
    const auto [worn, held] = FreeWeapons(o.root / "pub");
    const Columns columns = With(PlaceAt(), {{"eq_weapon", Value(worn)}, {"invblob", Value(Invblob({{held, 1}}))}});
    for (const auto& [label, version] : {std::pair{"swap", kV03}, std::pair{"olden", kVersion0028}}) {
        Game game = Play(o, o.root, label, MixedClients(), columns, version);
        Client& c = *game.client;
        Section(check, game, std::string(label) + ": the connection stays", [&] {
            c.Look();
            const auto first = Equip(c, held);
            if (version == kVersion0028) {
                check(first.empty(), "0.0.28: an equip over a worn weapon gets no reply, as from the original (" +
                                         std::to_string(first.size()) + " packet(s))");
                return;
            }
            const auto got = Swaps(first);
            check(got.size() == 1 && first.size() == 1,
                  "0.3: the equip over the worn weapon gets one PAPERDOLL SWAP (" + Kinds(first) + ")");
            check(!got.empty() && got.front() == Swap{held, 0, worn, 1, 51},
                  "0.3: SWAP puts on " + std::to_string(held) + " (none left) and returns " + std::to_string(worn) +
                      " (1 held), stats after: " + Shown(got));
            const auto back = Swaps(Equip(c, worn));
            check(!back.empty() && back.front() == Swap{worn, 0, held, 1, 51},
                  "0.3: equipping " + std::to_string(worn) + " swaps them back: " + Shown(back));
            CheckStays(check, c);
        });
    }
}

std::vector<std::string> ItemResults(const std::vector<Packet>& packets)
{
    return Data(packets, OP_ITEM, AC_RESULT);
}

std::vector<long long> FirstBytes(const std::vector<std::string>& data)
{
    std::vector<long long> out;
    out.reserve(data.size());
    for (const std::string& d : data) {
        out.push_back(Num(d, 0, 1));
    }
    return out;
}

// The saved title of character `name`, once it is `want`, read for kSave at most (the logout's save goes through the
// database queue); what it last read.
std::optional<std::string> SavedTitle(const fs::path& db, const std::string& name, std::string_view want)
{
    const auto end = SteadyClock::now() + std::chrono::duration_cast<SteadyClock::duration>(kSave);
    for (;;) {
        std::optional<std::string> title;
        for (const Row& row : Query(db, "SELECT name, title FROM endl_characters")) {
            if (row.cells.at(0).bytes == name) {
                title = row.cells.at(1).bytes;
            }
        }
        if (title == want || SteadyClock::now() >= end) {
            return title;
        }
        Sleep(Seconds(0.1));
    }
}

void ItemTypes(const Options& o, Checks& check)
{
    const long long skin = 2;
    const long long spell = 1;
    const long long style = 5;
    const Retyped b = RetypedRoot(o.root, {{5, skin}, {7, spell}, {28, 0}, {29, style}, {29, 0}});
    Finally(
        [&] {
            const long long kept = FreeItems(b.root / "pub", ITEM_TYPE_STATIC).at(0).first; // a static item still
            const long long shaver = b.bySpec.at({29, 0});
            const auto id = [&](long long type) { return b.byType.at(type); };
            const Columns columns =
                With(PlaceAt(),
                     {{"invblob",
                       Value(Invblob({{kept, 2}, {id(5), 1}, {id(7), 1}, {id(28), 1}, {id(29), 1}, {shaver, 2}}))},
                      {"title", Value(std::string(kSavedTitle))}});
            for (const auto& [label, version] : {std::pair{"items", kV03}, std::pair{"oldie", kVersion0028}}) {
                Game game = Play(o, b.root, label, MixedClients(), columns, version);
                Client& c = *game.client;
                Section(check, game, std::string(label) + ": the connection stays", [&] {
                    c.Look();
                    c.s.Send(OP_PAPERDOLL, AC_REQUEST, Enc(c.s.playerId, 2));
                    const std::vector<std::string> parts = Split(c.s.Expect(OP_PAPERDOLL, AC_RESULT));
                    const std::string shown = parts.size() > 3 ? parts[3] : "";
                    const std::string entered = version == kV03 ? "Ann'sX" : "annsx";
                    check(shown == entered, std::string(label) + ": the saved title " + Text(kSavedTitle, false) +
                                                " enters as " + Text(entered) + " (" + Text(shown) + ")");
                    c.s.Send(OP_ITEM, AC_DO, Enc(kept, 2));
                    if (version == kVersion0028) {
                        // The original's ITEM DO has no return for a type it does not use: it falls through to the end
                        // of the dispatch, which drops the connection (the item already taken)
                        bool closed = true;
                        try {
                            c.s.WaitClosed(kQuiet * 4);
                        } catch (const TimeoutError&) {
                            closed = false;
                        }
                        check(closed, "0.0.28: a static item used drops the connection, as from the original");
                        return;
                    }
                    const auto used = Of(c.Packets(kQuiet), {OP_ITEM});
                    c.s.Send(OP_ITEM, AC_JUNK, Enc(kept, 2) + Enc(1, 3));
                    const auto junk = Data(c.Packets(kQuiet), OP_ITEM, AC_JUNK);
                    const std::optional<long long> left =
                        junk.empty() ? std::nullopt : std::optional<long long>(Num(junk[0], 5, 9));
                    check(used.empty() && left == 1, "0.3: a static item used is kept with no reply (replies " +
                                                         Shown(used) +
                                                         ", left after junking one of two: " + Shown(left) + ")");
                    const struct {
                        long long type;
                        std::size_t at;
                        std::size_t width;
                        long long value;
                    } uses[] = {{5, 9, 1, skin}, {7, 9, 2, spell}};
                    for (const auto& u : uses) {
                        c.s.Send(OP_ITEM, AC_DO, Enc(id(u.type), 2));
                        std::vector<std::vector<long long>> fields;
                        std::vector<std::string> shownFields;
                        for (const std::string& d : ItemResults(c.Packets(kQuiet))) {
                            fields.push_back({Num(d, 0, 1), Num(d, 1, 3), Num(d, 3, 7), Num(d, u.at, u.at + u.width)});
                            shownFields.push_back(Ints(fields.back(), true));
                        }
                        const std::vector<std::vector<long long>> want{{u.type, id(u.type), 0, u.value}};
                        check(fields == want, "0.3: type " + std::to_string(u.type) + " gives ITEM RESULT with " +
                                                  std::to_string(u.value) + " (got " + List(shownFields) + ")");
                    }
                    c.s.Send(OP_ITEM, AC_DO, Enc(id(29), 2));
                    auto answers = c.Packets(kQuiet);
                    auto own = Data(answers, OP_PLAYER, AC_UPDATE);
                    check(FirstBytes(ItemResults(answers)) == std::vector<long long>{29} && own.size() == 1 &&
                              Num(own[0], 2, 3) == 2 && Num(own[0], 4, 5) == style,
                          "0.3: the hair tool gives ITEM RESULT 29 and the player's own PLAYER UPDATE with style " +
                              std::to_string(style) + " (" + Kinds(answers) + ")");
                    // a shaver (a hair tool of spec 0): bald, then a second use changes nothing and keeps it
                    c.s.Send(OP_ITEM, AC_DO, Enc(shaver, 2));
                    answers = c.Packets(kQuiet);
                    own = Data(answers, OP_PLAYER, AC_UPDATE);
                    c.s.Send(OP_ITEM, AC_DO, Enc(shaver, 2));
                    const auto again = Of(c.Packets(kQuiet), {OP_ITEM});
                    check(FirstBytes(ItemResults(answers)) == std::vector<long long>{29} && own.size() == 1 &&
                              Num(own[0], 4, 5) == 0 && again.empty(),
                          "0.3: a shaver makes the player bald (ITEM RESULT 29 and PLAYER UPDATE with style 0), and a "
                          "second use when bald gets no reply (" +
                              Kinds(answers) + ", again " + Shown(again) + ")");
                    const std::string certificate = Enc(id(28), 2) + BreakText();
                    c.s.Send(OP_ITEM, AC_PUBLIC, certificate);
                    std::vector<std::string> refused = ItemResults(c.Packets(kQuiet));
                    c.s.Send(OP_ITEM, AC_PUBLIC, certificate + "a;1");
                    for (std::string& d : ItemResults(c.Packets(kQuiet))) {
                        refused.push_back(std::move(d));
                    }
                    c.s.Send(OP_ITEM, AC_PUBLIC, certificate + std::string(kTypedTitle));
                    std::vector<std::vector<long long>> taken;
                    std::vector<std::string> shownTaken;
                    for (const std::string& d : ItemResults(c.Packets(kQuiet))) {
                        taken.push_back({Num(d, 0, 1), Num(d, 1, 3)});
                        shownTaken.push_back(Ints(taken.back(), true));
                    }
                    check(refused.empty() && taken == std::vector<std::vector<long long>>{{28, id(28)}},
                          "0.3: an empty title and one with a ';' are refused, then one with a quote and a backslash "
                          "takes the kept certificate (refused " +
                              Texts(refused) + ", taken " + List(shownTaken) + ")");
                    CheckStays(check, c);
                    c.s.Close();
                    const auto title = SavedTitle(game.db, c.name, kTypedTitle);
                    check(title == kTypedTitle,
                          "0.3: the title is saved as typed (" + (title ? Text(*title) : "None") + ")");
                });
            }
        },
        [&] { Remove(b.root); });
}

// BOSS SYN1 as the 0.3.29K client reads it (Packetproces.cpp OP_BOSS): the npc's index, its id, the damage, the
// health percent and the state (1: killed).
using Bar = std::vector<long long>;
Bar BarFields(std::string_view d)
{
    return {Num(d, 0, 2), Num(d, 2, 4), Num(d, 4, 7), Num(d, 7, 8), Num(d, 8, 9)};
}
std::vector<Bar> Bars(const std::vector<Packet>& packets)
{
    std::vector<Bar> out;
    for (const std::string& d : Data(packets, OP_BOSS, AC_SYN1)) {
        out.push_back(BarFields(d));
    }
    return out;
}
std::string Shown(const std::vector<Bar>& bars)
{
    std::vector<std::string> items;
    items.reserve(bars.size());
    for (const Bar& bar : bars) {
        items.push_back(Ints(bar, true));
    }
    return List(items);
}
// A hit as the npc reply has it, and the bars the swing got.
using Hit = std::pair<Bar, std::vector<Bar>>;
std::string Shown(const Hit& hit)
{
    return Tuple({Ints(hit.first, true), Shown(hit.second)});
}

// Swings at the snakes until `done` says so. The snakes wander, and the walk to one is most of the time (Towards: a
// wall only costs the try), so the deadline is kDeadline without an answered swing, not the whole fight. `swung` gets
// each swing's answers.
template <class Done, class Swung> void Hunt(Client& c, Done&& done, Swung&& swung)
{
    const std::set<long long> snakes{walk::kSnake};
    auto deadline = SteadyClock::now() + std::chrono::duration_cast<SteadyClock::duration>(walk::kDeadline);
    while (!done() && SteadyClock::now() < deadline) {
        const View view = c.Look();
        const auto near = walk::Beside(view, snakes);
        if (!near) {
            walk::Towards(c, view, snakes);
            continue;
        }
        const auto answers = c.Swing(near->first);
        if (Answered(answers)) {
            deadline = SteadyClock::now() + std::chrono::duration_cast<SteadyClock::duration>(walk::kDeadline);
        }
        swung(answers);
    }
}

void BossBar(const Options& o, Checks& check)
{
    const fs::path root = BossedRoot(o.root, walk::kSnake);
    OnCopy(root, [&] {
        Bare bare = BareServer(o, root, "boss", MixedClients());
        Section(check, *bare.started.server, bare.db, "", [&] {
            const int ws = bare.started.ws;
            // the watchers first, each reading from then on
            Client mateClient = walk::Join(ws, bare.db, "mate", PlaceAt(), kV03);
            Watcher mate(mateClient);
            Client oldClient = walk::Join(ws, bare.db, "olden", PlaceAt());
            Watcher oldie(oldClient);
            Client c = walk::Join(ws, bare.db, "boss", With(PlaceAt(), walk::Fighter()), kV03);
            c.s.answerPings = true;
            std::vector<Hit> hits;
            std::optional<Hit> kill;
            Hunt(
                c, [&] { return kill.has_value(); },
                [&](const std::vector<Packet>& answers) {
                    const std::vector<Bar> bars = Bars(answers);
                    for (const Packet& p : answers) {
                        const std::string_view d = p.data;
                        if (p.family == walk::OP_NPC && p.action == AC_RESULT) {
                            // the original's hit reply: the attacker, the direction, the index, the damage, the health
                            hits.push_back({{Num(d, 3, 5), walk::kSnake, Num(d, 5, 8), Num(d, 8, 10), 0}, bars});
                        } else if (p.family == walk::OP_NPC && (p.action == walk::AC_HIT || p.action == AC_CONFIRM)) {
                            // the kill: the index at 3, the damage after the drop's fields
                            kill = Hit{{Num(d, 3, 5), walk::kSnake, Num(d, 15, 18), 0, 1}, bars};
                        }
                    }
                });
            std::vector<std::string> shownHits;
            bool eachOne = true;
            for (const Hit& hit : hits) {
                shownHits.push_back(Shown(hit));
                eachOne = eachOne && hit.second == std::vector<Bar>{hit.first};
            }
            check(!hits.empty() && eachOne,
                  "0.3: each hit on the boss gives the attacker one BOSS SYN1 as the hit reply has it (" +
                      List(shownHits) + ")");
            check(kill && kill->second == std::vector<Bar>{kill->first},
                  "0.3: the kill gives BOSS SYN1 with state 1 and no health left (" + (kill ? Shown(*kill) : "None") +
                      ", after " + std::to_string(hits.size()) + " hit(s))");
            std::vector<Bar> sent;
            sent.reserve(hits.size());
            for (const Hit& hit : hits) {
                sent.push_back(hit.first);
            }
            if (kill) {
                sent.push_back(kill->first);
            }
            c.Packets(kQuiet); // the watchers' copies on their way
            const auto watched = mate.Stop();
            const auto seen = Bars(watched);
            check(seen == sent && !Lost(watched), "0.3: another 0.3 player on the map gets the same bars (" +
                                                      std::to_string(seen.size()) + " of " +
                                                      std::to_string(sent.size()) + ")");
            const auto olds = oldie.Stop();
            const auto old = Of(olds, {OP_BOSS});
            check(old.empty() && !olds.empty() && !Lost(olds),
                  "0.0.28: a player on the map, still connected, gets no BOSS packet (" + std::to_string(old.size()) +
                      " of " + std::to_string(olds.size()) + ")");
        });
    });
}

// CHARACTER NEW as the client sends it (gender 0, hair colour 0): the reply's code, or none when the server dropped
// the connection.
std::optional<long long> TryCreate(Session& s, std::string_view name, long long style, long long skin)
{
    try {
        s.Send(play::OP_CHARACTER, AC_REQUEST, "NEW");
        const long long createSession = Num(s.Expect(play::OP_CHARACTER, AC_RESULT), 0, 2);
        const std::string form = Enc(createSession, 2) + Enc(0, 2) + Enc(style, 2) + Enc(0, 2) + Enc(skin, 2) +
                                 BreakText() + std::string(name) + BreakText();
        RequestOptions options;
        options.reply = std::pair{play::OP_CHARACTER, AC_RESULT};
        return Num(s.Request(play::OP_CHARACTER, AC_NEW, form, options), 0, 2);
    } catch (const ConnectionError&) {
        return std::nullopt;
    } catch (const TimeoutError&) {
        return std::nullopt;
    }
}

Session LoggedIn(int ws, Version version, const std::string& account)
{
    Session s = Session::WebSocket("127.0.0.1", ws);
    s.Init(kHdid, version);
    if (play::LoginCode(s, account, "secret1", false, true) != LOGIN_OK) {
        throw FlowError("login " + account + " failed");
    }
    return s;
}

void NewAccount(int ws, Version version, const std::string& account)
{
    Session s = Session::WebSocket("127.0.0.1", ws);
    s.Init(kHdid, version);
    account::Create(s, account, "secret1");
    s.Close();
}

std::string VersionLine(Version version)
{
    return std::to_string(version[0]) + "." + std::to_string(version[1]) + "." + std::to_string(version[2]);
}

void CreateLimits(const Options& o, Checks& check)
{
    Bare bare = BareServer(
        o, o.root, "limits",
        Mixed({{"VERITY_V03_SKINS", "6"}, {"VERITY_V03_HAIR_STYLES", "30"}, {"VERITY_V03_NAME_MAX_LENGTH", "14"}}));
    Section(check, *bare.started.server, bare.db, "", [&] {
        const int ws = bare.started.ws;
        const std::map<Version, std::string> accounts{{kV03, "limitkay"}, {kVersion0028, "limitold"}};
        for (const auto& [version, account] : accounts) {
            NewAccount(ws, version, account);
        }
        // (the name, the style, the skin, the version, taken): [v03] skins = 6, hair_styles = 30, name_max_length = 14
        const struct {
            const char* name;
            long long style;
            long long skin;
            Version version;
            bool taken;
        } creates[] = {
            {"abcdefghijklmn", 30, 5, kV03, true},        {"baldplayer", 0, 0, kV03, true},
            {"skinsixplayer", 1, 6, kV03, false},         {"stylepastlimit", 31, 0, kV03, false},
            {"abcdefghijklmno", 1, 0, kV03, false},       {"oldcharacter", 20, 3, kVersion0028, true},
            {"oldskinfour", 1, 4, kVersion0028, false},   {"oldstyletoo", 21, 0, kVersion0028, false},
            {"oldthirteenab", 1, 0, kVersion0028, false}, {"oldbaldplayer", 0, 0, kVersion0028, false},
        };
        for (const auto& create : creates) {
            Session s = LoggedIn(ws, create.version, accounts.at(create.version));
            const std::optional<long long> code = TryCreate(s, create.name, create.style, create.skin);
            const std::optional<long long> want =
                create.taken ? std::optional<long long>(play::CHARACTER_REPLY_OK) : std::nullopt;
            check(code == want, VersionLine(create.version) + ": a create with skin " + std::to_string(create.skin) +
                                    ", style " + std::to_string(create.style) + " and " +
                                    std::to_string(std::string_view(create.name).size()) + " letters is " +
                                    (create.taken ? "taken" : "dropped") + " (reply " + Shown(code) + ")");
            s.Close();
        }
    });
}

// The map index of a barber (the retyped snake) close enough for BARBER OPEN, walking toward the snakes until one
// is: the map's npcs spawn over the first seconds. The refresh lists an npc up to 15 steps to the player's lower
// right, but BARBER OPEN measures from the barber to the player (Packets.cpp Server_InViewRange(barber, player)),
// where that npc is past the 12 steps of every other way and the original answers nothing: 12 steps is close enough
// from either side.
std::optional<long long> FindBarber(Client& c)
{
    const auto deadline = SteadyClock::now() + std::chrono::duration_cast<SteadyClock::duration>(walk::kDeadline);
    while (SteadyClock::now() < deadline) {
        const View view = c.Look();
        for (const auto& [index, npc] : view.npcs) {
            if (npc.id == walk::kSnake && std::llabs(npc.x - view.x) + std::llabs(npc.y - view.y) <= 12) {
                return index;
            }
        }
        walk::Towards(c, view, std::set<long long>{walk::kSnake});
    }
    return std::nullopt;
}

// BARBER OPEN's data from a barber in reach, or none when none comes into reach. The snake walks between the
// refresh and the request, and a barber that has walked out of reach gets no answer from the original: a timeout
// looks again and asks once more, and says so.
std::optional<std::string> OpenBarber(Client& c, const std::string& label)
{
    for (int attempt = 1; attempt <= 2; ++attempt) {
        const auto shop = FindBarber(c);
        if (!shop) {
            return std::nullopt;
        }
        c.s.Send(OP_BARBER, AC_OPEN, Enc(*shop, 2));
        try {
            return c.s.Expect(OP_BARBER, AC_OPEN);
        } catch (const TimeoutError&) {
            if (attempt == 2) {
                throw;
            }
            Checks::Line("NOTE " + label + ": no BARBER OPEN from barber " + std::to_string(*shop) +
                         " (it may have walked out of reach): looking again and asking once more");
        }
    }
    return std::nullopt;
}

void Barber(const Options& o, Checks& check)
{
    const fs::path root = BarberRoot(o.root, walk::kSnake);
    const Columns columns = With(PlaceAt(), {{"level", Value(3LL)}, {"invblob", Value(std::string("1:5000:EOF"))}});
    Finally(
        [&] {
            const struct {
                const char* label;
                Version version;
                long long perLevel;
            } cuts[] = {{"cut", kV03, 20}, {"oldcut", kVersion0028, 200}};
            for (const auto& cut : cuts) {
                const std::string label = cut.label;
                Game game = Play(o, root, label, MixedClients(), columns, cut.version);
                Client& c = *game.client;
                Section(check, game, label + ": the barber answers", [&] {
                    const auto opened = OpenBarber(c, label);
                    if (!opened) {
                        check(false, label + ": a barber (snake) in reach");
                        return;
                    }
                    if (cut.version == kV03) {
                        const std::vector<long long> fields =
                            opened->size() == 10
                                ? std::vector<long long>{Num(*opened, 4, 6), Num(*opened, 6, 8), Num(*opened, 8, 10)}
                                : std::vector<long long>{};
                        check(fields == std::vector<long long>{20, 0, 20},
                              "0.3: BARBER OPEN carries 20 styles, base 0 and 20 a level (" + SpacedHex(*opened) + ")");
                    } else {
                        check(opened->size() == 4,
                              "0.0.28: BARBER OPEN is the session alone (" + SpacedHex(*opened) + ")");
                    }
                    c.s.Send(OP_BARBER, AC_BUY, Enc(7, 1) + Enc(2, 1) + std::string(Slice(*opened, 0, 4)));
                    const long long left = Num(c.s.Expect(OP_BARBER, AC_UPDATE), 0, 4);
                    check(left == 5000 - 3 * cut.perLevel, label + ": a level-3 haircut costs 3 x " +
                                                               std::to_string(cut.perLevel) + " (" +
                                                               std::to_string(5000 - left) + " paid)");
                });
            }
        },
        [&] { Remove(root); });
}

// The names of a character list (CHARACTER REPLY OK): each slot's name before its break.
std::vector<std::string> Listed(const std::string& data)
{
    std::vector<std::string> names;
    for (const std::string& part : Split(data)) {
        const bool letters = std::all_of(part.begin(), part.end(),
                                         [](char ch) { return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z'); });
        if (!part.empty() && letters) {
            names.push_back(part);
        }
    }
    return names;
}

bool Has(const std::vector<std::string>& names, const std::string& name)
{
    return std::find(names.begin(), names.end(), name) != names.end();
}

void Names(const Options& o, Checks& check)
{
    Bare bare = BareServer(o, o.root, "names", MixedClients());
    Section(check, *bare.started.server, bare.db, "", [&] {
        const int ws = bare.started.ws;
        std::map<std::string, std::pair<long long, std::vector<std::string>>> made;
        const std::vector<std::tuple<Version, std::string, std::vector<std::string>>> typed{
            {kV03, "namekay", {"JoHnsmith", "johnsmith", "JOhnny", "AbCdEf"}}, {kVersion0028, "nameold", {"MaRy"}}};
        for (const auto& [version, account, names] : typed) {
            NewAccount(ws, version, account);
            for (const std::string& name : names) {
                // one create a connection: after a refused one the original takes no other on it (pending_char_name)
                Session s = LoggedIn(ws, version, account);
                s.Send(play::OP_CHARACTER, AC_REQUEST, "NEW");
                const long long createSession = Num(s.Expect(play::OP_CHARACTER, AC_RESULT), 0, 2);
                std::string form = Enc(createSession, 2);
                form.append(Enc(0, 2)).append(Enc(1, 2)).append(Enc(0, 2)).append(Enc(0, 2)).append(BreakText());
                form.append(name).append(BreakText());
                RequestOptions options;
                options.reply = std::pair{play::OP_CHARACTER, AC_RESULT};
                const std::string reply = s.Request(play::OP_CHARACTER, AC_NEW, form, options);
                made[name] = {Num(reply, 0, 2), Listed(reply)};
                s.Close();
            }
        }
        const auto shown = [&](const std::string& name) {
            const auto& [code, names] = made.at(name);
            return Tuple({std::to_string(code), Texts(names)});
        };
        check(made["JoHnsmith"].first == play::CHARACTER_REPLY_OK && Has(made["JoHnsmith"].second, "JoHnsmith"),
              "0.3: JoHnsmith is saved and listed as typed (" + shown("JoHnsmith") + ")");
        check(made["johnsmith"].first == CHARACTER_EXISTS,
              "0.3: johnsmith is then taken, the name in any case (" + shown("johnsmith") + ")");
        check(made["AbCdEf"].first == play::CHARACTER_REPLY_OK && Has(made["AbCdEf"].second, "johnny") &&
                  Has(made["AbCdEf"].second, "abcdef"),
              "0.3: JOhnny and AbCdEf, which K's box would not give, are saved in lower case (" + shown("AbCdEf") +
                  ")");
        check(made["MaRy"].first == play::CHARACTER_REPLY_OK && Has(made["MaRy"].second, "mary") &&
                  !Has(made["MaRy"].second, "MaRy"),
              "0.0.28: MaRy is saved as mary, as by the original (" + shown("MaRy") + ")");
    });
    // the whisper: a 0.0.28 player types the name in lower case
    Game game =
        Play(o, o.root, "kay", MixedClients(), With(PlaceAt(), {{"name", Value(std::string("WalKerkay"))}}), kV03);
    Client& kay = *game.client;
    Section(check, game, "", [&] {
        kay.s.answerPings = true;
        Client oldie = walk::Join(game.started.ws, game.db, "olden", PlaceAt());
        oldie.s.answerPings = true;
        oldie.s.Send(OP_CHAT, AC_PRIVATE, "walkerkay" + BreakText() + "hello");
        const auto heard = Data(kay.Packets(kQuiet), OP_CHAT, AC_PRIVATE);
        kay.s.Send(OP_CHAT, AC_PRIVATE, "walkerolden" + BreakText() + "hi");
        const auto answered = Data(oldie.Packets(kQuiet), OP_CHAT, AC_PRIVATE);
        check(heard == std::vector<std::string>{"walkerolden" + BreakText() + "hello"} &&
                  answered == std::vector<std::string>{"WalKerkay" + BreakText() + "hi"},
              "0.0.28: a whisper to walkerkay reaches WalKerkay, whose answer comes under that name (heard " +
                  Texts(heard) + ", answered " + Texts(answered) + ")");
    });
}

// (style, skin) of `name`'s avatar in a packet that carries avatars (Player_SerializeAvatar, Refresh_BuildReply): the
// name, a break, then the style 16 and the skin 18 bytes on.
std::optional<std::pair<long long, long long>> AvatarLooks(std::string_view data, const std::string& name)
{
    const std::size_t at = data.find(name + BreakText());
    if (at == std::string_view::npos) {
        return std::nullopt;
    }
    const std::size_t fields = at + name.size();
    return std::pair{Num(data, fields + 16, fields + 17), Num(data, fields + 18, fields + 19)};
}

using Looks = std::vector<std::optional<std::pair<long long, long long>>>;
std::string Shown(const Looks& looks)
{
    std::vector<std::string> items;
    for (const auto& l : looks) {
        items.push_back(Shown(l));
    }
    return List(items);
}

std::vector<long long> Styles(const std::vector<Packet>& packets)
{
    std::vector<long long> out;
    for (const std::string& d : Data(packets, OP_PLAYER, AC_UPDATE)) {
        out.push_back(Num(d, 4, 5));
    }
    return out;
}

void LooksSection(const Options& o, Checks& check)
{
    const fs::path root = BarberRoot(o.root, walk::kSnake);
    OnCopy(root, [&] {
        Game game = Play(o, root, "olden", Mixed({{"VERITY_V03_HAIR_STYLES", "30"}}), PlaceAt());
        Client& oldie = *game.client;
        Section(check, game, "", [&] {
            oldie.s.answerPings = true;
            Client mateClient = walk::Join(game.started.ws, game.db, "mate", PlaceAt(), kV03);
            Watcher mate(mateClient);
            Client kay = walk::Join(game.started.ws, game.db, "kay",
                                    With(PlaceAt(), {{"hairmodal", Value(25LL)},
                                                     {"skincolor", Value(5LL)},
                                                     {"level", Value(1LL)},
                                                     {"invblob", Value(std::string("1:5000:EOF"))}}),
                                    kV03);
            kay.s.answerPings = true;
            Looks seen;
            for (const std::string& d : Data(oldie.Packets(kQuiet), OP_PLAYERS, AC_UPDATE)) {
                if (Contains(d, kay.name + BreakText())) { // not the mate's
                    seen.push_back(AvatarLooks(d, kay.name));
                }
            }
            check(seen == Looks{std::pair{5LL, 0LL}},
                  "0.0.28: a 0.3 player with style 25 and skin 5 arrives with style 5 and skin 0 (" + Shown(seen) +
                      ")");
            oldie.s.Send(walk::OP_REFRESH, AC_REQUEST, BreakText());
            const auto refreshed = AvatarLooks(oldie.s.Expect(walk::OP_REFRESH, AC_RESULT), kay.name);
            check(refreshed == std::pair{5LL, 0LL},
                  "0.0.28: its refresh shows them with style 5 and skin 0 (" + Shown(refreshed) + ")");
            Watcher watcher(oldie); // it reads from here on, while the 0.3 player finds a barber
            const auto opened = OpenBarber(kay, "looks");
            if (!opened) {
                throw FlowError("no barber (snake) came into reach");
            }
            kay.s.Send(OP_BARBER, AC_BUY, Enc(23, 1) + Enc(0, 1) + std::string(Slice(*opened, 0, 4)));
            kay.s.Expect(OP_BARBER, AC_UPDATE);
            kay.Packets(kQuiet);
            const auto cut = Styles(watcher.Stop());
            check(cut == std::vector<long long>{3},
                  "0.0.28: the haircut to style 23 shows as style 3 (" + Ints(cut) + ")");
            const auto watched = mate.Stop();
            Looks mates;
            for (const std::string& d : Data(watched, OP_PLAYERS, AC_UPDATE)) {
                mates.push_back(AvatarLooks(d, kay.name));
            }
            const auto mateCut = Styles(watched);
            check(mates == Looks{std::pair{25LL, 5LL}} && mateCut == std::vector<long long>{23},
                  "0.3: another 0.3 player sees style 25, skin 5 and the haircut to 23 (" + Shown(mates) + ", " +
                      Ints(mateCut) + ")");
            kay.s.Close();
            Session s = Session::WebSocket("127.0.0.1", game.started.ws);
            s.Init();
            RequestOptions options;
            options.againOn.push_back(Enc(account::LOGIN_LOGGED_IN, 2)); // until the 0.3 connection is gone
            const std::string list = s.Request(OP_LOGIN, AC_REQUEST, Fields({"walkkay", "secret1"}), options);
            const std::size_t row = list.find(kay.name + BreakText());
            const std::string_view fields =
                row == std::string::npos ? std::string_view() : Slice(list, row + kay.name.size() + 1, list.size());
            const std::optional<std::pair<long long, long long>> shown =
                fields.size() > 8 ? std::optional(std::pair{Num(fields, 6, 7), Num(fields, 8, 9)}) : std::nullopt;
            check(shown == std::pair{3LL, 0LL},
                  "0.0.28: the same account's list shows the character with style 3 and skin 0 (" + Shown(shown) + ")");
            s.Close();
        });
    });
}

void Captcha(const Options& o, Checks& check)
{
    const fs::path root = BossedRoot(o.root, walk::kSnake);
    OnCopy(root, [&] {
        Game game =
            Play(o, root, "quiz", Mixed({{"VERITY_V03_CAPTCHA_KILLS", "1"}, {"VERITY_V03_CAPTCHA_REWARD_EXP", "77"}}),
                 With(PlaceAt(), walk::Fighter()), kV03);
        Client& c = *game.client;
        Section(check, game, "captcha: the connection answers", [&] {
            c.s.answerPings = true;
            std::vector<std::pair<long long, Replies>>
                kills; // the experience after the kill, the captcha packets with it
            Hunt(
                c, [&] { return kills.size() >= 2; },
                [&](const std::vector<Packet>& answers) {
                    for (const Packet& p : answers) {
                        if (p.family == walk::OP_NPC && (p.action == walk::AC_HIT || p.action == AC_CONFIRM)) {
                            Replies captchas;
                            for (const Packet& q : answers) {
                                if (q.family == OP_CAPTCHA) {
                                    captchas.emplace_back(q.action, q.data);
                                }
                            }
                            kills.emplace_back(Num(p.data, 18, 22), captchas);
                        }
                    }
                });
            if (kills.size() < 2) {
                std::vector<std::string> items;
                items.reserve(kills.size());
                for (const auto& [experience, captchas] : kills) {
                    items.push_back(Tuple({std::to_string(experience), Shown(captchas)}));
                }
                check(false, "two kills before 90.0 s pass without an answered swing (" + List(items) + ")");
                return;
            }
            const auto& [firstExp, first] = kills[0];
            const auto& [secondExp, second] = kills[1];
            std::vector<std::string> opened;
            for (const auto& [action, data] : first) {
                if (action == AC_OPEN) {
                    opened.push_back(data);
                }
            }
            const std::string letters = opened.empty() ? "" : std::string(Slice(opened[0], 6, 11));
            const bool upper =
                std::any_of(letters.begin(), letters.end(), [](char ch) { return ch >= 'A' && ch <= 'Z'; }) &&
                std::none_of(letters.begin(), letters.end(), [](char ch) { return ch >= 'a' && ch <= 'z'; });
            check(opened.size() == 1 && Num(opened[0], 2, 6) == 77 && letters.size() == 5 && upper,
                  "0.3: the first kill opens a captcha with reward 77 and five letters (" + Shown(first) + ")");
            check(secondExp == firstExp && second.empty(),
                  "0.3: the next kill, the captcha open, gives no experience (" + std::to_string(firstExp) + " -> " +
                      std::to_string(secondExp) + ", " + Shown(second) + ")");
            c.s.Send(OP_CAPTCHA, AC_REQUEST, Enc(1, 2));
            const std::string renewed = c.s.Expect(OP_CAPTCHA, AC_UPDATE);
            std::string wrong(Slice(renewed, 2, 7));
            if (!wrong.empty()) {
                wrong[0] = static_cast<char>('A' + (static_cast<unsigned char>(wrong[0]) - 'A' + 1) % 26);
            }
            c.s.Send(OP_CAPTCHA, AC_RESULT, Enc(2, 2) + wrong);
            const std::string again = c.s.Expect(OP_CAPTCHA, AC_UPDATE);
            check(wrong.size() == 5 && again.size() == 7,
                  "0.3: a new picture's request and a wrong answer each get CAPTCHA UPDATE (" + Text(renewed) + ", " +
                      Text(again) + ")");
            std::string right(Slice(again, 2, 7));
            std::transform(right.begin(), right.end(), right.begin(),
                           [](char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch; });
            c.s.Send(OP_CAPTCHA, AC_RESULT, Enc(2, 2) + right);
            const long long closed = Num(c.s.Expect(OP_CAPTCHA, AC_CLOSE), 0, 4);
            check(closed == secondExp + 77, "0.3: the right letters close the captcha with the experience plus 77 (" +
                                                std::to_string(secondExp) + " -> " + std::to_string(closed) + ")");
        });
    });
}

// Each npc's drops as (item, rate out of 64000), read as the server reads pub/dtd001.edf (Npcvalues.cpp): "EDF", then
// per npc its id (2) and count (2), each drop the item (2), the amounts (3 + 3) and the rate (2).
std::map<long long, std::vector<std::pair<long long, long long>>> EdfDrops(const fs::path& pub)
{
    const std::string file = tools::ReadFile(pub / "dtd001.edf");
    std::string_view data = Slice(file, 3, file.size());
    std::map<long long, std::vector<std::pair<long long, long long>>> drops;
    while (data.size() > 3) {
        const long long npc = Num(data, 0, 2);
        const long long count = Num(data, 2, 4);
        data = Slice(data, 4, data.size());
        for (long long i = 0; i < count; ++i) {
            drops[npc].emplace_back(Num(data, 0, 2), Num(data, 8, 10));
            data = Slice(data, 10, data.size());
        }
    }
    return drops;
}

// An item the first quest file that gives one gives (GiveItem), and the names of every quest that gives it.
std::pair<long long, std::set<std::string>> QuestGifts(const fs::path& quests)
{
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(quests)) {
        if (entry.path().extension() == ".txt") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    std::vector<std::string> texts;
    texts.reserve(files.size());
    for (const fs::path& f : files) {
        texts.push_back(tools::ReadFile(f));
    }
    static const std::regex gives(R"(GiveItem\(\s*(\d+))");
    std::optional<long long> item;
    for (const std::string& text : texts) {
        std::smatch m;
        if (std::regex_search(text, m, gives)) {
            item = std::stoll(m[1].str());
            break;
        }
    }
    if (!item) {
        throw FlowError("no quest file in " + Utf8(quests) + " gives an item");
    }
    const std::regex givesIt("GiveItem\\(\\s*" + std::to_string(*item) + "\\s*[,)]");
    static const std::regex named(R"re(questname\s*"([^"]*)")re");
    std::set<std::string> givers;
    for (const std::string& text : texts) {
        std::smatch m;
        if (std::regex_search(text, givesIt)) {
            if (!std::regex_search(text, m, named)) {
                throw FlowError("a quest file that gives item " + std::to_string(*item) + " has no questname");
            }
            givers.insert(m[1].str());
        }
    }
    return {*item, givers};
}

// Each shop as (name, [(item, buy price)], [crafted item]), read as the server reads pub/dts001.esf (Shopvalues.cpp
// LoadShops): "ESF", then per shop its id (2), the name by a 1-byte length, the levels and class (3), the trade count
// (2) and craft count (1), each trade 9 bytes (item 2, buy 3, sell 3, most 1), each craft 14 (item 2, then four
// ingredients of 2 + 1).
struct Shop {
    std::string name;
    std::vector<std::pair<long long, long long>> trades;
    std::vector<long long> crafts;
};
std::vector<Shop> EsfShops(const fs::path& pub)
{
    const std::string file = tools::ReadFile(pub / "dts001.esf");
    std::string_view data = Slice(file, 3, file.size());
    std::vector<Shop> shops;
    while (data.size() > 9) {
        const std::size_t length = At(Num(data, 2, 3));
        Shop shop;
        shop.name = std::string(Slice(data, 3, 3 + length));
        const std::size_t trades = At(Num(data, length + 6, length + 8));
        const std::size_t crafts = At(Num(data, length + 8, length + 9));
        data = Slice(data, length + 9, data.size());
        for (std::size_t i = 0; i < trades; ++i) {
            shop.trades.emplace_back(Num(data, 9 * i, 9 * i + 2), Num(data, 9 * i + 2, 9 * i + 5));
        }
        data = Slice(data, 9 * trades, data.size());
        for (std::size_t i = 0; i < crafts; ++i) {
            shop.crafts.push_back(Num(data, 14 * i, 14 * i + 2));
        }
        data = Slice(data, 14 * crafts, data.size());
        shops.push_back(std::move(shop));
    }
    return shops;
}

long long ShownRate(long long rate)
{
    return std::min(64008LL, (rate * 10000 + 32000) / 64000);
}

// A list of names, each by a 1-byte length after the count; the names and what follows them.
std::pair<std::vector<std::string>, std::string_view> NameList(std::string_view data)
{
    const long long count = Num(data, 0, 1);
    data = Slice(data, 1, data.size());
    std::vector<std::string> out;
    for (long long i = 0; i < count; ++i) {
        const std::size_t length = At(Num(data, 0, 1));
        out.emplace_back(Slice(data, 1, 1 + length));
        data = Slice(data, 1 + length, data.size());
    }
    return {out, data};
}

// An ADMIN CONFIRM: its kind, its drops (id, the shown rate), and what follows them.
struct Lookup {
    long long kind = 0;
    std::vector<std::pair<long long, long long>> drops;
    std::string rest;
};
Lookup AskLookup(Client& c, long long kind, long long id)
{
    c.s.Send(OP_ADMIN, AC_GET, Enc(kind, 1) + Enc(id, 2));
    const std::string reply = c.s.Expect(OP_ADMIN, AC_CONFIRM);
    Lookup lookup;
    lookup.kind = Num(reply, 0, 1);
    const std::size_t count = At(Num(reply, 1, 2));
    for (std::size_t i = 0; i < count; ++i) {
        lookup.drops.emplace_back(Num(reply, 2 + 4 * i, 4 + 4 * i), Num(reply, 4 + 4 * i, 6 + 4 * i));
    }
    lookup.rest = std::string(Slice(reply, 2 + 4 * count, reply.size()));
    return lookup;
}

std::string Shown(const std::vector<std::pair<long long, long long>>& pairs)
{
    std::vector<std::string> items;
    items.reserve(pairs.size());
    for (const auto& [a, b] : pairs) {
        items.push_back(Ints({a, b}, true));
    }
    return List(items);
}

std::vector<std::string> Sorted(const std::set<std::string>& names)
{
    return {names.begin(), names.end()};
}

void AdminLookup(const Options& o, Checks& check)
{
    const auto drops = EdfDrops(o.root / "pub");
    std::optional<long long> found;
    for (const auto& [npc, list] : drops) {
        if (!list.empty()) {
            found = list.front().first;
            break;
        }
    }
    if (!found) {
        throw FlowError("the drop file has no drop");
    }
    const long long item = *found;
    std::vector<std::pair<long long, long long>> wantItem;
    for (const auto& [npc, list] : drops) {
        for (const auto& [got, rate] : list) {
            if (got == item) {
                wantItem.emplace_back(npc, ShownRate(rate));
            }
        }
    }
    std::vector<std::pair<long long, long long>> wantNpc;
    if (const auto snake = drops.find(walk::kSnake); snake != drops.end()) {
        for (const auto& [got, rate] : snake->second) {
            wantNpc.emplace_back(got, ShownRate(rate));
        }
    }
    Game game = Play(o, o.root, "look", MixedClients(), PlaceAt(), kV03);
    Client& c = *game.client;
    Section(check, game, "lookups: the connection answers", [&] {
        c.s.answerPings = true;
        c.Look();
        Lookup reply = AskLookup(c, 1, item);
        auto [crafts, afterCrafts] = NameList(reply.rest);
        auto [sellers, afterSellers] = NameList(afterCrafts);
        auto [quests, rest] = NameList(afterSellers);
        check(reply.kind == 1 && reply.drops == wantItem && rest.size() == 4 && Num(rest, 0, 2) == 0,
              "0.3: #item " + std::to_string(item) + " gets ADMIN CONFIRM with its drops " + Shown(reply.drops) +
                  " (the drop file: " + Shown(wantItem) + "), crafts " + Texts(crafts) + ", sellers " + Texts(sellers) +
                  ", quests " + Texts(quests) + ", 0 gather spots and " + std::to_string(Num(rest, 2, 4)) +
                  " chests, to the last byte (" + std::to_string(rest.size()) + " left for the counts)");
        const auto [gift, givers] = QuestGifts(o.root / "quests");
        reply = AskLookup(c, 1, gift);
        std::string_view after = reply.rest;
        for (int i = 0; i < 2; ++i) {
            after = NameList(after).second;
        }
        const auto [giving, left] = NameList(after);
        check(std::set<std::string>(giving.begin(), giving.end()) == givers && left.size() == 4,
              "0.3: #item " + std::to_string(gift) + " lists the quests that give it " + Texts(giving) +
                  " (the quest files: " + Texts(Sorted(givers)) + ")");
        const std::vector<Shop> shops = EsfShops(o.root / "pub");
        std::optional<long long> sold;
        std::optional<long long> crafted;
        for (const Shop& shop : shops) {
            for (const auto& [id, buy] : shop.trades) {
                if (!sold && buy > 0) {
                    sold = id;
                }
            }
            if (!crafted && !shop.crafts.empty()) {
                crafted = shop.crafts.front();
            }
        }
        if (!sold) {
            throw FlowError("no shop in the shop file sells an item");
        }
        std::set<std::string> sellersOf;
        std::set<std::string> craftersOf;
        for (const Shop& shop : shops) {
            if (std::any_of(shop.trades.begin(), shop.trades.end(),
                            [&](const auto& t) { return t.first == *sold && t.second > 0; })) {
                sellersOf.insert(shop.name);
            }
            if (crafted && std::find(shop.crafts.begin(), shop.crafts.end(), *crafted) != shop.crafts.end()) {
                craftersOf.insert(shop.name);
            }
        }
        const struct {
            const char* label;
            std::optional<long long> item;
            std::size_t index;
            std::set<std::string> want;
        } byShop[] = {{"sells", sold, 1, sellersOf}, {"crafts", crafted, 0, craftersOf}};
        for (const auto& s : byShop) {
            const std::string label = s.label;
            if (!s.item) {
                check(false, "the shop file has an item a shop " + label);
                continue;
            }
            reply = AskLookup(c, 1, *s.item);
            std::string_view tail = reply.rest;
            std::vector<std::vector<std::string>> lists;
            for (int i = 0; i < 3; ++i) {
                auto [names, next] = NameList(tail);
                lists.push_back(std::move(names));
                tail = next;
            }
            const std::vector<std::string>& got = lists[s.index];
            check(std::set<std::string>(got.begin(), got.end()) == s.want && got.size() == s.want.size() &&
                      tail.size() == 4,
                  "0.3: #item " + std::to_string(*s.item) + " lists the shops that " +
                      label.substr(0, label.size() - 1) + " it " + Texts(got) +
                      " (the shop file: " + Texts(Sorted(s.want)) + ")");
        }
        reply = AskLookup(c, 2, walk::kSnake);
        const long long maps = reply.rest.size() == 4 ? Num(reply.rest, 0, 2) : 0;
        const long long spots = reply.rest.size() == 4 ? Num(reply.rest, 2, 4) : 0;
        check(reply.kind == 2 && reply.drops == wantNpc && reply.rest.size() == 4 && maps >= 1 && spots >= maps,
              "0.3: #npc " + std::to_string(walk::kSnake) + " gets ADMIN CONFIRM with its drops " + Shown(reply.drops) +
                  " (the drop file: " + Shown(wantNpc) + "), " + std::to_string(maps) + " spawn map(s) and " +
                  std::to_string(spots) + " spot(s)");
    });
}

Replies ChatReplies(const std::vector<Packet>& packets)
{
    Replies out;
    for (const Packet& p : packets) {
        if (p.family == OP_CHAT) {
            out.emplace_back(p.action, p.data);
        }
    }
    return out;
}

std::vector<int> Actions(const Replies& replies)
{
    std::vector<int> out;
    for (const auto& [action, data] : replies) {
        out.push_back(action);
    }
    return out;
}

bool StartsWith(std::string_view text, std::string_view start)
{
    return text.substr(0, start.size()) == start;
}

void AdminReplies(const Options& o, Checks& check)
{
    const Columns gm = With(PlaceAt(), {{"level", Value(0LL)}, {"privilege", Value(3LL)}});
    Game game = Play(o, o.root, "gm", MixedClients(), gm, kV03);
    Client& fresh = *game.client;
    Section(check, game, "admin replies: the connection answers", [&] {
        fresh.s.answerPings = true;
        Client oldClient = walk::Join(game.started.ws, game.db, "oldgm", gm);
        Watcher old(oldClient);
        fresh.Look();
        std::map<std::string, std::pair<Replies, Replies>> got;
        for (const auto& [label, other] : {std::pair{"0.3", "walkeroldgm"}, std::pair{"0.0.28", "walkergm"}}) {
            Client* c = &fresh;
            if (std::string_view(label) == "0.0.28") {
                old.Stop(); // its client is read here from now on
                c = &oldClient;
            }
            c->s.Send(OP_CHAT, AC_PUBLIC, "$j " + std::string(other));
            const Replies jail = ChatReplies(c->Packets(kQuiet));
            c->s.Send(OP_CHAT, AC_PUBLIC, "$g");
            const Replies toggle = ChatReplies(c->Packets(kQuiet));
            got[label] = {jail, toggle};
        }
        const auto shown = [&](const std::string& label) {
            return Tuple({Shown(got[label].first), Shown(got[label].second)});
        };
        const std::string denied = "Action denied: walkeroldgm is not level 5, and is protected against admin actions.";
        const auto& [jail, toggle] = got["0.3"];
        const auto& [oldJail, oldToggle] = got["0.0.28"];
        check(jail == Replies{{AC_ERROR, denied}} && toggle.size() == 1 && toggle[0].first == AC_UPDATE &&
                  StartsWith(toggle[0].second, "World communication changed to: "),
              "0.3: a game master's refused $j gets CHAT ERROR and $g CHAT UPDATE, the original's texts (" +
                  shown("0.3") + ")");
        check(Actions(oldJail) == std::vector<int>{AC_SYSTEM} &&
                  StartsWith(oldJail[0].second, "Action denied: walkergm ") &&
                  Actions(oldToggle) == std::vector<int>{AC_SYSTEM},
              "0.0.28: the same commands get CHAT SYSTEM, as from the original (" + shown("0.0.28") + ")");
    });
}

void QuestLevel(const Options& o, Checks& check)
{
    const fs::path root = QuestRoot(o.root);
    const Columns columns = With(PlaceAt(), {{"level", Value(0LL)},
                                             {"experience", Value(0LL)},
                                             {"invblob", Value(std::string("1:10:EOF"))},
                                             {"questcache", Value(std::string("1:0:7:0:0:0:0:0:EOF"))}});
    Finally(
        [&] {
            for (const auto& [label, version] : {std::pair{"quest", kV03}, std::pair{"oldq", kVersion0028}}) {
                Game game = Play(o, root, label, MixedClients(), columns, version);
                Client& c = *game.client;
                Section(check, game, std::string(label) + ": the connection answers", [&] {
                    c.s.answerPings = true;
                    c.Look();
                    c.s.Send(OP_ITEM, AC_JUNK, Enc(1, 2) + Enc(1, 3));
                    const auto bars = Data(c.Packets(kQuiet), OP_GAMEBAR, AC_RESULT);
                    const std::string bar = bars.empty() ? "" : bars[0];
                    const std::optional<long long> level =
                        bar.size() > 6 ? std::optional<long long>(Num(bar, 6, 7)) : std::nullopt;
                    const bool leveled = level && *level != 0;
                    if (version == kV03) {
                        const std::vector<long long> maxima =
                            bar.size() == 17
                                ? std::vector<long long>{Num(bar, 11, 13), Num(bar, 13, 15), Num(bar, 15, 17)}
                                : std::vector<long long>{};
                        check(bars.size() == 1 && leveled && maxima.size() == 3 &&
                                  std::all_of(maxima.begin(), maxima.end(), [](long long m) { return m > 0; }),
                              "0.3: the quest's level-up GAMEBAR RESULT carries level " + Shown(level) +
                                  " and max HP, TP and SP " + Ints(maxima) + " (" + SpacedHex(bar) + ")");
                    } else {
                        check(bars.size() == 1 && leveled && bar.size() == 11,
                              "0.0.28: the quest's level-up GAMEBAR RESULT is the original's 11 bytes, level " +
                                  Shown(level) + " (" + SpacedHex(bar) + ")");
                    }
                });
            }
        },
        [&] { Remove(root); });
}

// A spell cast at npc `index` as the client sends it (PacketOperator::SendSpellChant, SendSpellCastOnNpc): MAGIC
// REQUEST with the spell and the time, then, after the cast time (2 for both spells: 0.6 s), MAGIC TARGET with the
// kind (2, an npc), the action tick, the spell, the index and the time.
std::vector<Packet> CastAt(Client& c, long long spell, long long index)
{
    c.s.Send(OP_MAGIC, AC_REQUEST, Enc(spell, 2) + c.Tick());
    Sleep(Seconds(0.1)); // past the cast time, which the server counts from the request's time
    const std::string tick = c.Tick();
    c.s.Send(OP_MAGIC, AC_TARGET, Enc(2, 1) + tick + Enc(spell, 2) + Enc(index, 2) + tick);
    return c.Packets(walk::kAnswer);
}

void DiscoverSpell(const Options& o, Checks& check)
{
    const fs::path root = DiscoverRoot(o.root);
    OnCopy(root, [&] {
        const Columns columns = With(
            PlaceAt(),
            {{"mp_max", Value(40LL)},
             {"mp_now", Value(40LL)},
             {"skillblob", Value(std::to_string(ATTACK_SPELL) + ":0:" + std::to_string(DISCOVER_SPELL) + ":0:EOF")}});
        Game game = Play(o, root, "spell", MixedClients(), columns, kV03);
        Client& c = *game.client;
        Section(check, game, "spell: the connection stays", [&] {
            c.s.answerPings = true;
            std::optional<std::pair<std::vector<Packet>, std::string>> found;
            const auto deadline =
                SteadyClock::now() + std::chrono::duration_cast<SteadyClock::duration>(walk::kDeadline);
            while (!found && SteadyClock::now() < deadline) {
                const View view = c.Look();
                std::optional<std::pair<long long, long long>> nearest; // (distance, index)
                for (const auto& [index, npc] : view.npcs) {
                    const std::pair<long long, long long> snake{std::llabs(npc.x - view.x) + std::llabs(npc.y - view.y),
                                                                index};
                    if (npc.id == walk::kSnake && (!nearest || snake < *nearest)) {
                        nearest = snake;
                    }
                }
                if (!nearest || nearest->first > 10) { // room for a snake to wander and stay in view
                    walk::Towards(c, view, std::set<long long>{walk::kSnake});
                    continue;
                }
                const long long index = nearest->second;
                auto discovered = CastAt(c, DISCOVER_SPELL, index);
                for (const Packet& p : CastAt(c, ATTACK_SPELL, index)) {
                    if (p.family == OP_M_NPC &&
                        (p.action == AC_RESULT || p.action == walk::AC_HIT || p.action == AC_CONFIRM) &&
                        Num(p.data, 0, 2) == ATTACK_SPELL && Num(p.data, 5, 7) == index) {
                        // else the snake wandered out of view (a refresh) or died to another cast: try again
                        found = std::pair{std::move(discovered), p.data};
                        break;
                    }
                }
            }
            check(found.has_value(), "0.3: Small Fire (type 1) cast at a snake in view gets the original's hit reply");
            if (found) {
                const auto replies = Of(found->first, {OP_M_NPC, OP_MAGIC, walk::OP_REFRESH});
                check(replies.empty(),
                      "0.3: the discover spell (type 3) cast at the same snake just before gets no reply "
                      "and hurts nothing (" +
                          Kinds(replies) + "; Small Fire's reply then " + SpacedHex(found->second) + ")");
            }
            CheckStays(check, c);
        });
    });
}

std::vector<std::string> Named(const std::vector<std::string>& names, const std::vector<std::string>& data)
{
    std::vector<std::string> out;
    for (const std::string& name : names) {
        if (std::any_of(data.begin(), data.end(),
                        [&](const std::string& d) { return Contains(d, name + BreakText()); })) {
            out.push_back(name);
        }
    }
    return out;
}

void ViewRange(const Options& o, Checks& check)
{
    const fs::path root = BossedRoot(o.root, walk::kSnake); // only for its MaxClones: three players from 127.0.0.1
    OnCopy(root, [&] {
        Game game = Play(o, root, "kay", MixedClients(), PlaceAt(), kV03);
        Client& kay = *game.client;
        Section(check, game, "view range: the connections stay", [&] {
            kay.s.answerPings = true;
            Client far = walk::Join(game.started.ws, game.db, "far", PlaceAt(21));
            far.s.answerPings = true;
            Client beyond = walk::Join(game.started.ws, game.db, "beyond", PlaceAt(22));
            beyond.s.answerPings = true;
            const std::vector<std::string> both{far.name, beyond.name};
            const auto came = Named(both, Data(kay.Packets(kQuiet), OP_PLAYERS, AC_UPDATE));
            check(came == std::vector<std::string>{far.name},
                  "0.3: a player entering 12 tiles away arrives, and one 13 away does not (" + Texts(came) + ")");
            kay.s.Send(walk::OP_REFRESH, AC_REQUEST, BreakText());
            const auto listedNow = Named(both, {kay.s.Expect(walk::OP_REFRESH, AC_RESULT)});
            check(listedNow == std::vector<std::string>{far.name},
                  "0.3: the refresh lists the player 12 tiles away, not the one 13 away (" + Texts(listedNow) + ")");
        });
    });
}

void SwitchesOff(const Options& o, Checks& check)
{
    // item_lookup = off: #item is taken with no reply
    {
        Game game = Play(o, o.root, "nolook", Mixed({{"VERITY_V03_ITEM_LOOKUP", "off"}}), PlaceAt(), kV03);
        Client& c = *game.client;
        Section(check, game, "item_lookup = off: the connection stays", [&] {
            c.s.answerPings = true;
            c.Look();
            c.s.Send(OP_ADMIN, AC_GET, Enc(1, 1) + Enc(1, 2));
            const auto answers = Of(c.Packets(kQuiet), {OP_ADMIN});
            const View after = c.Look();
            check(answers.empty(), "item_lookup = off: a 0.3 player's #item gets no reply, and the refresh still "
                                   "answers (" +
                                       Kinds(answers) + "; the player at " + std::to_string(after.x) + "," +
                                       std::to_string(after.y) + ")");
        });
    }
    // hotswap = off: the original's refusal of an equip over a worn weapon
    {
        const auto [worn, held] = FreeWeapons(o.root / "pub");
        Game game = Play(o, o.root, "noswap", Mixed({{"VERITY_V03_HOTSWAP", "off"}}),
                         With(PlaceAt(), {{"eq_weapon", Value(worn)}, {"invblob", Value(Invblob({{held, 1}}))}}), kV03);
        Client& c = *game.client;
        Section(check, game, "hotswap = off: the connection stays", [&] {
            c.s.answerPings = true;
            c.Look();
            const auto answers = Equip(c, held);
            c.s.Send(OP_PAPERDOLL, AC_REQUEST, Enc(c.s.playerId, 2));
            const std::string doll = c.s.Expect(OP_PAPERDOLL, AC_RESULT);
            check(answers.empty() && Contains(doll, Enc(worn, 2)),
                  "hotswap = off: a 0.3 player's equip over a worn weapon gets no reply and " + std::to_string(worn) +
                      " stays on (" + Kinds(answers) + ")");
        });
    }
    // boss_bars = off: hits on a boss give no BOSS packet
    const fs::path root = BossedRoot(o.root, walk::kSnake);
    OnCopy(root, [&] {
        Game game =
            Play(o, root, "nobar", Mixed({{"VERITY_V03_BOSS_BARS", "off"}}), With(PlaceAt(), walk::Fighter()), kV03);
        Client& c = *game.client;
        Section(check, game, "boss_bars = off: the connection stays", [&] {
            c.s.answerPings = true;
            int hits = 0;
            std::size_t bars = 0;
            Hunt(
                c, [&] { return hits >= 2; },
                [&](const std::vector<Packet>& answers) {
                    bars += Of(answers, {OP_BOSS}).size();
                    if (Answered(answers)) {
                        ++hits;
                    }
                });
            bars += Of(c.Packets(kQuiet), {OP_BOSS}).size();
            check(hits == 2 && bars == 0, "boss_bars = off: a 0.3 player's hits on a boss give no BOSS packet (" +
                                              std::to_string(hits) + " hit(s), " + std::to_string(bars) +
                                              " BOSS packet(s))");
        });
    });
}

} // namespace

int V03Flow(const std::vector<std::string>& args)
{
    const Arguments a(args, {"--exe", "--dbtool", "--root"}, {});
    if (a.help) {
        Checks::Line("usage: verity-flow v03 --exe EXE --dbtool DBTOOL --root ROOT");
        return 0;
    }
    const Options o{a.RequiredPath("--exe"), a.RequiredPath("--dbtool"), a.RequiredPath("--root")};
    Checks check;
    InGamePairs(o, check);
    PaperdollSwap(o, check);
    ItemTypes(o, check);
    BossBar(o, check);
    CreateLimits(o, check);
    Barber(o, check);
    Names(o, check);
    LooksSection(o, check);
    Captcha(o, check);
    AdminLookup(o, check);
    AdminReplies(o, check);
    QuestLevel(o, check);
    DiscoverSpell(o, check);
    ViewRange(o, check);
    SwitchesOff(o, check);
    const std::size_t failed = check.failures().size();
    Checks::Line("v03 flow: " + (failed == 0 ? std::string("OK") : std::to_string(failed) + " check(s) failed"));
    return failed == 0 ? 0 : 1;
}

} // namespace verity::flows::v03
