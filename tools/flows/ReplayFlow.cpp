#include "ReplayFlow.h"

#include "Flow.h"
#include "Server.h"

#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace verity::flows::replay {

namespace fs = std::filesystem;

namespace {

// A difference from the trace: the run stops there (or, with --keep-going, goes on).
class Mismatch : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The server process ended (after a shutdown, Game_Tick's Application->Terminate).
class Exited : public std::runtime_error {
public:
    Exited() : std::runtime_error("the server ended") {}
};

// A trace record: its JSON object, its line number (from 1) and its byte offset in the file.
struct Record {
    Json json;
    int line = 0;
    long long offset = 0;

    std::string ev() const
    {
        const Json* e = json.find("ev");
        return e != nullptr && e->kind == Json::Kind::String ? e->text : std::string();
    }
    bool has(const std::string& key) const { return json.find(key) != nullptr; }
    const Json& at(const std::string& key) const
    {
        const Json* v = json.find(key);
        if (v == nullptr) {
            throw FlowError("trace line " + std::to_string(line) + ": no \"" + key + "\"");
        }
        return *v;
    }
    long long integer(const std::string& key) const { return at(key).number; }
    double real(const std::string& key) const { return at(key).real; }
    std::string text(const std::string& key) const { return at(key).text; }
};

std::string Spaced(std::string_view bytes)
{
    const std::string hex = Hex(bytes);
    std::string out;
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        out += (i > 0 ? " " : "") + hex.substr(i, 2);
    }
    return out;
}

std::string FromHex(std::string_view text)
{
    std::string out;
    int high = -1;
    for (const char c : text) {
        int value = -1;
        if (c >= '0' && c <= '9') {
            value = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            value = c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            value = c - 'A' + 10;
        } else if (tools::IsBlank(static_cast<unsigned char>(c))) {
            continue;
        } else {
            throw FlowError("not hex: " + std::string(text));
        }
        if (high < 0) {
            high = value;
        } else {
            out += static_cast<char>(high * 16 + value);
            high = -1;
        }
    }
    return out;
}

bool StartsWith(std::string_view text, std::string_view head)
{
    return text.substr(0, head.size()) == head;
}

// A text in quotes, as the reports print the values they compare: single quotes, or double when it holds only a
// single one.
std::string Quoted(const std::string& s)
{
    const char quote = s.find('\'') != std::string::npos && s.find('"') == std::string::npos ? '"' : '\'';
    std::string out(1, quote);
    for (const char c : s) {
        if (c == '\\' || c == quote) {
            out += '\\';
        }
        out += c;
    }
    return out + quote;
}

std::string TupleText(const std::vector<std::string>& values)
{
    std::string out = "(";
    for (std::size_t i = 0; i < values.size(); ++i) {
        out += (i > 0 ? ", " : "") + Quoted(values[i]);
    }
    return out + (values.size() == 1 ? ",)" : ")");
}

std::string ListText(const std::vector<std::vector<std::string>>& rows)
{
    std::string out = "[";
    for (std::size_t i = 0; i < rows.size(); ++i) {
        out += (i > 0 ? ", " : "") + TupleText(rows[i]);
    }
    return out + "]";
}

// A stored value as plain text.
std::string ValueText(const Cell& cell)
{
    switch (cell.type) {
    case Cell::Type::Null:
        return "None";
    case Cell::Type::Integer:
        return std::to_string(cell.integer);
    case Cell::Type::Real: {
        char buffer[64];
        const auto end = std::to_chars(buffer, buffer + sizeof buffer, cell.real).ptr;
        std::string text(buffer, end);
        if (text.find_first_of(".en") == std::string::npos) {
            text += ".0";
        }
        return text;
    }
    default:
        return cell.bytes;
    }
}

// The test.* replies: "ok key value key value ...", in their order.
struct State {
    std::vector<std::pair<std::string, long long>> values;

    std::optional<long long> get(const std::string& key) const
    {
        for (const auto& [name, value] : values) {
            if (name == key) {
                return value;
            }
        }
        return std::nullopt;
    }
    long long operator[](const std::string& key) const
    {
        const auto value = get(key);
        if (!value) {
            throw FlowError("the server's state has no " + key + ": " + text());
        }
        return *value;
    }
    long long get(const std::string& key, long long fallback) const { return get(key).value_or(fallback); }
    // As the reports print it: {'tick': 5, 'bytes': 0}.
    std::string text() const
    {
        std::string out = "{";
        for (std::size_t i = 0; i < values.size(); ++i) {
            out += (i > 0 ? ", '" : "'") + values[i].first + "': " + std::to_string(values[i].second);
        }
        return out + "}";
    }
};

constexpr Seconds kReply(600); // a console reply under lockstep: the server answers each command before the next

// Server_Shutdown's SYSTEM/CLOSE "r" (AC_CLOSE 14, OP_SYSTEM 35, 'r'): the trace has no record of the window's WM_CLOSE
// itself, so the replay closes ours (the console's shutdown) where this first broadcast stands.
bool IsShutdownBroadcast(const std::string& hex)
{
    const std::string data = FromHex(hex);
    if (data.size() != 5) {
        return false;
    }
    std::multiset<int> plain;
    for (std::size_t i = 2; i < data.size(); ++i) {
        const int b = static_cast<unsigned char>(data[i]);
        plain.insert(b != 128 ? (b + 128) % 256 : b);
    }
    return plain == std::multiset<int>{14, 35, 'r'};
}

class Replay {
public:
    Replay(Server& server, int port, std::ofstream* keep) : server_(server), port_(port), keep_(keep)
    {
        state = command("test.state");
    }

    State state;
    double skew = 0;
    bool shuttingDown = false;

    // The log lines read so far written to --sql-log's file.
    void keepLog()
    {
        server_.Drain();
        if (keep_ != nullptr) {
            for (; kept_ < server_.log().size(); ++kept_) {
                *keep_ << server_.log()[kept_] << "\n";
            }
            keep_->flush();
        }
    }

    State command(const std::string& line)
    {
        const std::string reply = server_.Command(line, kReply);
        keepLog();
        if (reply.empty()) {
            if (!server_.Exited()) {
                for (int i = 0; i < 300 && !server_.Exited(); ++i) {
                    Sleep(Seconds(0.1));
                }
            }
            if (!server_.Exited()) {
                throw Mismatch(line + ": no reply");
            }
            throw Exited();
        }
        if (!StartsWith(reply, "ok")) {
            throw Mismatch(line + ": " + reply);
        }
        const std::vector<std::string> words = Words(reply);
        State parsed;
        for (std::size_t i = 1; i + 1 < words.size(); i += 2) {
            parsed.values.emplace_back(words[i], std::stoll(words[i + 1]));
        }
        return parsed;
    }

    // Now() is GetLocalTime: whole ms, with its own phase against the trace's QPC ms (skew)
    void clock(double ms)
    {
        const auto whole = static_cast<long long>(std::floor(ms + skew));
        if (whole != ms_) {
            server_.Command("test.clock " + std::to_string(whole), kReply);
            ms_ = whole;
        }
    }

    // after a shutdown one firing at a time, so the firing in which the server ends is known exactly
    void advance(long long tick)
    {
        while (state["tick"] < tick) {
            if (shuttingDown) {
                // the logout saves run on the database thread in the original's real time: Game_Tick ends the server
                // only once that thread has gone idle (Database_TryShutdown)
                settle();
            }
            const long long step = shuttingDown ? 1 : tick - state["tick"];
            state = command("test.tick " + std::to_string(step));
        }
        if (state["tick"] != tick) {
            throw Mismatch("the timer reads " + std::to_string(state["tick"]) + ", the trace " + std::to_string(tick));
        }
    }

    void wait(const std::string& key, long long value, const std::string& what, Seconds seconds = Seconds(10))
    {
        const auto end = Clock::now() + std::chrono::duration_cast<Clock::duration>(seconds);
        while (Clock::now() < end) {
            state = command("test.state");
            if (state[key] >= value) {
                return;
            }
            Sleep(Seconds(0.01));
        }
        throw Mismatch(what + ": " + key + " is " + std::to_string(state[key]) + ", waited for " +
                       std::to_string(value));
    }

    void connect(int sock, const std::string& address)
    {
        command("test.id " + std::to_string(sock));
        const long long accepted = state["accepted"];
        // from the trace's own loopback address (the address guards count per ip)
        if (!StartsWith(address, "127.")) {
            throw Mismatch("connect from " + address + ": only loopback addresses can be replayed");
        }
        sockets_[sock] = Socket::Connect("127.0.0.1", port_, Seconds(10), address);
        received_[sock].clear();
        wait("accepted", accepted + 1, "connect " + std::to_string(sock));
    }

    // The database thread at rest, as the original's was when the client's next bytes came (the trace's gaps are
    // hundreds of ms; the replay's are not): suspended on an empty queue, or waiting with a held result.
    // Mysqltask.cpp EnqueueTask drops a query of the same player and type as the one the thread took last until the
    // thread has looked at an empty queue again (after its Sleep(25)), so sending sooner loses queries.
    void settle()
    {
        const auto end = Clock::now() + std::chrono::seconds(5);
        State last;
        while (Clock::now() < end) {
            last = command("test.state");
            if (last.get("held", 0) > 0 || (last.get("worker_suspended", 1) == 1 && last.get("queued", 0) == 0)) {
                state = std::move(last);
                return;
            }
            Sleep(Seconds(0.005));
        }
        throw Mismatch("the database thread did not come to rest: " + last.text());
    }

    void send(int sock, const std::string& data)
    {
        settle();
        const long long handled = state["bytes"];
        socket(sock).SendAll(data);
        wait("bytes", handled + static_cast<long long>(data.size()), "in on " + std::to_string(sock));
    }

    void expect(int sock, const std::string& data, bool mayRelease)
    {
        Socket& s = socket(sock);
        std::string& have = received_[sock];
        const auto end = Clock::now() + std::chrono::seconds(10);
        while (have.size() < data.size()) {
            std::string chunk;
            try {
                chunk = s.Receive(65536, Seconds(0.3));
            } catch (const ConnectionError&) {
                throw Mismatch("socket " + std::to_string(sock) + " closed; expected " + Spaced(data));
            }
            if (!chunk.empty()) {
                have += chunk;
                continue;
            }
            if (mayRelease && command("test.state")["held"] > 0) {
                state = command("test.db_release");
                continue;
            }
            if (Clock::now() > end) {
                throw Mismatch("socket " + std::to_string(sock) + ": got " + (have.empty() ? "nothing" : Spaced(have)) +
                               ", expected " + Spaced(data));
            }
        }
        if (have.compare(0, data.size(), data) != 0) {
            throw Mismatch("socket " + std::to_string(sock) + ": got " + Spaced(have.substr(0, data.size())) +
                           ", expected " + Spaced(data));
        }
        have.erase(0, data.size());
    }

    void close(int sock) { sockets_.erase(sock); }

    void clearReceived(int sock) { received_[sock].clear(); }

private:
    static std::vector<std::string> Words(const std::string& text)
    {
        std::vector<std::string> words;
        std::string word;
        for (const char c : text) {
            if (tools::IsBlank(static_cast<unsigned char>(c))) {
                if (!word.empty()) {
                    words.push_back(std::move(word));
                    word.clear();
                }
            } else {
                word += c;
            }
        }
        if (!word.empty()) {
            words.push_back(std::move(word));
        }
        return words;
    }

    Socket& socket(int sock)
    {
        const auto it = sockets_.find(sock);
        if (it == sockets_.end()) {
            throw FlowError("no connection on socket " + std::to_string(sock));
        }
        return it->second;
    }

    Server& server_;
    int port_;
    std::ofstream* keep_;
    std::size_t kept_ = 0;
    long long ms_ = 0;
    std::map<int, Socket> sockets_;
    std::map<int, std::string> received_;
};

std::vector<Record> Load(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw FlowError("cannot read " + Utf8(path));
    }
    std::vector<Record> records;
    long long offset = 0;
    int n = 0;
    std::string raw;
    while (std::getline(in, raw)) {
        ++n;
        const bool ended = !in.eof();
        if (!tools::StripBlanks(raw).empty()) {
            records.push_back({tools::ParseJson(raw, tools::JsonReading::Lenient()), n, offset});
        }
        offset += static_cast<long long>(raw.size()) + (ended ? 1 : 0);
    }
    return records;
}

// s[0-9]*_*.jsonl: a session file of the run
bool IsSessionFile(const std::string& name)
{
    constexpr std::string_view kSuffix = ".jsonl";
    if (name.size() < 2 + kSuffix.size() || name[0] != 's' || !tools::IsDigit(static_cast<unsigned char>(name[1])) ||
        name.compare(name.size() - kSuffix.size(), kSuffix.size(), kSuffix) != 0) {
        return false;
    }
    return name.substr(2, name.size() - 2 - kSuffix.size()).find('_') != std::string::npos;
}

// The database changes the oracle's client made between and during sessions ("SQL: ..." client steps in each session
// file's header, timed from the session's start), placed on the full trace's ms clock: a session starts at its first
// connect record, which is its first "connect from" step.
std::vector<std::pair<double, std::string>> SqlSteps(const fs::path& trace, const std::vector<Record>& records)
{
    std::vector<const Record*> connects;
    for (const Record& r : records) {
        if (r.ev() == "connect") {
            connects.push_back(&r);
        }
    }
    std::vector<fs::path> sessions;
    for (const auto& entry : fs::directory_iterator(trace.parent_path())) {
        if (IsSessionFile(Utf8(entry.path().filename()))) {
            sessions.push_back(entry.path());
        }
    }
    std::sort(sessions.begin(), sessions.end());
    std::vector<std::pair<double, std::string>> steps;
    for (const fs::path& session : sessions) {
        std::ifstream in(session, std::ios::binary);
        std::string first;
        std::getline(in, first);
        const Json header = tools::ParseJson(first, tools::JsonReading::Lenient());
        const Json* client = header.find("client_steps");
        if (client == nullptr) {
            continue;
        }
        std::vector<const Json*> sqls;
        const Json* connectFrom = nullptr;
        for (const Json& step : client->items) {
            const Json* text = step.find("step");
            const std::string s = text != nullptr ? text->text : std::string();
            // a SELECT changes nothing: only the statements that write are replayed
            if (StartsWith(s, "SQL: ") && !StartsWith(tools::Upper(tools::StripBlanks(s.substr(5))), "SELECT")) {
                sqls.push_back(&step);
            }
            if (connectFrom == nullptr && s.find("connect from") != std::string::npos) {
                connectFrom = &step;
            }
        }
        if (sqls.empty()) {
            continue;
        }
        const Json* offsets = header.find("trace_offsets");
        const long long start = offsets != nullptr && !offsets->items.empty() ? offsets->items[0].number : 0;
        // the session's first connect record: the first connect at or after its slice's start in the full trace
        const auto anchor =
            std::find_if(connects.begin(), connects.end(), [&](const Record* r) { return r->offset >= start; });
        if (connectFrom == nullptr || anchor == connects.end()) {
            throw FlowError(Utf8(session.filename()) + ": SQL steps with no connect to place them by");
        }
        const double zero = (*anchor)->real("ms") - connectFrom->find("t")->real * 1000;
        for (const Json* step : sqls) {
            steps.emplace_back(zero + step->find("t")->real * 1000, step->find("step")->text.substr(5));
        }
    }
    std::sort(steps.begin(), steps.end());
    return steps;
}

void RunSql(const fs::path& db, const std::string& statement)
{
    Database database(db, Database::Mode::ReadWrite);
    // the schema's triggers call the server's MYSQL_* functions; the oracle's values are in range
    database.PassMysqlFunctionsThrough();
    database.Script(statement);
}

// The oracle starts every run with the server folder's cache/ reset from the archive's copy.
void ResetCache(const fs::path& root, const fs::path& source)
{
    const fs::path cache = root / "cache";
    fs::create_directories(cache);
    for (const auto& old : fs::directory_iterator(cache)) {
        if (old.is_regular_file() && old.path().filename() != ".gitkeep") {
            fs::remove(old.path());
        }
    }
    for (const auto& file : fs::directory_iterator(source)) {
        if (file.is_regular_file() && file.path().filename() != ".gitkeep") {
            tools::CopyFileOver(file.path(), cache / file.path().filename());
        }
    }
}

std::set<std::string> FileNames(const fs::path& folder, const std::string& prefix = {}, const std::string& suffix = {})
{
    std::set<std::string> names;
    if (!fs::is_directory(folder)) {
        return names;
    }
    for (const auto& entry : fs::directory_iterator(folder)) {
        const std::string name = Utf8(entry.path().filename());
        if (entry.is_regular_file() && StartsWith(name, prefix) && name.size() >= prefix.size() + suffix.size() &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
            names.insert(name);
        }
    }
    return names;
}

// The cache files that differ from the oracle's copy after its shutdown (none: all equal).
std::vector<std::string> SameCache(const fs::path& root, const fs::path& expected)
{
    std::set<std::string> names = FileNames(expected);
    names.merge(FileNames(root / "cache"));
    std::vector<std::string> differ;
    for (const std::string& n : names) {
        const fs::path ours = root / "cache" / PathOf(n);
        const fs::path theirs = expected / PathOf(n);
        if (n != ".gitkeep" && (!fs::is_regular_file(ours) || !fs::is_regular_file(theirs) ||
                                tools::ReadFile(ours) != tools::ReadFile(theirs))) {
            differ.push_back(n);
        }
    }
    return differ;
}

// Each UPDATE endl_server the server ran, from its --sql-log output, as {column: value text}.
std::vector<std::map<std::string, std::string>> StatusWrites(const fs::path& log)
{
    std::vector<std::map<std::string, std::string>> writes;
    if (!fs::is_regular_file(log)) {
        return writes;
    }
    constexpr std::string_view kUpdate = "UPDATE endl_server SET ";
    for (const std::string& line : tools::SplitLines(tools::ReadFile(log))) {
        const std::size_t at = line.find(kUpdate);
        if (at == std::string::npos) {
            continue;
        }
        std::map<std::string, std::string> values;
        const std::string rest = line.substr(at + kUpdate.size());
        for (std::size_t from = 0;;) {
            const std::size_t comma = rest.find(',', from);
            const std::string part = rest.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
            const std::size_t equals = part.find('=');
            std::string value =
                equals == std::string::npos ? std::string() : tools::StripBlanks(part.substr(equals + 1));
            const std::size_t first = value.find_first_not_of('\'');
            value = first == std::string::npos ? std::string()
                                               : value.substr(first, value.find_last_not_of('\'') + 1 - first);
            values[tools::StripBlanks(part.substr(0, equals))] = value;
            if (comma == std::string::npos) {
                break;
            }
            from = comma + 1;
        }
        writes.push_back(std::move(values));
    }
    return writes;
}

std::string WithoutCr(const std::string& text)
{
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (!(text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')) {
            out += text[i];
        }
    }
    return out;
}

// The chat log files (ChatLog = on) that differ from the oracle's server_logs/ copies; none when the run has none.
// Line ends are compared as text (the original's text-mode "\n" is CRLF on Windows only).
std::optional<std::vector<std::string>> ChatLogsDiffer(const fs::path& root, const fs::path& traceDir)
{
    const std::set<std::string> theirs = FileNames(traceDir / "server_logs", "chat", ".log");
    if (theirs.empty()) {
        return std::nullopt;
    }
    std::vector<std::string> differ;
    for (const std::string& name : FileNames(root / "logs", "chat", ".log")) {
        if (theirs.count(name) == 0) {
            differ.push_back(name);
        }
    }
    for (const std::string& name : theirs) {
        const fs::path mine = root / "logs" / PathOf(name);
        if (!fs::is_regular_file(mine) ||
            WithoutCr(tools::ReadFile(mine)) != WithoutCr(tools::ReadFile(traceDir / "server_logs" / PathOf(name)))) {
            differ.push_back(name);
        }
    }
    return differ;
}

std::string Joined(const std::vector<std::string>& names)
{
    std::string out;
    for (const std::string& n : names) {
        out += (out.empty() ? "" : ", ") + n;
    }
    return out;
}

struct Options {
    fs::path exe;
    fs::path dbtool;
    fs::path root;
    fs::path trace;
    bool keepGoing = false;
    std::optional<long long> untilTick;
    bool sqlLog = false;
    std::string stampAt = "next";
    std::optional<fs::path> cache;
    std::optional<fs::path> statusTsv;
    std::optional<double> bootMs;
};

std::string LastLog(Server& server)
{
    server.Drain();
    const auto& log = server.log();
    const std::size_t first = log.size() > 15 ? log.size() - 15 : 0;
    std::string text = "server log (last lines):\n  ";
    for (std::size_t i = first; i < log.size(); ++i) {
        text += (i > first ? "\n  " : "") + log[i];
    }
    return text;
}

class Run {
public:
    Run(const Options& a, const std::vector<Record>& records) : a_(a), records_(records) {}

    int operator()()
    {
        if (a_.cache) {
            ResetCache(a_.root, *a_.cache);
        }
        // a run's chat logs start empty, as the oracle's run folder did
        for (const std::string& old : FileNames(a_.root / "logs", "chat", ".log")) {
            fs::remove(a_.root / "logs" / PathOf(old));
        }
        db_ = a_.root / "data" / "oracle_replay.sqlite";
        Remove(db_);
        Dbtool(a_.dbtool, {"init", Utf8(db_)});
        std::set<int> taken;
        const int tcp = FreePort(taken);
        const int ws = FreePort(taken);
        std::map<std::string, std::string> env = ClockEnvironment();
        std::string seeds;
        for (const Record& r : records_) {
            if (r.ev() == "seed") {
                seeds += (seeds.empty() ? "" : ",") + r.at("srand").numberText;
                ++seedCount_;
            }
        }
        env["VERITY_TEST_LOCKSTEP"] = "1";
        // queued before the form's constructor, whose randomize() takes the first one
        env["VERITY_TEST_SEEDS"] = seeds;
        if (a_.sqlLog) {
            env["VERITY_TEST_SQLLOG"] = "1";
            env["VERITY_TEST_THREADLOG"] = "1";
        }
        env["VERITY_NETWORK_TCP_BIND"] = "127.0.0.1";
        env["VERITY_NETWORK_WS_BIND"] = "127.0.0.1";
        env["VERITY_NETWORK_TCP_PORT"] = std::to_string(tcp);
        env["VERITY_NETWORK_WS_PORT"] = std::to_string(ws);
        env["VERITY_DATABASE_SQLITE_PATH"] = "data/oracle_replay.sqlite";
        Server server(a_.exe, a_.root, env);
        int code = 1;
        Finally([&] { code = Play(server, tcp); },
                [&] {
                    server.Stop();
                    Remove(db_);
                    Remove(npcnowFile_);
                });
        return code;
    }

private:
    // VERITY_TEST_CLOCK and the map loads' and npcs' readings, on the trace's clock.
    std::map<std::string, std::string> ClockEnvironment()
    {
        std::map<std::string, std::string> env;
        for (const Record& r : records_) {
            if (r.ev() == "start" && r.has("local")) {
                start_ = &r;
                break;
            }
        }
        for (const Record& r : records_) {
            if (r.ev() == "mapload") {
                maploads_.push_back(&r);
            }
        }
        npcnowFile_ = a_.root / "data" / "oracle_replay_npcnow.txt";
        if (start_ == nullptr) {
            return env;
        }
        const std::string local = start_->text("local");
        env["VERITY_TEST_CLOCK"] = local;
        if (!maploads_.empty()) {
            // Now() while each map loads: the original's reading (now_time_ms) on the trace's clock
            const std::string time = local.substr(local.find(' ') + 1);
            const std::size_t dot = time.find('.');
            const std::string hms = time.substr(0, dot);
            const long long h = std::stoll(hms.substr(0, hms.find(':')));
            const long long m = std::stoll(hms.substr(hms.find(':') + 1, hms.rfind(':') - hms.find(':') - 1));
            const long long s = std::stoll(hms.substr(hms.rfind(':') + 1));
            startOfDay_ = ((h * 60 + m) * 60 + s) * 1000 + std::stoll(time.substr(dot + 1));
            beginDate_ = maploads_.front()->integer("now_date");
            env["VERITY_TEST_CLOCK_MS"] = std::to_string(Offset(*maploads_.front()));
            // a map's npcs are stamped while it loads, between its own record and the next one: --stamp-at picks the
            // reading the clock takes then
            std::string stamps;
            for (std::size_t i = 0; i < maploads_.size(); ++i) {
                const Record& r = *maploads_[i];
                const Record& next = i + 1 < maploads_.size() ? *maploads_[i + 1] : *maploads_.back();
                if (r.has("phase") && r.text("phase") == "map") {
                    stamps += (stamps.empty() ? "" : ",") + r.at("map").numberText + ":" +
                              std::to_string(Offset(a_.stampAt == "next" ? next : r));
                }
            }
            env["VERITY_TEST_MAPLOAD"] = stamps;
            // hook v5: each Npc constructor's own reading, and the readings of the respawn checks in each npc tick
            // (only the form's load: an Npc made later, by a map reload, reads the trace's clock as it plays)
            std::string npcnow;
            for (const Record& r : records_) {
                if (r.ev() == "npcnow" && r.integer("tick") == 0) {
                    npcnow += std::to_string(Offset(r)) + "\n";
                    ++npcnowCount_;
                }
            }
            if (!npcnow.empty()) {
                tools::WriteFile(npcnowFile_, npcnow);
                env["VERITY_TEST_NPCNOW_FILE"] = Utf8(npcnowFile_);
            }
            for (const Record& r : records_) {
                const Json* steps = r.json.find("check_now_steps");
                if (r.ev() == "npctick" && r.has("phase") && r.text("phase") == "end" && steps != nullptr &&
                    !steps->items.empty()) {
                    std::string text;
                    for (const Json& step : steps->items) {
                        text += (text.empty() ? "" : ",") + step.items.at(0).numberText + ":" +
                                std::to_string(OffsetOf(step.items.at(1).number, r.integer("now_date")));
                    }
                    npcSteps_[r.integer("tick")] = text;
                }
            }
        }
        if (a_.bootMs) {
            env["VERITY_TEST_CLOCK_MS"] = std::to_string(static_cast<long long>(*a_.bootMs));
        }
        return env;
    }

    long long OffsetOf(long long nowTimeMs, long long nowDate) const
    {
        return nowTimeMs - startOfDay_ + (nowDate - beginDate_) * 86400000;
    }
    long long Offset(const Record& r) const { return OffsetOf(r.integer("now_time_ms"), r.integer("now_date")); }

    int Play(Server& server, int port)
    {
        if (!server.WaitForListening()) {
            std::string text = "server did not start:";
            for (const std::string& line : server.log()) {
                text += "\n" + line;
            }
            throw FlowError(text);
        }
        const auto& log = server.log();
        if (std::none_of(log.begin(), log.end(), [](const std::string& line) {
                return line.find("TEST HOOKS: lockstep") != std::string::npos;
            })) {
            throw FlowError("not a lockstep hooks build (-DVERITY_TEST_HOOKS=ON and VERITY_TEST_LOCKSTEP=1)");
        }
        // with --sql-log the whole log is also kept in <root>/data/replay_server.log
        std::ofstream keep;
        if (a_.sqlLog) {
            // NOLINTNEXTLINE(bugprone-signed-bitwise): MSVC's std::ios::openmode is a plain int; the flags are positive
            keep.open(a_.root / "data" / "replay_server.log", std::ios::binary | std::ios::trunc);
        }
        Replay r(server, port, a_.sqlLog ? &keep : nullptr);
        if (start_ != nullptr && !maploads_.empty()) {
            // Now() against the trace's ms: the map-load records hold both; Now() floors to whole ms, so the upper
            // envelope of (Now() - start - ms) is the phase between the two clocks
            r.skew = -std::numeric_limits<double>::infinity();
            for (const Record* m : maploads_) {
                r.skew = std::max(r.skew, static_cast<double>(m->integer("now_time_ms") - startOfDay_) - m->real("ms"));
            }
        }
        for (const Record* record : maploads_) {
            if (!record->has("phase") || record->text("phase") != "map" || !record->has("rng")) {
                continue;
            }
            const std::string map = record->at("map").numberText;
            const std::string reply = server.Command("test.boot_rng " + map, kReply);
            const Json& rng = record->at("rng");
            const std::string want = "ok lo " + rng.find("lo")->numberText + " hi " + rng.find("hi")->numberText;
            if (reply != want) {
                std::string line = "MISMATCH at trace line ";
                line.append(std::to_string(record->line)).append(" (mapload, map ").append(map);
                line.append("): our RNG when the map began: ").append(reply).append("; the original's: ").append(want);
                Checks::Line(line);
                return 1;
            }
        }
        if (npcnowCount_ > 0) {
            const State boot = r.command("test.state");
            if (boot["npcnow_taken"] != npcnowCount_ || boot["npcnow_left"] != 0) {
                Checks::Line("MISMATCH at boot: the npcs read Now() " + std::to_string(boot["npcnow_taken"]) +
                             " time(s) with " + std::to_string(boot["npcnow_left"]) +
                             " reading(s) left; the original's npcs read it " + std::to_string(npcnowCount_) +
                             " times");
                return 1;
            }
        }
        return Records(server, r);
    }

    int Records(Server& server, Replay& r)
    {
        const bool withDbresults =
            std::any_of(records_.begin(), records_.end(), [](const Record& x) { return x.ev() == "dbresult"; });
        long long taken = 0;
        int failures = 0;
        int done = 0;
        std::optional<std::size_t> exitedAt;
        std::vector<std::pair<double, std::string>> pendingSql = SqlSteps(a_.trace, records_);
        std::size_t nextSql = 0;
        const std::set<std::string> skipped{"start", "timer", "mapload", "rng", "npcnow", "npctick"};
        for (std::size_t index = 0; index < records_.size(); ++index) {
            const Record& record = records_[index];
            const std::string ev = record.ev();
            if (!record.has("ev") || !record.has("tick") || skipped.count(ev) != 0) {
                continue;
            }
            const long long tick = record.integer("tick");
            if (a_.untilTick && tick > *a_.untilTick) {
                break;
            }
            // the oracle client's database changes, at their time on the trace's clock. The original's database
            // thread had long written what it had queued (a logout's save) when its client made them, hundreds of ms
            // later; ours may still be writing (a slow build: sanitizers), and a save that lands after the change
            // undoes it. So the thread comes to rest first.
            while (nextSql < pendingSql.size() && record.has("ms") && pendingSql[nextSql].first <= record.real("ms")) {
                r.settle();
                RunSql(db_, pendingSql[nextSql++].second);
            }
            try {
                if (start_ != nullptr && record.has("ms")) {
                    r.clock(record.real("ms"));
                }
                if (ev == "tick") {
                    if (record.has("rng")) {
                        // the state before the firing: a different number of random() calls shows at its tick
                        r.advance(tick - 1);
                        const State state = r.command("test.state");
                        const Json& rng = record.at("rng");
                        const long long lo = rng.find("lo")->number;
                        const long long hi = rng.find("hi")->number;
                        if (state["lo"] != lo || state["hi"] != hi) {
                            throw Mismatch("RNG state lo " + std::to_string(state["lo"]) + " hi " +
                                           std::to_string(state["hi"]) + " before firing " + std::to_string(tick) +
                                           ", the original's lo " + std::to_string(lo) + " hi " + std::to_string(hi) +
                                           " (" + std::to_string(state["draws"]) + " draw(s) since seed " +
                                           std::to_string(state["seed"]) + ")");
                        }
                    }
                    // the firing at the trace's time: Now() reads its ms while it runs, and its respawn checks read
                    // the original's own steps
                    if (const auto steps = npcSteps_.find(tick); steps != npcSteps_.end()) {
                        server.Command("test.npcclock " + steps->second, kReply);
                    }
                    r.advance(tick);
                    continue;
                }
                r.advance(tick);
                if (ev == "seed") {
                    // randomize() at the same point: every seed up to this one taken, none after it
                    ++taken;
                    const long long left = r.command("test.state")["seeds"];
                    if (left != seedCount_ - taken) {
                        throw Mismatch(std::to_string(seedCount_ - left) + " randomize() call(s) by tick " +
                                       std::to_string(tick) + ", the trace " + std::to_string(taken));
                    }
                } else if (ev == "connect") {
                    const int sock = static_cast<int>(record.integer("sock"));
                    r.connect(sock, record.has("addr") ? record.text("addr") : "127.0.0.1");
                    if (a_.keepGoing) {
                        Checks::Line("line " + std::to_string(record.line) + " connect " + std::to_string(sock) +
                                     " at tick " + std::to_string(tick) + ": " +
                                     std::to_string(r.command("test.state")["draws"]) + " draw(s) since the last seed");
                    }
                } else if (ev == "in") {
                    r.send(static_cast<int>(record.integer("sock")), FromHex(record.text("hex")));
                } else if (ev == "out" && record.integer("sock") < 0) {
                    // SendText on a socket already gone (rc -1): nothing reached any client
                } else if (ev == "out") {
                    if (!r.shuttingDown && IsShutdownBroadcast(record.text("hex"))) {
                        // the window's close: FormClose -> Server_Shutdown, at this point of the trace
                        const std::string reply = server.Command("shutdown", kReply);
                        if (!StartsWith(reply, "shutting down")) {
                            throw Mismatch("shutdown: " + reply);
                        }
                        r.shuttingDown = true;
                    }
                    r.expect(static_cast<int>(record.integer("sock")), FromHex(record.text("hex")), !withDbresults);
                } else if (ev == "dbresult") {
                    r.wait("held", 1, "dbresult");
                    r.state = r.command("test.db_release");
                } else if (ev == "disconnect") {
                    r.close(static_cast<int>(record.integer("sock")));
                }
            } catch (const std::exception& e) {
                const bool exited = dynamic_cast<const Exited*>(&e) != nullptr;
                if (!exited && dynamic_cast<const Mismatch*>(&e) == nullptr &&
                    dynamic_cast<const ConnectionError*>(&e) == nullptr &&
                    dynamic_cast<const TimeoutError*>(&e) == nullptr) {
                    throw;
                }
                if (r.shuttingDown && server.Exited()) {
                    exitedAt = index;
                    break;
                }
                const std::string where = "MISMATCH at trace line " + std::to_string(record.line) + " (" + ev +
                                          ", tick " + std::to_string(tick) + "): ";
                if (exited) {
                    Checks::Line(where + "the server ended (exit code " + std::to_string(server.Exited().value_or(-1)) +
                                 ") with no shutdown in the trace");
                    Checks::Line(LastLog(server));
                    return 1;
                }
                Checks::Line(where + e.what());
                Checks::Line("server state: " + r.command("test.state").text());
                Checks::Line(LastLog(server));
                ++failures;
                if (!a_.keepGoing || failures >= 20) {
                    return 1;
                }
                if (ev == "out") {
                    r.clearReceived(static_cast<int>(record.integer("sock"))); // diagnosis only: drop what came
                }
            }
            ++done;
        }
        if (r.shuttingDown) {
            return Ended(server, r, done, exitedAt);
        }
        return Finished(r, done, failures);
    }

    // After the shutdown: the original ended in Game_Tick (Application->Terminate) during the trace's last firing, and
    // sent nothing after the records already matched.
    int Ended(Server& server, Replay& r, int done, std::optional<std::size_t> exitedAt)
    {
        long long lastTick = 0;
        for (const Record& record : records_) {
            if (record.ev() == "tick") {
                lastTick = std::max(lastTick, record.integer("tick"));
            }
        }
        // the firing that calls Application->Terminate still answers its test.tick: the server then ends, so the last
        // firing that answered is the one it ended in
        std::optional<int> code;
        for (int i = 0; i < 100 && !(code = server.Exited()); ++i) {
            Sleep(Seconds(0.1));
        }
        if (!code) {
            Checks::Line("MISMATCH at the end: the server still runs after the trace's last firing " +
                         std::to_string(lastTick));
            Checks::Line("server state: " + r.command("test.state").text());
            Checks::Line(LastLog(server));
            return 1;
        }
        const long long ended = r.state["tick"];
        std::size_t later = 0;
        if (exitedAt) {
            for (std::size_t i = *exitedAt; i < records_.size(); ++i) {
                const std::string ev = records_[i].ev();
                later += ev == "out" || ev == "in" || ev == "dbresult" ? 1U : 0U;
            }
        }
        if (*code != 0 || ended != lastTick || later > 0) {
            Checks::Line("MISMATCH at the end: the server ended in firing " + std::to_string(ended) +
                         " with exit code " + std::to_string(*code) + "; the original in firing " +
                         std::to_string(lastTick) + " with 0; " + std::to_string(later) + " record(s) of traffic left");
            return 1;
        }
        const fs::path flushed = a_.trace.parent_path() / "cache_after_shutdown";
        if (fs::is_directory(flushed)) {
            const std::vector<std::string> differ = SameCache(a_.root, flushed);
            if (!differ.empty()) {
                Checks::Line("MISMATCH at the end: the cache files flushed at shutdown differ from the original's: " +
                             Joined(differ));
                return 1;
            }
        }
        const auto chat = ChatLogsDiffer(a_.root, a_.trace.parent_path());
        if (chat && !chat->empty()) {
            Checks::Line("MISMATCH at the end: chat log(s) differ from the original's: " + Joined(*chat));
            return 1;
        }
        Checks::Line("MATCH: " + std::to_string(done) +
                     " records, every server byte as the original sent it; shut down and ended in firing " +
                     std::to_string(ended) + " with exit code 0, as the original" +
                     (fs::is_directory(flushed) ? "; the flushed cache files equal the original's" : ""));
        return 0;
    }

    // No shutdown in the trace: the seeds all taken, and the status row and the chat logs as the original's.
    int Finished(Replay& r, int done, int failures)
    {
        const State state = r.command("test.state");
        if (failures > 0) {
            Checks::Line(std::to_string(failures) + " mismatch(es)");
            return 1;
        }
        if (state["seeds"] != 0) {
            Checks::Line("MISMATCH at the end: " + std::to_string(state["seeds"]) +
                         " seed(s) never taken (fewer randomize() calls than the trace)");
            return 1;
        }
        if (a_.statusTsv && !Status(r, *a_.statusTsv)) {
            return 1;
        }
        const auto chat = ChatLogsDiffer(a_.root, a_.trace.parent_path());
        if (chat && !chat->empty()) {
            Checks::Line("MISMATCH at the end: chat log(s) differ from the original's: " + Joined(*chat));
            return 1;
        }
        if (chat) {
            Checks::Line("the chat log files equal the original's");
        }
        Checks::Line("MATCH: " + std::to_string(done) + " records, tick " + std::to_string(state["tick"]) +
                     ", every server byte as the original sent it");
        return 0;
    }

    // The status row UpdateServerStatus wrote (T:Status_Tick), as the oracle's dump of endl_server at the end.
    bool Status(Replay& r, const fs::path& statusTsv)
    {
        const std::vector<std::string> lines = tools::SplitLines(tools::ReadFile(statusTsv));
        const auto fields = [](const std::string& line) {
            std::vector<std::string> out;
            for (std::size_t from = 0;;) {
                const std::size_t tab = line.find('\t', from);
                out.push_back(line.substr(from, tab == std::string::npos ? std::string::npos : tab - from));
                if (tab == std::string::npos) {
                    return out;
                }
                from = tab + 1;
            }
        };
        const std::vector<std::string> columns = fields(lines.at(0));
        const std::vector<std::string> want = fields(lines.at(1));
        r.settle();
        std::string select;
        for (const std::string& c : columns) {
            select += (select.empty() ? "" : ", ") + c;
        }
        std::vector<std::vector<std::string>> got;
        {
            Database database(db_, Database::Mode::ReadOnly);
            for (const Row& row : database.Rows("SELECT " + select + " FROM endl_server")) {
                std::vector<std::string> values;
                values.reserve(row.cells.size());
                for (const Cell& cell : row.cells) {
                    values.push_back(ValueText(cell));
                }
                got.push_back(std::move(values));
            }
        }
        if (got == std::vector<std::vector<std::string>>{want}) {
            Checks::Line("endl_server at the end equals the original's: " + TupleText(want));
            return true;
        }
        // The original's DB thread may not have applied its last writes when the oracle dumped the table
        // (SEMANTICS.md S-THREAD): then its row must be one of the rows we wrote (--sql-log keeps them).
        r.keepLog();
        const auto written = a_.sqlLog ? StatusWrites(a_.root / "data" / "replay_server.log")
                                       : std::vector<std::map<std::string, std::string>>{};
        std::map<std::string, std::string> original;
        for (std::size_t i = 0; i < columns.size() && i < want.size(); ++i) {
            original.emplace(columns[i], want[i]);
        }
        std::vector<std::size_t> hits;
        for (std::size_t n = 0; n < written.size(); ++n) {
            if (std::all_of(written[n].begin(), written[n].end(), [&](const auto& kv) {
                    const auto it = original.find(kv.first);
                    return it != original.end() && it->second == kv.second;
                })) {
                hits.push_back(n + 1);
            }
        }
        if (hits.empty()) {
            Checks::Line("MISMATCH at the end: endl_server " + ListText(got) + ", the original's " +
                         ListText(std::vector<std::vector<std::string>>{want}) +
                         (a_.sqlLog ? "" : " (--sql-log shows whether it is one of our earlier writes)"));
            return false;
        }
        Checks::Line("endl_server: the original's final row " + TupleText(want) + " is our status write " +
                     std::to_string(hits.back()) + " of " + std::to_string(written.size()) + "; ours at the end is " +
                     (got.empty() ? std::string("()") : TupleText(got[0])) +
                     " (its later writes were not in its table when it was dumped: S-THREAD)");
        return true;
    }

    const Options& a_;
    const std::vector<Record>& records_;
    fs::path db_;
    fs::path npcnowFile_;
    const Record* start_ = nullptr;
    std::vector<const Record*> maploads_;
    long long startOfDay_ = 0;
    long long beginDate_ = 0;
    long long seedCount_ = 0;
    long long npcnowCount_ = 0;
    std::map<long long, std::string> npcSteps_;
};

constexpr const char* kUsage =
    "usage: verity-flow replay --exe EXE --dbtool DBTOOL --root ROOT --trace RUN.jsonl [--cache DIR] "
    "[--status-tsv FILE] [--boot-ms MS] [--stamp-at begin|next] [--keep-going] [--until-tick N] [--sql-log]";

} // namespace

int ReplayFlow(const std::vector<std::string>& args)
{
    const Arguments a(args,
                      {"--exe", "--dbtool", "--root", "--trace", "--until-tick", "--stamp-at", "--cache",
                       "--status-tsv", "--boot-ms"},
                      {"--keep-going", "--sql-log"});
    if (a.help) {
        Checks::Line(kUsage);
        return 0;
    }
    Options o;
    o.exe = a.RequiredPath("--exe");
    o.dbtool = a.RequiredPath("--dbtool");
    o.root = a.RequiredPath("--root");
    o.trace = a.RequiredPath("--trace");
    o.keepGoing = a.Flag("--keep-going");
    o.sqlLog = a.Flag("--sql-log");
    o.stampAt = a.Value("--stamp-at", "next");
    if (o.stampAt != "begin" && o.stampAt != "next") {
        throw std::invalid_argument("--stamp-at takes begin or next, not " + o.stampAt);
    }
    if (const auto until = a.Value("--until-tick")) {
        o.untilTick = std::stoll(*until);
    }
    o.cache = a.Path("--cache");
    o.statusTsv = a.Path("--status-tsv");
    if (const auto boot = a.Value("--boot-ms")) {
        o.bootMs = std::stod(*boot);
    }
    static_assert(kForbiddenPort == 8078);
    const std::vector<Record> records = Load(o.trace);
    return Run(o, records)();
}

} // namespace verity::flows::replay
