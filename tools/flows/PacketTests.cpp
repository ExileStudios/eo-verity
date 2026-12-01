#include "PacketTests.h"

#include "EoClient.h"
#include "Flow.h"
#include "SeededRandom.h"
#include "Server.h"

#include "verity/tools/EoNumber.h"
#include "verity/tools/EoPacket.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <set>

namespace verity::flows::packets {

namespace fs = std::filesystem;

namespace {

// The server's packets differ from the expectation; the test fails with this.
class Mismatch : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

using Values = std::map<std::string, long long>;
using Key = std::pair<int, int>;      // family, action
inline constexpr Key kInit{255, 255}; // a socket's raw init reply

long long Num(std::string_view data, std::size_t from, std::size_t to)
{
    from = std::min(from, data.size());
    to = std::min(std::max(to, from), data.size());
    return static_cast<long long>(tools::DecodeEoNumber(data.substr(from, to - from)));
}

std::string Enc(long long value, int width)
{
    return tools::EncodeEoNumber(static_cast<std::uint64_t>(value), width);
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

// A template as the messages quote it.
std::string Quoted(const std::string& text)
{
    const char quote = text.find('\'') != std::string::npos && text.find('"') == std::string::npos ? '"' : '\'';
    std::string out(1, quote);
    for (const char ch : text) {
        if (ch == quote || ch == '\\') {
            out += '\\';
        }
        out += ch;
    }
    return out + quote;
}

std::vector<std::string> Tokens(const std::string& t)
{
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < t.size()) {
        if (t[i] == ' ') {
            ++i;
        } else if (t[i] == '\'') {
            const std::size_t end = t.find('\'', i + 1);
            if (end == std::string::npos) {
                throw Mismatch("an unclosed text in " + Quoted(t));
            }
            out.push_back(t.substr(i, end + 1 - i));
            i = end + 1;
        } else {
            const std::size_t end = std::min(t.find(' ', i), t.size());
            out.push_back(t.substr(i, end - i));
            i = end;
        }
    }
    return out;
}

// The bytes of a 'text' token: its characters as Latin-1.
std::string TextBytes(const std::string& token)
{
    bool unmappable = false;
    return tools::Utf8ToLatin1(token.substr(1, token.size() - 2), unmappable);
}

// A ${var:N} or <var:N> token's name and width.
std::pair<std::string, int> Variable(const std::string& token, std::size_t open)
{
    const std::string inner = token.substr(open, token.size() - open - 1);
    const std::size_t colon = inner.find(':');
    return {inner.substr(0, colon), std::stoi(inner.substr(colon + 1))};
}

long long ValueOf(const Values& values, const std::string& name)
{
    const auto it = values.find(name);
    if (it == values.end()) {
        throw Mismatch("no value " + name + " was captured");
    }
    return it->second;
}

std::string Build(const std::string& t, const Values& values)
{
    std::string data;
    for (const std::string& token : Tokens(t)) {
        if (token[0] == '\'') {
            data += TextBytes(token);
        } else if (token.rfind("${", 0) == 0) {
            const auto [name, width] = Variable(token, 2);
            data += Enc(ValueOf(values, name), width);
        } else {
            data += static_cast<char>(std::stoi(token, nullptr, 16));
        }
    }
    return data;
}

// Checks data against an expectation template; fills captured values.
void Match(const std::string& t, std::string_view data, Values& values)
{
    std::size_t pos = 0;
    for (const std::string& token : Tokens(t)) {
        if (token == ".." || token == "**") {
            return;
        }
        std::string want;
        if (token[0] == '\'') {
            want = TextBytes(token);
        } else if (token[0] == '<') {
            const auto [name, width] = Variable(token, 1);
            const auto n = static_cast<std::size_t>(width);
            if (pos + n > data.size()) {
                throw Mismatch("short packet: " + SpacedHex(data) + " for " + Quoted(t));
            }
            values[name] = Num(data, pos, pos + n);
            pos += n;
            continue;
        } else if (token == "??") {
            ++pos;
            continue;
        } else if (token.rfind("${", 0) == 0) {
            const auto [name, width] = Variable(token, 2);
            want = Enc(ValueOf(values, name), width);
        } else {
            want = std::string(1, static_cast<char>(std::stoi(token, nullptr, 16)));
        }
        if (data.substr(std::min(pos, data.size()), want.size()) != want) {
            throw Mismatch("at byte " + std::to_string(pos) + ": got " + SpacedHex(data) + ", expected " + Quoted(t));
        }
        pos += want.size();
    }
    if (pos != data.size()) {
        throw Mismatch(std::to_string(static_cast<long long>(data.size()) - static_cast<long long>(pos)) +
                       " extra byte(s): got " + SpacedHex(data) + ", expected " + Quoted(t));
    }
}

// The traced bytes as an expectation, keeping the test's masks (`??`, `<var>`, `..`) where it has them.
std::string TraceTemplate(const std::string& t, std::string_view traced)
{
    std::vector<std::string> out;
    std::size_t pos = 0;
    auto bytes = [&](std::size_t from, std::size_t to) {
        for (std::size_t i = from; i < std::min(to, traced.size()); ++i) {
            out.push_back(SpacedHex(traced.substr(i, 1)));
        }
    };
    bool rest = true;
    for (const std::string& token : Tokens(t)) {
        if (token == "..") {
            out.push_back("..");
            rest = false;
            break;
        }
        if (token == "**") {
            break; // the rest exactly as traced
        }
        if (token == "??") {
            out.push_back("??");
            ++pos;
        } else if (token[0] == '<' || token.rfind("${", 0) == 0) {
            out.push_back(token); // values of this run (session ids ...): the trace's own are of another run
            pos += static_cast<std::size_t>(Variable(token, token[0] == '<' ? 1 : 2).second);
        } else {
            const std::size_t n = token[0] == '\'' ? token.size() - 2 : 1;
            bytes(pos, pos + n);
            pos += n;
        }
    }
    if (rest) {
        bytes(pos, traced.size());
    }
    std::string text;
    for (const std::string& token : out) {
        text += (text.empty() ? "" : " ") + token;
    }
    return text;
}

bool SameValue(const Json& a, const Json* b)
{
    if (b == nullptr || a.kind != b->kind) {
        return false;
    }
    return a.kind == Json::Kind::Number ? a.numberText == b->numberText : a.text == b->text;
}

// The server packets of one oracle session, by family/action, in order. The oracle captures' format: a header line
// {"session": n, "name": ...}, then records {"ev": "connect" | "in" | "out" | "disconnect" | ..., "sock", "tick",
// "ms", "hex"} with the bytes as they crossed the wire. Each socket's first server packet is the raw init reply (kept
// under kInit); the later ones are decoded with the server multiple it announced.
class Trace {
public:
    Trace(const fs::path& path, const Json& session)
    {
        const std::string all = tools::ReadFile(path);
        std::vector<std::string> lines;
        for (std::size_t at = 0; at < all.size();) {
            const std::size_t end = std::min(all.find('\n', at), all.size());
            std::string line = all.substr(at, end - at);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            lines.push_back(std::move(line));
            at = end + 1;
        }
        const Json header = ParseJson(lines.at(0), tools::JsonReading::Lenient());
        if (!SameValue(session, header.find("session")) && !SameValue(session, header.find("name"))) {
            throw FlowError(Utf8(path) + ": not session " + ResultText(session));
        }
        std::map<std::string, int> multiples;
        for (std::size_t i = 1; i < lines.size(); ++i) {
            if (lines[i].empty()) {
                continue;
            }
            const Json record = ParseJson(lines[i], tools::JsonReading::Lenient());
            const Json* ev = record.find("ev");
            const Json* sock = record.find("sock");
            const std::string socket = sock != nullptr ? sock->numberText + sock->text : "";
            if (ev != nullptr && ev->text == "connect") {
                multiples.erase(socket);
            }
            if (ev == nullptr || ev->text != "out") {
                continue;
            }
            std::string raw = FromHex(record.find("hex")->text);
            while (!raw.empty()) {
                const auto size = static_cast<std::size_t>(Num(raw, 0, 2));
                const std::string packet = raw.substr(std::min<std::size_t>(2, raw.size()), size);
                raw = raw.substr(std::min(raw.size(), 2 + size));
                const auto known = multiples.find(socket);
                if (known == multiples.end()) {
                    multiples[socket] = static_cast<unsigned char>(packet.at(5));
                    packets_[kInit].push_back(packet);
                    continue;
                }
                const std::string plain = tools::DeinterleaveEo(known->second, tools::FlipEoBytes(packet));
                packets_[{static_cast<unsigned char>(plain.at(1)), static_cast<unsigned char>(plain.at(0))}].push_back(
                    plain.substr(2));
            }
        }
    }

    std::string Next(Key key)
    {
        const std::size_t k = taken_[key]++;
        const auto found = packets_.find(key);
        if (found == packets_.end() || k >= found->second.size()) {
            throw Mismatch("the trace has no packet #" + std::to_string(k + 1) + " of " + std::to_string(key.first) +
                           "/" + std::to_string(key.second));
        }
        return found->second[k];
    }

private:
    static std::string FromHex(const std::string& hex)
    {
        std::string out;
        for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
            out += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
        }
        return out;
    }

    std::map<Key, std::vector<std::string>> packets_;
    std::map<Key, std::size_t> taken_;
};

// data with each [offset, length] range (a negative offset counts from the end) set to zero.
std::string Masked(std::string data, const Json* masks)
{
    if (masks == nullptr) {
        return data;
    }
    const auto size = static_cast<long long>(data.size());
    for (const Json& mask : masks->items) {
        const long long offset = mask.items.at(0).number;
        const long long length = mask.items.at(1).number;
        const long long start = std::max(0LL, offset >= 0 ? offset : size + offset);
        for (long long i = start; i < std::min(size, start + length); ++i) {
            data[static_cast<std::size_t>(i)] = '\0';
        }
    }
    return data;
}

// What a test's checks compare: the run's captured values, and with a trace, the trace and its own captures.
struct Expectations {
    Values values;
    std::unique_ptr<Trace> trace;
    Values traceValues; // what the trace captured: its own session ids
};

// data against the expectation; with a trace, against the traced packet under the template's masks.
void Check(Expectations& e, const std::string& t, const std::string& received, Key key, const Json* masks)
{
    const std::string data = Masked(received, masks);
    if (!e.trace) {
        Match(t, data, e.values);
        return;
    }
    const std::string traced = Masked(e.trace->Next(key), masks);
    Match(t, traced, e.traceValues); // the trace bears the derived expectation out
    Match(TraceTemplate(t, traced), data, e.values);
}

bool Truthy(const Json* value)
{
    if (value == nullptr) {
        return false;
    }
    switch (value->kind) {
    case Json::Kind::Bool:
        return value->boolean;
    case Json::Kind::Array:
        return !value->items.empty();
    case Json::Kind::Number:
        return value->real != 0;
    case Json::Kind::String:
        return !value->text.empty();
    case Json::Kind::Object:
        return !value->members.empty();
    case Json::Kind::Null:
        break;
    }
    return false;
}

Seconds SecondsOf(const Json& step, const std::string& key, double fallback)
{
    const Json* value = step.find(key);
    return Seconds(value != nullptr ? value->real : fallback);
}

std::string Text(const Json& step, const std::string& key)
{
    const Json* value = step.find(key);
    if (value == nullptr || value->kind != Json::Kind::String) {
        throw FlowError("a step without its \"" + key + "\"");
    }
    return value->text;
}

std::uint64_t NameSeed(const std::string& name)
{
    std::uint64_t hash = 1469598103934665603ULL; // FNV-1a
    for (const char ch : name) {
        hash = (hash ^ static_cast<unsigned char>(ch)) * 1099511628211ULL;
    }
    return hash;
}

struct Options {
    fs::path exe;
    fs::path dbtool;
    fs::path root;
    fs::path oracle;
};

// The test's result line after its name ("derived, ..." or "SKIP: ..."); throws Mismatch when it fails.
std::string RunTest(const Options& o, const fs::path& path)
{
    const Json test = ParseJson(tools::ReadFile(path), tools::JsonReading::Lenient());
    Expectations e;
    if (const Json* provenance = test.find("provenance");
        provenance != nullptr && provenance->kind == Json::Kind::Object) {
        const fs::path tracePath = o.oracle / PathOf(provenance->find("trace")->text);
        if (!fs::exists(tracePath)) {
            return "SKIP: the trace " + Utf8(tracePath) + " is not here (--oracle)";
        }
        e.trace = std::make_unique<Trace>(tracePath, *provenance->find("session"));
    }
    // A forwarded address and hardware id per connection, drawn from the test's name: the same on every run.
    SeededRandom rng(NameSeed(Utf8(path.filename())));
    const fs::path db = o.root / "data" / "packet_test.sqlite";
    Remove(db);
    Dbtool(o.dbtool, {"init", Utf8(db)});
    std::set<int> taken;
    const int tcp = FreePort(taken);
    const int ws = FreePort(taken);
    std::map<std::string, std::string> env{
        {"VERITY_NETWORK_TCP_BIND", "127.0.0.1"},         {"VERITY_NETWORK_WS_BIND", "127.0.0.1"},
        {"VERITY_NETWORK_TCP_PORT", std::to_string(tcp)}, {"VERITY_NETWORK_WS_PORT", std::to_string(ws)},
        {"VERITY_NETWORK_TRUSTED_PROXIES", "127.0.0.1"},  {"VERITY_DATABASE_SQLITE_PATH", "data/packet_test.sqlite"},
    };
    if (const Json* more = test.find("env")) {
        for (const auto& [name, value] : more->members) {
            env[name] = value.text;
        }
    }
    Server server(o.exe, o.root, env);
    std::map<std::string, Session> sessions;
    std::string result;
    Finally(
        [&] {
            if (!server.WaitForListening()) {
                // its log on stderr, the result line on stdout
                server.Drain();
                const std::optional<int> code = server.Exited();
                std::string text = Utf8(path.stem()) + ": the server's log (exit " +
                                   (code ? std::to_string(*code) : std::string("none yet")) + "):\n";
                for (const std::string& line : server.log()) {
                    text += "  " + line + "\n";
                }
                std::fwrite(text.data(), 1, text.size(), stderr);
                throw Mismatch("server did not start");
            }
            const Json* stepsValue = test.find("steps");
            const std::vector<Json> steps = stepsValue ? stepsValue->items : std::vector<Json>{};
            Packet request; // a send an "again" expect makes
            auto session = [&](const std::string& name) -> Session& {
                const auto it = sessions.find(name);
                if (it == sessions.end()) {
                    throw FlowError("no connection " + name);
                }
                return it->second;
            };
            for (std::size_t i = 0; i < steps.size(); ++i) {
                const Json& step = steps[i];
                if (step.find("connect")) {
                    std::string address;
                    if (const Json* given = step.find("address"); Truthy(given)) {
                        address = given->text;
                    } else {
                        const long long a = rng.Between(0, 256);
                        const long long b = rng.Between(0, 256);
                        const long long c = rng.Between(1, 255);
                        address = "10." + std::to_string(a) + "." + std::to_string(b) + "." + std::to_string(c);
                    }
                    Session s = Session::WebSocket("127.0.0.1", ws, "/", {{"X-Forwarded-For", address}});
                    Version version = kVersion0028;
                    if (const Json* given = step.find("version")) {
                        for (std::size_t k = 0; k < 3; ++k) {
                            version[k] = static_cast<int>(given->items.at(k).number);
                        }
                    }
                    const std::string reply = s.Hello(std::to_string(rng.Between(1000000000LL, 4000000001LL)), version);
                    const Json* init = step.find("init_reply");
                    Check(e, init ? init->text : "ff ff 02 ..", reply, kInit, step.find("mask"));
                    if (reply.size() > 2 && reply[2] == 2) {
                        s.Accept(reply);
                    }
                    sessions.insert_or_assign(Text(step, "connect"), std::move(s));
                } else if (const Json* account = step.find("account")) {
                    const std::string& name = account->items.at(0).text;
                    const std::string& password = account->items.at(1).text;
                    Session& s = session(Text(step, "on"));
                    const std::string checked = s.Request(OP_ACCOUNT, AC_REQUEST, name);
                    if (checked.size() >= 2 && checked.compare(checked.size() - 2, 2, "NO") == 0) {
                        throw Mismatch("account " + name + ": the name check says " + SpacedHex(checked));
                    }
                    const std::string form =
                        Enc(Num(checked, 0, 2), 2) + static_cast<char>(kBreak) +
                        Fields({name, password, "Real Name", "Location", "mail@example.com", "serialc", "serialh"});
                    Sleep(kCreateCooldown); // the check's cooldown (account::Create)
                    RequestOptions options;
                    options.reply = std::pair{OP_ACCOUNT, AC_RESULT};
                    const std::string created = s.Request(OP_ACCOUNT, AC_NEW, form, options);
                    if (Num(created, 0, 2) != ACCOUNT_CREATED) {
                        throw Mismatch("account " + name + ": the create says " + SpacedHex(created));
                    }
                } else if (step.find("send")) {
                    const Json& packet = *step.find("packet");
                    request = {static_cast<int>(packet.items.at(0).number), static_cast<int>(packet.items.at(1).number),
                               Build(packet.items.at(2).text, e.values)};
                    const bool following =
                        i + 1 < steps.size() && steps[i + 1].find("expect") && Truthy(steps[i + 1].find("again"));
                    if (!following) {
                        session(Text(step, "send")).Send(request.family, request.action, request.data);
                    }
                } else if (step.find("expect")) {
                    const Json& packet = *step.find("packet");
                    const Key key{static_cast<int>(packet.items.at(0).number),
                                  static_cast<int>(packet.items.at(1).number)};
                    Session& s = session(Text(step, "expect"));
                    std::string data;
                    if (const Json* again = step.find("again"); Truthy(again)) {
                        RequestOptions options;
                        options.reply = key;
                        if (again->kind == Json::Kind::Array) {
                            for (const Json& prefix : again->items) {
                                options.againOn.push_back(Build(prefix.text, e.values));
                            }
                        }
                        options.timeout = SecondsOf(step, "timeout", kRequestTotal.count());
                        data = s.Request(request.family, request.action, request.data, options);
                    } else {
                        data = s.Expect(key.first, key.second, SecondsOf(step, "timeout", 10));
                    }
                    Check(e, packet.items.at(2).text, data, key, step.find("mask"));
                } else if (step.find("silence")) {
                    std::optional<Packet> heard;
                    try {
                        heard = session(Text(step, "silence")).Recv(SecondsOf(step, "seconds", 1));
                    } catch (const TimeoutError&) {
                        heard = std::nullopt; // silence: what the step expects
                    }
                    if (heard.has_value()) {
                        throw Mismatch("unexpected " + std::to_string(heard->family) + "/" +
                                       std::to_string(heard->action) + ": " + SpacedHex(heard->data));
                    }
                } else if (step.find("closed")) {
                    const std::string name = Text(step, "closed");
                    try {
                        // what comes before the close is read past: a refused init gave no multiples to read it with
                        session(name).WaitClosed(SecondsOf(step, "seconds", 5));
                    } catch (const TimeoutError&) {
                        throw Mismatch("connection " + name + " still open");
                    }
                } else if (step.find("sleep")) {
                    Sleep(SecondsOf(step, "sleep", 0));
                }
            }
            result = e.trace ? "trace-confirmed" : "derived, not yet trace-confirmed";
        },
        [&] {
            for (auto& [name, s] : sessions) {
                s.Close();
            }
            server.Stop();
            Remove(db);
        });
    return result;
}

} // namespace

int PacketTests(const std::vector<std::string>& args)
{
    std::vector<std::string> options;
    std::vector<fs::path> tests;
    const std::set<std::string> valued{"--exe", "--dbtool", "--root", "--oracle"};
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg.rfind('-', 0) != 0) {
            tests.push_back(PathOf(arg));
            continue;
        }
        options.push_back(arg);
        if (valued.count(arg) != 0 && i + 1 < args.size()) {
            options.push_back(args[++i]);
        }
    }
    const Arguments a(options, valued, {});
    if (a.help) {
        Checks::Line("usage: verity-flow packets --exe EXE --dbtool DBTOOL --root ROOT [--oracle DIR] [TEST.json ...]");
        return 0;
    }
    const fs::path repo = fs::current_path();
    const Options o{a.RequiredPath("--exe"), a.RequiredPath("--dbtool"), a.RequiredPath("--root"),
                    a.Path("--oracle").value_or(repo.parent_path() / "oracle-out")};
    if (tests.empty()) {
        for (const auto& entry : fs::directory_iterator(repo / "tests" / "server" / "packets")) {
            if (entry.path().extension() == ".json") {
                tests.push_back(entry.path());
            }
        }
        std::sort(tests.begin(), tests.end());
    }
    int failures = 0;
    for (const fs::path& path : tests) {
        const std::string name = Utf8(path.stem());
        try {
            const std::string status = RunTest(o, path);
            std::string line;
            if (status.rfind("SKIP:", 0) == 0) {
                line.append("SKIP ").append(name).append(status.substr(4));
            } else {
                line.append("PASS ").append(name).append(" (").append(status).append(")");
            }
            Checks::Line(line);
        } catch (const Mismatch& m) {
            ++failures;
            Checks::Line("FAIL " + name + ": " + m.what());
        }
    }
    return failures == 0 ? 0 : 1;
}

} // namespace verity::flows::packets
