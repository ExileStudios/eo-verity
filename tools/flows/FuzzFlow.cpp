#include "FuzzFlow.h"

#include "AccountFlow.h"
#include "EoClient.h"
#include "Flow.h"
#include "Play.h"
#include "SeededRandom.h"
#include "Server.h"
#include "Walk.h"

#include "verity/tools/EoNumber.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <chrono>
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
const std::vector<int> kFamilies = {1,  2,  3,  4,  5,  6,  7,  8,  9,  11, 12, 13, 14, 16, 17, 18,
                                    19, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35,
                                    36, 37, 38, 39, 40, 41, 42, 43, 45, 46, 47, 48, 49, 50, 51};
const std::vector<int> kActions = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15, 16,
                                   17, 18, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 33, 34};
const std::vector<std::string> kAccounts = {"fuzzaa", "fuzzbb", "fuzzcc", "fuzzdd",
                                            "fuzzee", "fuzzff", "fuzzgg", "fuzzhh"};
inline constexpr std::string_view kPassword = "fuzzpass1";
inline constexpr std::string_view kCommandLetters = "abcdfghijklmpqrstuvwxyz";
const std::string kBreakText(1, static_cast<char>(kBreak));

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

// The draws this fuzzer's payloads were first made with, over SeededRandom: a whole number in [low, high] and one
// in [low, high).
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
        joined += (i == 0 ? "" : kBreakText) + rng.Bytes(length, 1, 254);
    }
    out.push_back(joined);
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
            out.push_back(base + " " + name);
            out.push_back(base + " " + name + " " + std::to_string(rng.Int(0, 70000)));
            const long long amount = rng.Int(1, 300);
            const long long x = rng.Int(0, 99);
            const long long y = rng.Int(0, 99);
            out.push_back(base + " " + name + " " + std::to_string(amount) + " " + std::to_string(x) + " " +
                          std::to_string(y));
            const long long length = rng.Int(1, 12);
            out.push_back(base + " " + name + " " + rng.Bytes(length, 1, 254));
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
    std::unique_ptr<Server> server_;
    int ws_ = 0;
    std::vector<std::string> stoppedLog_;

public:
    Game(const Options& options, fs::path root, Draws& draws)
        : o_(options), root_(std::move(root)), rng(draws), db(root_ / "data" / "fuzz.sqlite")
    {
    }

    void Start()
    {
        const std::map<std::string, std::string> env{{"VERITY_NETWORK_TRUSTED_PROXIES", "127.0.0.1"}};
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

    Session Connect()
    {
        Session s = Session::WebSocket("127.0.0.1", ws_, "/", {{"X-Forwarded-For", Address()}});
        s.Init(Hdid());
        return s;
    }

    void MakeAccounts()
    {
        for (const std::string& name : kAccounts) {
            Session s = Connect();
            const Json result = account::Create(s, name, kPassword);
            s.Close();
            const Json* create = result.find("create");
            const Json* code = create ? create->find("code") : nullptr;
            if (!code || code->numberText != "3") {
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
        for (const std::string& name : kAccounts) {
            Session s = Connect();
            if (play::LoginCode(s, name, kPassword) != LOGIN_OK) {
                throw FlowError("login " + name + " refused");
            }
            account::Settle();
            s.Send(play::OP_CHARACTER, AC_REQUEST, "NEW");
            const long long session = Num(s.Expect(play::OP_CHARACTER, AC_RESULT), 0, 2);
            Sleep(Seconds(4)); // the create cooldown the login set
            const std::string fields = Enc(session, 2) + Enc(0, 2) + Enc(1, 2) + Enc(0, 2) + Enc(0, 2) + kBreakText +
                                       "x" + name.substr(4) + "char" + kBreakText;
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
        if (names != std::set<std::string>(kAccounts.begin(), kAccounts.end())) {
            throw FlowError("characters not made: " + std::to_string(made.size()) + " of " +
                            std::to_string(kAccounts.size()));
        }
        walk::Columns columns;
        if (o_.admin) {
            columns.push_back({"privilege", Value(4LL)});
            columns.push_back({"level", Value(10LL)}); // level 5+: not protected
        }
        if (!columns.empty()) {
            for (const auto& [name, ident] : made) {
                walk::Place(db, ident, columns);
            }
        }
    }

    // A connection whose character is in the game, on the next account in turn.
    Session Enter()
    {
        const std::string& name = kAccounts[static_cast<std::size_t>(next) % kAccounts.size()];
        ++next;
        Session s = Connect();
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

    Draws& rng;
    fs::path db;
    long long next = 0;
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
    std::ofstream log(o.out / "crashes.jsonl", std::ios::binary | std::ios::app);
    std::vector<std::string> names;
    for (const std::string& name : kAccounts) {
        names.push_back("x" + name.substr(4) + "char");
    }
    for (long long round = 0; round < o.rounds; ++round) {
        for (const int family : families) {
            if (Since(started) > budget) {
                Checks::Line("time budget reached before family " + std::to_string(family));
                return 1;
            }
            for (const int action : kActions) {
                std::vector<std::string> recent;
                std::vector<std::string> batch = Payloads(game.rng);
                if (o.admin && family == OP_CHAT &&
                    (action == AC_SET || action == walk::AC_DO || action == AC_PUBLIC)) {
                    batch = CommandPayloads(game.rng, names); // the actions Packets.cpp reads commands from
                }
                for (const std::string& data : batch) {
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
                    recent.push_back(std::to_string(family) + "/" + std::to_string(action) + ":" + Hex(data));
                    try {
                        s->Send(family, action, data);
                        ++sent;
                    } catch (const ConnectionError&) {
                        s.reset();
                    }
                    if (s && !Drain(*s, Seconds(0.03))) {
                        s.reset();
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
            Checks::Line("family " + std::to_string(family) + " done: " + std::to_string(sent) + " packets, " +
                         std::to_string(crashes) + " crash(es), " + Fixed(Since(started), 0) + " s");
        }
    }
    if (s) {
        s->Close();
    }
    Checks::Line("done: " + std::to_string(sent) + " packets, " + std::to_string(crashes) + " crash(es)");
    return 0;
}

} // namespace

int FuzzFlow(const std::vector<std::string>& args)
{
    const Arguments a(args, {"--exe", "--dbtool", "--root", "--out", "--seed", "--rounds", "--families", "--minutes"},
                      {"--admin"});
    if (a.help) {
        Checks::Line("usage: verity-flow fuzz --exe EXE --dbtool DBTOOL --root ROOT --out DIR [--seed N] [--rounds N] "
                     "[--admin] [--families LIST] [--minutes M]");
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
    Draws rng(static_cast<std::uint64_t>(o.seed < 0 ? -o.seed : o.seed));
    fs::create_directories(o.out);
    Game game(o, o.root, rng);
    Remove(game.db);
    try {
        Dbtool(o.dbtool, {"init", Utf8(game.db)});
    } catch (const FlowError&) {
        throw FlowError("dbtool init failed");
    }
    const std::vector<int> families = FamiliesOf(o);
    game.Start();
    int found = 0;
    Finally([&] { found = Fuzz(o, game, families); },
            [&] { Checks::Line("server exit " + std::to_string(game.Stop())); });
    return found;
}

} // namespace verity::flows::fuzz
