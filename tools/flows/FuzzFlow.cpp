#include "FuzzFlow.h"

#include "AccountFlow.h"
#include "EoClient.h"
#include "Flow.h"
#include "Play.h"
#include "SeededRandom.h"
#include "Server.h"
#include "V03Flow.h"
#include "Walk.h"

#include "verity/tools/EoNumber.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>

namespace verity::flows::fuzz {

namespace fs = std::filesystem;
using SteadyClock = std::chrono::steady_clock;

namespace {

inline constexpr int OP_CHAT = 18;
inline constexpr int AC_PLAY = 15;
constexpr std::array kFamilies = {1,  2,  3,  4,  5,  6,  7,  8,  9,  11, 12, 13, 14, 16,      17,        18, 19,
                                  21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34,      35,        36, 37,
                                  38, 39, 40, 41, 42, 43, 45, 46, 47, 48, 49, 50, 51, OP_BOSS, OP_CAPTCHA};
constexpr std::array kActions = {1,  2,  3,  4,  5,  6,  7,  8,  9,       10,        11,      12,
                                 13, 14, 15, 16, 17, 18, 20, 21, 22,      23,        24,      25,
                                 26, 27, 28, 29, 30, 31, 33, 34, AC_SWAP, AC_CONFIG, AC_ERROR};
// --short: the families the 0.3 work reads or answers (ACCOUNT, CHARACTER, LOGIN, MAGIC, ITEM, CHAT, PAPERDOLL,
// BARBER, GAMEBAR, ADMIN, BOSS, CAPTCHA)
constexpr std::array kShortFamilies = {2, 3, 4, 12, 14, 18, 30, 38, 42, 48, OP_BOSS, OP_CAPTCHA};
// Every payload of the 0.3 pairs and parsers, and this many of the random ones for each family and action: a run of a
// few minutes (a dropped connection costs a new login), stopped as a failure after kShortMinutes.
inline constexpr long long kShortPerAction = 2;
inline constexpr double kShortMinutes = 20;
inline constexpr Version kV03 = {0, 3, 29};
// The 0.3 item types and spec values the fuzzing characters hold (A-V03-ITEMS): a transformation, a skill book, a
// title certificate, a hair tool and a shaver
const std::vector<std::pair<long long, long long>>& V03ItemTypes()
{
    static const std::vector<std::pair<long long, long long>> types = {{5, 2}, {7, 1}, {28, 0}, {29, 5}, {29, 0}};
    return types;
}
inline constexpr Seconds kSlow{5.0}; // a packet (with the new login and enter before it, if any) that takes longer
const std::vector<std::string>& Accounts()
{
    static const std::vector<std::string> accounts = {"fuzzaa", "fuzzbb", "fuzzcc", "fuzzdd",
                                                      "fuzzee", "fuzzff", "fuzzgg", "fuzzhh"};
    return accounts;
}
inline constexpr std::string_view kPassword = "fuzzpass1";
inline constexpr std::string_view kCommandLetters = "abcdfghijklmpqrstuvwxyz";
const std::string& BreakText()
{
    static const std::string text(1, static_cast<char>(kBreak));
    return text;
}

std::string Enc(long long value, int width)
{
    return tools::EncodeEoNumber(static_cast<std::uint64_t>(value), width);
}

long long Num(std::string_view data, std::size_t from, std::size_t to)
{
    from = std::min(from, data.size());
    to = std::min(std::max(to, from), data.size());
    return static_cast<long long>(tools::DecodeEoNumber(data.substr(from, to - from)));
}

std::string Fixed(double value, int decimals)
{
    char text[64];
    std::snprintf(text, sizeof text, "%.*f", decimals, value);
    return text;
}

double Since(SteadyClock::time_point start)
{
    return std::chrono::duration<double>(SteadyClock::now() - start).count();
}

// The draws this fuzzer's payloads were first made with, over SeededRandom: a whole number in [low, high], one in
// [low, high), and a sample of distinct items.
class Draws {
public:
    explicit Draws(std::uint64_t seed) : random_(seed) {}

    long long Int(long long low, long long high) { return random_.Between(low, high + 1); }
    long long Below(long long n) { return random_.Below(n); }
    std::string Bytes(long long n, int low, int high)
    {
        std::string out;
        for (long long i = 0; i < n; ++i) {
            out += static_cast<char>(Int(low, high));
        }
        return out;
    }
    // `k` of `population`, each at most once, in the order drawn: from a shrinking pool when the population is
    // small, else by drawing again an index already taken.
    template <class T> std::vector<T> Sample(const std::vector<T>& population, std::size_t k)
    {
        const std::size_t n = population.size();
        std::size_t setsize = 21;
        if (k > 5) {
            setsize += static_cast<std::size_t>(
                std::pow(4.0, std::ceil(std::log(static_cast<double>(k * 3)) / std::log(4.0))));
        }
        std::vector<T> out;
        if (n <= setsize) {
            std::vector<T> pool = population;
            for (std::size_t i = 0; i < k; ++i) {
                const auto j = static_cast<std::size_t>(Below(static_cast<long long>(n - i)));
                out.push_back(pool[j]);
                pool[j] = pool[n - i - 1];
            }
        } else {
            std::set<std::size_t> taken;
            for (std::size_t i = 0; i < k; ++i) {
                auto j = static_cast<std::size_t>(Below(static_cast<long long>(n)));
                while (taken.count(j) != 0) {
                    j = static_cast<std::size_t>(Below(static_cast<long long>(n)));
                }
                taken.insert(j);
                out.push_back(population[j]);
            }
        }
        return out;
    }

private:
    SeededRandom random_;
};

struct Options {
    fs::path exe;
    fs::path dbtool;
    fs::path root;
    fs::path out;
    long long seed = 1;
    long long rounds = 1;
    bool admin = false;
    std::string families;
    double minutes = 25;
    std::string version = "0.0.28";
    long long perAction = 0;
};

struct Packet3 {
    int family = 0;
    int action = 0;
    std::string data;
};

// Lengths at every boundary a handler checks, the break byte, large numbers, NULs, and random bytes. Never empty:
// Player_HandlePacket closes the connection on a packet without data, before any handler.
std::vector<std::string> Payloads(Draws& rng)
{
    std::vector<std::string> out;
    for (const long long n : {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 16, 20, 32}) {
        out.push_back(rng.Bytes(n, 1, 254));
    }
    out.insert(out.end(), {std::string("\xff"), std::string(5, '\xff'), std::string(8, '\xfe'), std::string(8, '\x01'),
                           std::string("\xfe\xfe\xff\xfe\xfe\xff"), std::string(1, '\0'),
                           std::string("a\0b\xff"
                                       "c",
                                       5)});
    out.push_back(rng.Bytes(120, 0, 255));
    std::string joined;
    for (int i = 0; i < 5; ++i) {
        const long long length = rng.Int(0, 6);
        joined += (i == 0 ? "" : BreakText()) + rng.Bytes(length, 1, 254);
    }
    out.push_back(joined);
    return out;
}

// EO numbers of `width` bytes at the edges: 0, 1, the largest, and bytes the decoder does not expect.
std::vector<std::string> EdgeNumbers(int width)
{
    const long long top = static_cast<long long>(tools::EoNumberMax(width));
    return {Enc(0, width), Enc(1, width), Enc(top, width), std::string(static_cast<std::size_t>(width), '\xff'),
            std::string(static_cast<std::size_t>(width), '\0')};
}

// The 0.3 parsers' payloads: each fields' edges, then junk after them.
std::vector<Packet3> V03Payloads(Draws& rng, const v03::Retyped& items)
{
    std::vector<std::string> junk{"", BreakText()};
    const long long length = rng.Int(1, 40);
    junk.push_back(rng.Bytes(length, 0, 255));
    std::vector<Packet3> out;
    for (const auto& [type, id] : items.byType) {
        for (const std::string& tail : junk) {
            out.push_back({OP_ITEM, walk::AC_DO, Enc(id, 2) + tail});
        }
    }
    const std::string certificate = Enc(items.byType.at(28), 2);
    std::vector<std::string> titles{"",
                                    ";",
                                    "'",
                                    "\\",
                                    std::string(20, 'a'),
                                    std::string(21, 'a'),
                                    std::string(300, 'x'),
                                    std::string(1, '\0'),
                                    std::string{'a', '\xff', 'b'}};
    const long long titleLength = rng.Int(1, 60);
    titles.push_back(rng.Bytes(titleLength, 1, 255));
    for (const std::string& title : titles) {
        std::string titled = certificate;
        titled.append(BreakText()).append(title);
        out.push_back({OP_ITEM, AC_PUBLIC, titled});
        out.push_back({OP_ITEM, AC_PUBLIC, certificate + title});
    }
    for (int kind = 0; kind < 5; ++kind) {
        for (const std::string& number : EdgeNumbers(2)) {
            for (const std::string& tail : junk) {
                std::string data = Enc(kind, 1);
                data.append(number).append(tail);
                out.push_back({OP_ADMIN, AC_GET, data});
            }
        }
    }
    for (const std::string& number : EdgeNumbers(2)) {
        const std::vector<std::string> answers{
            "", "abcde", "ABCDE", std::string(6, 'a'), std::string(5, '\xff'), rng.Bytes(9, 0, 255)};
        for (const std::string& letters : answers) {
            out.push_back({OP_CAPTCHA, AC_RESULT, number + letters});
        }
        out.push_back({OP_CAPTCHA, AC_REQUEST, number});
    }
    return out;
}

// The 0.3 pairs before the game (kV03Requests of LOGIN and ACCOUNT): the random payloads, and fields of names, mails
// and codes at their edges.
std::vector<Packet3> PregamePayloads(Draws& rng)
{
    const std::vector<std::string> fields{Fields({"fuzzaa", "m@x.y"}), Fields({"", ""}),
                                          Fields({std::string(200, 'a'), std::string(200, 'b')}),
                                          Fields({"fuzzaa", "code1", "newpass1"}), std::string(3, '\xff')};
    std::vector<Packet3> out;
    for (const V03Request& r : kV03Requests) {
        if (r.family != OP_LOGIN && r.family != OP_ACCOUNT) {
            continue;
        }
        std::vector<std::string> all = Payloads(rng);
        all.insert(all.end(), fields.begin(), fields.end());
        for (const std::string& data : all) {
            out.push_back({r.family, r.action, data});
        }
    }
    return out;
}

// The '#' player commands and every '$' admin command letter, bare, with a name (own, another, unknown) and with
// numbers or junk after it.
std::vector<std::string> CommandPayloads(Draws& rng, const std::vector<std::string>& names)
{
    std::vector<std::string> out{"#", "#kills", "#kill", "$", "$$"};
    std::vector<std::string> all = names;
    all.insert(all.end(), {"nobody", ""});
    for (const char letter : kCommandLetters) {
        const std::string base = std::string("$") + letter;
        out.push_back(base);
        out.push_back(base + " ");
        for (const std::string& name : all) {
            std::string named = base;
            named.append(" ").append(name);
            out.push_back(named);
            std::string line = named;
            line.append(" ").append(std::to_string(rng.Int(0, 70000)));
            out.push_back(line);
            const long long amount = rng.Int(1, 300);
            const long long x = rng.Int(0, 99);
            const long long y = rng.Int(0, 99);
            line = named;
            line.append(" ").append(std::to_string(amount)).append(" ").append(std::to_string(x));
            line.append(" ").append(std::to_string(y));
            out.push_back(line);
            const long long length = rng.Int(1, 12);
            line = named;
            line.append(" ").append(rng.Bytes(length, 1, 254));
            out.push_back(line);
        }
    }
    return out;
}

std::string Shown(std::string_view what, const std::exception& e)
{
    return std::string(what) + "('" + e.what() + "')";
}

// Text as a JSON string, as json.dumps writes it (ASCII only; each byte past 127 read as Latin-1).
std::string JsonText(std::string_view text)
{
    std::string out = "\"";
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        switch (ch) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        default:
            if (c < 0x20 || c >= 0x7F) {
                char escaped[8];
                std::snprintf(escaped, sizeof escaped, "\\u%04x", c);
                out += escaped;
            } else {
                out += ch;
            }
        }
    }
    return out + "\"";
}

std::string JsonCode(const std::optional<int>& code)
{
    return code ? std::to_string(*code) : "null";
}

std::string Shown(const std::optional<int>& code)
{
    return code ? std::to_string(*code) : "None";
}

// The character of an account that has none (made_characters lost it).
class NoCharacter : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// One server under test and the accounts that play on it.
class Game {
    const Options& o_;
    fs::path root_;
    std::vector<Version> versions_;
    std::unique_ptr<Server> server_;
    int ws_ = 0;
    std::vector<std::string> stoppedLog_;

public:
    Game(const Options& options, fs::path root, Draws& draws, std::vector<Version> versions,
         std::optional<v03::Retyped> retyped)
        : o_(options), root_(std::move(root)), versions_(std::move(versions)), rng(draws), items(std::move(retyped)),
          db(root_ / "data" / "fuzz.sqlite")
    {
    }

    void Start()
    {
        std::map<std::string, std::string> env{{"VERITY_NETWORK_TRUSTED_PROXIES", "127.0.0.1"}};
        if (std::find(versions_.begin(), versions_.end(), kV03) != versions_.end()) {
            env["VERITY_GAME_CLIENTS"] = "0.0.28, 0.3.29";
        }
        account::Started started = account::Start(o_.exe, root_, "fuzz.sqlite", "legacy", env);
        server_ = std::move(started.server);
        ws_ = started.ws;
    }

    bool Running() { return server_ && !server_->Exited(); }
    std::optional<int> ExitCode() { return server_ ? server_->Exited() : std::nullopt; }

    int Stop()
    {
        if (!server_) {
            return 0;
        }
        const int code = server_->Stop();
        stoppedLog_ = server_->log();
        server_.reset();
        return code;
    }

    // The server's last log lines (once it has ended, or after Stop), for a crash's record.
    std::string LastLines()
    {
        if (server_) {
            server_->Finish(Seconds(10));
            stoppedLog_ = server_->log();
        }
        std::string text;
        for (std::size_t i = stoppedLog_.size() > 60 ? stoppedLog_.size() - 60 : 0; i < stoppedLog_.size(); ++i) {
            text += (text.empty() ? "" : "\n") + stoppedLog_[i];
        }
        return text.size() > 3000 ? text.substr(text.size() - 3000) : text;
    }

    // Forgets a server that has ended, for Start to start a new one.
    void Forget() { server_.reset(); }

    std::string Address()
    {
        const long long a = rng.Int(0, 255);
        const long long b = rng.Int(0, 255);
        const long long c = rng.Int(1, 254);
        return "10." + std::to_string(a) + "." + std::to_string(b) + "." + std::to_string(c);
    }

    std::string Hdid() { return std::to_string(rng.Int(1000000000LL, 4000000000LL)); }

    Session Connect(Version as = kVersion0028)
    {
        Session s = Session::WebSocket("127.0.0.1", ws_, "/", {{"X-Forwarded-For", Address()}});
        s.Init(Hdid(), as);
        // answered as a client does: a connection the fuzzing keeps for a while is never removed for missed pings (3
        // rounds of 20 s, Packets.cpp Connection_Ping), which would look like a packet's doing
        s.answerPings = true;
        return s;
    }

    // A new connection's init is answered within 10 s: the server is not hung.
    bool Answers()
    {
        try {
            Session s = Session::WebSocket("127.0.0.1", ws_, "/", {{"X-Forwarded-For", Address()}});
            s.Hello(Hdid(), kVersion0028);
            s.Close();
            return true;
        } catch (const ConnectionError&) {
            return false;
        } catch (const TimeoutError&) {
            return false;
        }
    }

    void MakeAccounts()
    {
        for (const std::string& name : Accounts()) {
            Session s = Connect();
            const Json result = account::Create(s, name, kPassword);
            s.Close();
            const Json* create = result.find("create");
            const Json* code = create != nullptr ? create->find("code") : nullptr;
            if (code == nullptr || code->numberText != "3") {
                throw FlowError("account " + name + ": " + ResultText(result));
            }
        }
    }

    std::map<std::string, long long> Characters()
    {
        std::map<std::string, long long> out;
        for (const Row& row : Query(db, "SELECT c.ident, a.account FROM endl_characters c JOIN endl_accounts a "
                                        "ON a.ident = c.ident_account")) {
            out[tools::Lower(row.cells.at(1).bytes)] = row.cells.at(0).integer;
        }
        return out;
    }

    // One character per account, made through the protocol; --admin then raises them all (read at login).
    void MakeCharacters()
    {
        for (const std::string& name : Accounts()) {
            Session s = Connect();
            if (play::LoginCode(s, name, kPassword) != LOGIN_OK) {
                throw FlowError("login " + name + " refused");
            }
            account::Settle();
            s.Send(play::OP_CHARACTER, AC_REQUEST, "NEW");
            const long long session = Num(s.Expect(play::OP_CHARACTER, AC_RESULT), 0, 2);
            Sleep(Seconds(4)); // the create cooldown the login set
            std::string fields = Enc(session, 2);
            fields.append(Enc(0, 2)).append(Enc(1, 2)).append(Enc(0, 2)).append(Enc(0, 2)).append(BreakText());
            fields.append("x").append(name.substr(4)).append("char").append(BreakText());
            s.Send(play::OP_CHARACTER, AC_NEW, fields);
            s.Expect(play::OP_CHARACTER, AC_RESULT);
            s.Close();
        }
        Sleep(Seconds(0.5));
        const auto made = Characters();
        std::set<std::string> names;
        for (const auto& [name, ident] : made) {
            names.insert(name);
        }
        if (names != std::set<std::string>(Accounts().begin(), Accounts().end())) {
            throw FlowError("characters not made: " + std::to_string(made.size()) + " of " +
                            std::to_string(Accounts().size()));
        }
        walk::Columns columns;
        if (o_.admin) {
            columns.push_back({"privilege", Value(4LL)});
            columns.push_back({"level", Value(10LL)}); // level 5+: not protected
        }
        if (items) {
            // two of every 0.3 item type, for ITEM DO and ITEM PUBLIC to reach their parsers
            std::string held;
            for (const long long id : items->ids) {
                held += std::to_string(id) + ":2:";
            }
            columns.push_back({"invblob", Value(held + "EOF")});
        }
        if (!columns.empty()) {
            for (const auto& [name, ident] : made) {
                walk::Place(db, ident, columns);
            }
        }
    }

    // A connection whose character is in the game, on the next account in turn, from the next version in turn.
    Session Enter()
    {
        const std::string& name = Accounts()[static_cast<std::size_t>(next) % Accounts().size()];
        version = versions_[static_cast<std::size_t>(next) % versions_.size()];
        ++next;
        Session s = Connect(version);
        if (play::LoginCode(s, name, kPassword) != LOGIN_OK) {
            throw ConnectionError("login " + name + " refused");
        }
        const auto characters = Characters();
        const auto found = characters.find(name);
        if (found == characters.end()) {
            throw NoCharacter(name);
        }
        const long long ident = found->second;
        account::Settle();
        s.Send(play::OP_PLAY, AC_REQUEST, Enc(ident, 4));
        const long long session = Num(s.Expect(play::OP_PLAY, AC_RESULT), 2, 4);
        account::Settle();
        s.Send(play::OP_PLAY, AC_PLAY, Enc(session, 3) + Enc(ident, 4));
        s.Expect(play::OP_PLAY, AC_RESULT);
        return s;
    }

    bool HasV03() const { return items.has_value(); }

    Draws& rng;
    std::optional<v03::Retyped> items;
    fs::path db;
    long long next = 0;
    Version version = kVersion0028;    // the last entered connection's
    std::vector<std::string> silenced; // AliveAfter
};

// An entry that failed, as it is printed.
template <class Enter> std::optional<std::string> TryEnter(Enter&& enter)
{
    try {
        enter();
        return std::nullopt;
    } catch (const ConnectionError& e) {
        return Shown("ConnectionError", e);
    } catch (const TimeoutError& e) {
        return Shown("TimeoutError", e);
    } catch (const NoCharacter& e) {
        return Shown("KeyError", e);
    }
}

// Reads replies for a moment; false when the server closed the connection.
bool Drain(Session& s, Seconds seconds)
{
    const auto end = SteadyClock::now() + std::chrono::duration_cast<SteadyClock::duration>(seconds);
    try {
        while (SteadyClock::now() < end) {
            s.Recv(std::max(Seconds(0.01), std::chrono::duration_cast<Seconds>(end - SteadyClock::now())));
        }
    } catch (const TimeoutError&) {
        return true;
    } catch (const ConnectionError&) {
        return false;
    }
    return true;
}

bool Answered(Session& s, int family, int action, std::string_view data)
{
    try {
        s.Send(family, action, data);
        s.Expect(family, family == walk::OP_REFRESH ? AC_RESULT : action, Seconds(5));
        return true;
    } catch (const ConnectionError&) {
        return false;
    } catch (const TimeoutError&) {
        return false;
    }
}

// The connection's character is still in the game: its refresh (what F12 sends) is answered.
bool Refreshed(Session& s)
{
    return Answered(s, walk::OP_REFRESH, AC_REQUEST, BreakText());
}

// A 0.3 connection before the game still answers: its recover button (LOGIN GET) opens the form (A-V03-PAIRS),
// whatever the connection's state before the game.
bool RecoveryAnswered(Session& s)
{
    return Answered(s, OP_LOGIN, AC_GET, Enc(1, 1));
}

std::string Sent(const Packet3& p)
{
    return std::to_string(p.family) + "/" + std::to_string(p.action) + ":" + Hex(p.data);
}

// After a packet the server did not drop the connection for: it still answers (a refresh in the game, the recover
// button before it). A connection that stays open but no longer answers (its packets would go nowhere) is closed and
// noted in game.silenced, so the fuzzing goes on from a new one. One the server closed meanwhile is a drop, not noted.
bool AliveAfter(Game& game, Session& s, const Packet3& p, bool inGame)
{
    if (inGame ? Refreshed(s) : RecoveryAnswered(s)) {
        return true;
    }
    if (Drain(s, Seconds(0.2))) { // still open
        game.silenced.push_back(Sent(p));
    }
    s.Close();
    return false;
}

// Sends each packet on `s` (none: the connection is gone), reading replies between them, and checking the connection
// still answers (AliveAfter); `s` is none afterwards when it was dropped. The packets sent are added to `recent`.
void SendAll(Game& game, std::optional<Session>& s, const std::vector<Packet3>& packets,
             std::vector<std::string>& recent, bool inGame = true)
{
    for (const Packet3& p : packets) {
        if (!s || !game.Running()) {
            break;
        }
        recent.push_back(Sent(p));
        try {
            s->Send(p.family, p.action, p.data);
        } catch (const ConnectionError&) {
            s.reset();
            return;
        }
        if (!Drain(*s, Seconds(0.03)) || !AliveAfter(game, *s, p, inGame)) {
            s.reset();
            return;
        }
    }
}

// A family as the records give it: a number, or a name (in quotes in JSON).
struct Family {
    std::string text;
    bool named = false;
};

// 1 when the server crashed or hung on the packets just sent (recorded, the server restarted), else 0.
int Record(Game& game, std::ofstream& log, const Family& family, int action, const std::vector<std::string>& recent)
{
    if (game.Running() && game.Answers()) {
        return 0;
    }
    const std::string kind = game.Running() ? "HANG" : "CRASH";
    if (kind == "HANG") {
        game.Stop();
    }
    const std::optional<int> code = game.ExitCode();
    std::string packets;
    for (std::size_t i = recent.size() > 6 ? recent.size() - 6 : 0; i < recent.size(); ++i) {
        packets += (packets.empty() ? "" : ", ") + JsonText(recent[i]);
    }
    log << "{\"kind\": " << JsonText(kind) << ", \"family\": " << (family.named ? JsonText(family.text) : family.text)
        << ", \"action\": " << action << ", \"exit\": " << JsonCode(code) << ", \"packets\": [" << packets
        << "], \"report_tail\": " << JsonText(game.LastLines()) << "}\n";
    log.flush();
    Checks::Line(kind + " family " + family.text + " action " + std::to_string(action) + " exit " + Shown(code));
    game.Forget();
    game.Start();
    return 1;
}

// A 0.3 connection in the game: the next accounts in turn until one is a 0.3 one that enters (an account whose last
// connection the server has not yet removed is refused, and the next one is tried).
Session EnterV03(Game& game)
{
    for (std::size_t i = 0; i < 4 * Accounts().size(); ++i) {
        std::optional<Session> s;
        if (const auto failed = TryEnter([&] { s = game.Enter(); })) {
            Checks::Line("enter failed (" + *failed + "); next account");
            continue;
        }
        if (!s.has_value()) {
            continue;
        }
        if (game.version == kV03) {
            return std::move(*s);
        }
        s->Close();
    }
    throw FlowError("no 0.3 connection entered the game");
}

// The 0.3 pairs before the game, on 0.3 connections that have had only their init and that have logged in.
int Pregame(Game& game, std::ofstream& log)
{
    int found = 0;
    for (const bool loggedIn : {false, true}) {
        std::vector<std::string> recent;
        std::vector<Packet3> batch = PregamePayloads(game.rng);
        while (!batch.empty() && game.Running()) {
            std::optional<Session> s = game.Connect(kV03);
            if (loggedIn) {
                const std::string& name = Accounts()[static_cast<std::size_t>(game.rng.Below(8))];
                if (play::LoginCode(*s, name, kPassword, false, true) != LOGIN_OK) {
                    throw FlowError("login " + name + " refused");
                }
                account::Settle();
            }
            const std::size_t done = recent.size();
            SendAll(game, s, batch, recent, false);
            batch.erase(batch.begin(), batch.begin() + static_cast<std::ptrdiff_t>(recent.size() - done));
            if (s) {
                s->Close();
            }
        }
        found += Record(game, log, {loggedIn ? "pregame-login" : "pregame", true}, 0, recent);
    }
    return found;
}

std::vector<int> FamiliesOf(const Options& o)
{
    if (o.families.empty()) {
        return {kFamilies.begin(), kFamilies.end()};
    }
    std::vector<int> out;
    std::size_t at = 0;
    for (;;) {
        const std::size_t end = o.families.find(',', at);
        out.push_back(std::stoi(o.families.substr(at, end - at)));
        if (end == std::string::npos) {
            return out;
        }
        at = end + 1;
    }
}

// The crashes and hangs found.
int Fuzz(const Options& o, Game& game, const std::vector<int>& families)
{
    game.MakeAccounts();
    game.MakeCharacters();
    int crashes = 0;
    long long sent = 0;
    int failedEnters = 0;
    std::optional<Session> s;
    const auto started = SteadyClock::now();
    const double budget = o.minutes * 60;
    // NOLINTNEXTLINE(bugprone-signed-bitwise): MSVC's std::ios::openmode is a plain int; the flags are positive
    std::ofstream log(o.out / "crashes.jsonl", std::ios::binary | std::ios::app);
    if (game.HasV03()) {
        crashes += Pregame(game, log);
        Checks::Line("0.3 pairs before the game done: " + std::to_string(crashes) + " crash(es) or hang(s)");
        std::vector<std::string> recent;
        std::vector<Packet3> pending = V03Payloads(game.rng, *game.items);
        while (!pending.empty() && game.Running()) {
            s = EnterV03(game);
            const std::size_t done = recent.size();
            SendAll(game, s, pending, recent);
            pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(recent.size() - done));
            if (s) {
                s->Close();
                s.reset();
            }
        }
        crashes += Record(game, log, {"v03-parsers", true}, 0, recent);
        Checks::Line("0.3 parsers done: " + std::to_string(crashes) + " crash(es) or hang(s)");
    }
    std::vector<std::string> names;
    names.reserve(Accounts().size());
    for (const std::string& name : Accounts()) {
        names.push_back("x" + name.substr(4) + "char");
    }
    for (long long round = 0; round < o.rounds; ++round) {
        for (const int family : families) {
            if (Since(started) > budget) {
                Checks::Line("time budget reached before family " + std::to_string(family));
                return crashes + 1;
            }
            for (const int action : kActions) {
                if (Since(started) > budget) {
                    Checks::Line("time budget reached in family " + std::to_string(family) + ", before action " +
                                 std::to_string(action));
                    return crashes + 1;
                }
                std::vector<std::string> recent;
                std::vector<std::string> batch = Payloads(game.rng);
                if (o.perAction > 0) {
                    batch = game.rng.Sample(batch, std::min(static_cast<std::size_t>(o.perAction), batch.size()));
                }
                if (o.admin && family == OP_CHAT &&
                    (action == AC_SET || action == walk::AC_DO || action == AC_PUBLIC)) {
                    batch = CommandPayloads(game.rng, names); // the actions Packets.cpp reads commands from
                }
                for (const std::string& data : batch) {
                    const auto step = SteadyClock::now();
                    if (!s) {
                        const auto failed = TryEnter([&] { s = game.Enter(); });
                        if (failed) {
                            if (!game.Running()) {
                                break;
                            }
                            if (++failedEnters >= 10) {
                                throw FlowError("10 failed enters in a row; last: " + *failed);
                            }
                            Checks::Line("enter failed (" + *failed + "); next account");
                            continue;
                        }
                        failedEnters = 0;
                    }
                    const Packet3 p{family, action, data};
                    recent.push_back(Sent(p));
                    try {
                        s->Send(family, action, data);
                        ++sent;
                    } catch (const ConnectionError&) {
                        s.reset();
                    }
                    if (s && !Drain(*s, Seconds(0.03))) {
                        s.reset();
                    }
                    if (s && !AliveAfter(game, *s, p, true)) {
                        s.reset();
                    }
                    const double took = Since(step);
                    if (took > kSlow.count()) { // a slow answer is reported (an enter included)
                        Checks::Line("slow: " + Sent(p) + " took " + Fixed(took, 1) + " s");
                    }
                    if (!game.Running()) {
                        break;
                    }
                }
                if (!game.Running()) {
                    ++crashes;
                    const std::optional<int> code = game.ExitCode();
                    std::string packets;
                    for (std::size_t i = recent.size() > 6 ? recent.size() - 6 : 0; i < recent.size(); ++i) {
                        packets += (packets.empty() ? "" : ", ") + JsonText(recent[i]);
                    }
                    log << "{\"round\": " << round << ", \"family\": " << family << ", \"action\": " << action
                        << ", \"exit\": " << JsonCode(code) << ", \"packets\": [" << packets
                        << "], \"report_tail\": " << JsonText(game.LastLines()) << "}\n";
                    log.flush();
                    Checks::Line("CRASH family " + std::to_string(family) + " action " + std::to_string(action) +
                                 " exit " + Shown(code));
                    game.Forget();
                    s.reset();
                    game.Start();
                }
            }
            if (game.Running() && !game.Answers()) {
                crashes += Record(game, log, {std::to_string(family), false}, -1, {});
                s.reset();
            }
            Checks::Line("family " + std::to_string(family) + " done: " + std::to_string(sent) + " packets, " +
                         std::to_string(game.next) + " enters, " + std::to_string(game.silenced.size()) +
                         " silenced, " + std::to_string(crashes) + " crash(es), " + Fixed(Since(started), 0) + " s");
        }
    }
    if (s) {
        s->Close();
    }
    // the packets after which a connection stayed open but stopped answering, by family and action
    std::map<std::string, int> silenced;
    for (const std::string& p : game.silenced) {
        ++silenced[p.substr(0, p.find(':'))];
    }
    std::string counts;
    for (const auto& [what, count] : silenced) {
        counts += (counts.empty() ? "'" : ", '") + what + "': " + std::to_string(count);
    }
    Checks::Line("silenced after: {" + counts + "}");
    Checks::Line("done: " + std::to_string(sent) + " packets, " + std::to_string(crashes) + " crash(es) or hang(s)");
    return crashes;
}

} // namespace

int FuzzFlow(const std::vector<std::string>& args)
{
    const Arguments a(args,
                      {"--exe", "--dbtool", "--root", "--out", "--seed", "--rounds", "--families", "--minutes",
                       "--version", "--per-action"},
                      {"--admin", "--short"});
    if (a.help) {
        Checks::Line("usage: verity-flow fuzz --exe EXE --dbtool DBTOOL --root ROOT --out DIR [--seed N] [--rounds N] "
                     "[--admin] [--families LIST] [--minutes M] [--version 0.0.28|0.3.29|both] [--per-action N] "
                     "[--short]");
        return 0;
    }
    Options o;
    o.exe = a.RequiredPath("--exe");
    o.dbtool = a.RequiredPath("--dbtool");
    o.root = a.RequiredPath("--root");
    o.out = a.RequiredPath("--out");
    o.seed = std::stoll(a.Value("--seed", "1"));
    o.rounds = std::stoll(a.Value("--rounds", "1"));
    o.admin = a.Flag("--admin");
    o.families = a.Value("--families", "");
    o.minutes = std::stod(a.Value("--minutes", "25"));
    o.version = a.Value("--version", "0.0.28");
    o.perAction = std::stoll(a.Value("--per-action", "0"));
    if (o.version != "0.0.28" && o.version != "0.3.29" && o.version != "both") {
        throw std::invalid_argument("--version: 0.0.28, 0.3.29 or both, not " + o.version);
    }
    if (a.Flag("--short")) {
        o.version = "both";
        if (o.families.empty()) {
            for (const int family : kShortFamilies) {
                o.families += (o.families.empty() ? "" : ",") + std::to_string(family);
            }
        }
        o.perAction = o.perAction > 0 ? o.perAction : kShortPerAction;
        o.minutes = std::min(o.minutes, kShortMinutes);
    }
    Draws rng(static_cast<std::uint64_t>(o.seed < 0 ? -o.seed : o.seed));
    fs::create_directories(o.out);
    std::optional<v03::Retyped> items;
    fs::path root = o.root;
    if (o.version != "0.0.28") {
        // the 0.3 item types exist only in a copy (the 0.0.28 files have none), beside the server folder
        items = v03::RetypedRoot(o.root, V03ItemTypes());
        root = items->root;
    }
    const std::vector<Version> versions = o.version == "0.0.28"   ? std::vector<Version>{kVersion0028}
                                          : o.version == "0.3.29" ? std::vector<Version>{kV03}
                                                                  : std::vector<Version>{kVersion0028, kV03};
    Game game(o, root, rng, versions, items);
    int found = 0;
    Finally(
        [&] {
            Remove(game.db);
            try {
                Dbtool(o.dbtool, {"init", Utf8(game.db)});
            } catch (const FlowError&) {
                throw FlowError("dbtool init failed");
            }
            const std::vector<int> families = FamiliesOf(o);
            game.Start();
            Finally([&] { found = Fuzz(o, game, families); },
                    [&] { Checks::Line("server exit " + std::to_string(game.Stop())); });
        },
        [&] {
            if (items) {
                Remove(items->root);
            }
        });
    std::vector<std::string> reports;
    for (const auto& entry : fs::directory_iterator(o.out)) {
        const std::string name = Utf8(entry.path().filename());
        if (name.rfind("asan.", 0) == 0) {
            reports.push_back(name);
        }
    }
    std::sort(reports.begin(), reports.end());
    if (!reports.empty()) {
        std::string list;
        for (const std::string& name : reports) {
            list += (list.empty() ? "'" : ", '") + name + "'";
        }
        Checks::Line("sanitizer report(s): [" + list + "]");
    }
    const bool ok = found == 0 && reports.empty();
    Checks::Line(std::string("fuzz: ") + (ok ? "OK" : "FAILED"));
    return ok ? 0 : 1;
}

} // namespace verity::flows::fuzz
