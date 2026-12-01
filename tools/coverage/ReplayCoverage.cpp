#include "ReplayCoverage.h"

#include "verity/tools/EoNumber.h"
#include "verity/tools/EoPacket.h"
#include "verity/tools/Json.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace verity::coverage {

namespace fs = std::filesystem;
using tools::JsonValue;

namespace {

constexpr unsigned char kInit = 255; // the init packet's family and action
constexpr double kQueuedWithinMs = 300;

fs::path FeaturesFile()
{
    return fs::path("docs") / "server" / "FEATURES.md";
}

fs::path StatusFile()
{
    return fs::path("docs") / "server" / "features_status.tsv";
}

constexpr const char* kStatusHeader = "# key<TAB>status. Keys come from FEATURES.md. Missing key = untested.";

std::string AsciiLower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return text;
}

std::vector<std::string> Split(std::string_view text, char separator)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (std::size_t at = text.find(separator); at != std::string_view::npos; at = text.find(separator, start)) {
        parts.emplace_back(text.substr(start, at - start));
        start = at + 1;
    }
    parts.emplace_back(text.substr(start));
    return parts;
}

int HexDigit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// The bytes of a trace record's "hex": pairs of hex digits, blanks between pairs allowed.
std::string FromHex(const std::string& hex)
{
    std::string bytes;
    bytes.reserve(hex.size() / 2);
    for (std::size_t i = 0; i < hex.size();) {
        if (tools::IsBlank(static_cast<unsigned char>(hex[i]))) {
            ++i;
            continue;
        }
        const int high = HexDigit(hex[i]);
        const int low = i + 1 < hex.size() ? HexDigit(hex[i + 1]) : -1;
        if (high < 0 || low < 0) {
            throw std::runtime_error("not hex: " + hex.substr(i, 2));
        }
        bytes.push_back(static_cast<char>(high * 16 + low));
        i += 2;
    }
    return bytes;
}

// One trace line's record, with the line number in its errors.
struct Record {
    JsonValue json;
    std::size_t line = 0;

    const std::string* text(const char* key) const
    {
        const JsonValue* v = json.find(key);
        return v != nullptr && v->kind == JsonValue::Kind::String ? &v->text : nullptr;
    }
    bool is(const char* event) const
    {
        const std::string* ev = text("ev");
        return ev != nullptr && *ev == event;
    }
    const JsonValue& need(const char* key) const
    {
        const JsonValue* v = json.find(key);
        if (v == nullptr) {
            throw std::runtime_error("trace line " + std::to_string(line) + " has no \"" + key + "\"");
        }
        return *v;
    }
    std::int64_t socket() const
    {
        const JsonValue& v = need("sock");
        if (v.kind != JsonValue::Kind::Number || !v.integral) {
            throw std::runtime_error("trace line " + std::to_string(line) + ": \"sock\" is not a whole number");
        }
        return v.number;
    }
    double ms() const
    {
        const JsonValue& v = need("ms");
        if (v.kind != JsonValue::Kind::Number) {
            throw std::runtime_error("trace line " + std::to_string(line) + ": \"ms\" is not a number");
        }
        return v.real;
    }
};

std::vector<Record> ReadTrace(const std::string& text)
{
    std::vector<Record> records;
    std::size_t number = 0;
    for (const std::string& line : tools::SplitLines(text)) {
        ++number;
        try {
            records.push_back({tools::ParseJson(line, tools::JsonReading::Lenient()), number});
        } catch (const tools::JsonError& e) {
            throw std::runtime_error("trace line " + std::to_string(number) + ": " + e.what());
        }
        if (records.back().json.kind != JsonValue::Kind::Object) {
            throw std::runtime_error("trace line " + std::to_string(number) + " is not an object");
        }
    }
    return records;
}

std::string NameOf(const EnumNames& names, int value)
{
    const auto it = names.find(value);
    return it == names.end() ? std::string() : it->second;
}

// Whether a file in `folder` is named `head`, anything, then `tail` (a glob `head*tail`), with `digitAfterHead` a
// digit right after the head.
bool HasEntry(const fs::path& folder, const std::string& head, bool digitAfterHead, const std::string& tail)
{
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) {
        return false;
    }
    const std::size_t least = head.size() + (digitAfterHead ? 1 : 0) + tail.size();
    for (const fs::directory_entry& entry : fs::directory_iterator(folder)) {
        const std::u8string utf8 = entry.path().filename().u8string();
        const std::string name(utf8.begin(), utf8.end());
        if (name.size() >= least && name.compare(0, head.size(), head) == 0 &&
            name.compare(name.size() - tail.size(), tail.size(), tail) == 0 &&
            (!digitAfterHead || tools::IsDigit(static_cast<unsigned char>(name[head.size()])))) {
            return true;
        }
    }
    return false;
}

} // namespace

EnumNames ReadEnum(const std::string& header, const std::string& prefix)
{
    EnumNames names;
    for (std::size_t at = header.find(prefix); at != std::string::npos; at = header.find(prefix, at + 1)) {
        if (at > 0 && tools::IsIdentifierChar(static_cast<unsigned char>(header[at - 1]))) {
            continue;
        }
        std::size_t end = at + prefix.size();
        while (end < header.size() && tools::IsIdentifierChar(static_cast<unsigned char>(header[end]))) {
            ++end;
        }
        if (end == at + prefix.size() || header.compare(end, 3, " = ") != 0) {
            continue;
        }
        std::size_t digits = end + 3;
        while (digits < header.size() && tools::IsDigit(static_cast<unsigned char>(header[digits]))) {
            ++digits;
        }
        if (digits == end + 3) {
            continue;
        }
        names[std::stoi(header.substr(end + 3, digits - end - 3))] = header.substr(at, end - at);
    }
    return names;
}

std::vector<std::string> FeatureRows(const std::string& features)
{
    std::vector<std::string> rows;
    for (const std::string& line : tools::SplitLines(features)) {
        if (line.size() < 4 || line.compare(0, 2, "| ") != 0 ||
            std::string_view("HCDTL").find(line[2]) == std::string_view::npos || line[3] != ':') {
            continue;
        }
        const std::size_t pipe = line.find('|', 4);
        // `X:` then at least one character, then " |"
        if (pipe != std::string::npos && pipe >= 6 && line[pipe - 1] == ' ') {
            rows.push_back(line.substr(2, pipe - 3));
        }
    }
    return rows;
}

Statuses ReadStatuses(const std::string& tsv)
{
    Statuses statuses;
    std::size_t number = 0;
    for (const std::string& line : tools::SplitLines(tsv)) {
        ++number;
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) {
            throw std::runtime_error("features_status.tsv line " + std::to_string(number) + " has no tab");
        }
        statuses[line.substr(0, tab)] = line.substr(tab + 1);
    }
    return statuses;
}

std::string WriteStatuses(const Statuses& statuses)
{
    std::string out = std::string(kStatusHeader) + "\n";
    for (const auto& [key, status] : statuses) {
        out.append(key).append("\t").append(status).append("\n");
    }
    return out;
}

Names ReadNames(const fs::path& repo)
{
    const fs::path game = repo / "server" / "src" / "game";
    return {ReadEnum(tools::ReadFile(game / "Playercommand.h"), "OP_"),
            ReadEnum(tools::ReadFile(game / "Packets.h"), "AC_"),
            ReadEnum(tools::ReadFile(game / "Mysqltask.h"), "DbQueryType_")};
}

std::vector<ClientPacket> ClientPackets(const std::string& trace)
{
    std::vector<ClientPacket> packets;
    std::map<std::int64_t, int> multiples;
    for (const Record& r : ReadTrace(trace)) {
        if (r.is("connect")) {
            multiples.erase(r.socket()); // handles are reused: a new connection has new multiples
            continue;
        }
        const bool out = r.is("out");
        const std::string* hex = r.text("hex");
        if ((!out && !r.is("in")) || hex == nullptr) {
            continue;
        }
        const std::string raw = FromHex(*hex);
        for (std::size_t at = 0; raw.size() - at >= 2;) {
            const auto size = static_cast<std::size_t>(tools::DecodeEoNumber(std::string_view(raw).substr(at, 2)));
            const std::string packet = raw.substr(at + 2, size);
            at = std::min(raw.size(), at + 2 + size);
            const bool init = packet.size() >= 2 && static_cast<unsigned char>(packet[0]) == kInit &&
                              static_cast<unsigned char>(packet[1]) == kInit;
            const std::int64_t socket = r.socket();
            const auto known = multiples.find(socket);
            if (out && known == multiples.end() && init && packet.size() > 6) {
                multiples[socket] = static_cast<unsigned char>(packet[6]); // the client's multiple, from the reply
            } else if (!out && known != multiples.end() && !init) {
                const std::string plain = tools::DeinterleaveEo(known->second, tools::FlipEoBytes(packet));
                if (plain.size() >= 3) {
                    packets.push_back({static_cast<unsigned char>(plain[1]), static_cast<unsigned char>(plain[0]),
                                       plain.substr(3), socket, r.ms()});
                }
            }
        }
    }
    return packets;
}

const std::map<std::string, std::vector<std::string>>& SessionRows()
{
    static const std::map<std::string, std::vector<std::string>> rows{
        {"chest_door_board_jukebox", {"T:Door_Tick", "T:Chest_Tick"}},
        {"map_effects_arena", {"T:Effect_Tick", "T:Event_Tick"}},
        {"marriage_wedding", {"T:Wedding_Tick"}},
    };
    return rows;
}

std::set<std::string> Reached(const fs::path& trace, const std::vector<std::string>& rows, const Names& names)
{
    const std::string text = tools::ReadFile(trace);
    std::set<std::string> keys;
    std::map<std::int64_t, double> lastAction;
    for (const ClientPacket& p : ClientPackets(text)) {
        const std::string family = NameOf(names.families, p.family);
        const std::string action = NameOf(names.actions, p.action);
        if (family == "OP_MOVE" || family == "OP_ATTACK") {
            // an action within 300 ms of the socket's last one is queued, and Players::Tick runs it later
            const auto last = lastAction.find(p.socket);
            if (last != lastAction.end() && p.ms - last->second < kQueuedWithinMs) {
                keys.insert("T:Players_Tick");
            }
            lastAction[p.socket] = p.ms;
        }
        const std::string said = p.data.substr(0, p.data.find('\xff'));
        const std::string word =
            !said.empty() && (said[0] == '#' || said[0] == '$') ? AsciiLower(said.substr(0, said.find(' '))) : "";
        for (const std::string& key : rows) {
            if (key.rfind("H:", 0) == 0) {
                const std::size_t colon = key.find(':', 2);
                const std::string rowFamily = key.substr(2, colon == std::string::npos ? std::string::npos : colon - 2);
                if (colon == std::string::npos || rowFamily != family) {
                    continue;
                }
                const std::string rowActions = key.substr(colon + 1);
                const std::vector<std::string> listed = Split(rowActions, '+');
                if (rowActions == "(any)" || std::find(listed.begin(), listed.end(), action) != listed.end()) {
                    keys.insert(key);
                }
            } else if (key.rfind("C:", 0) == 0 && !word.empty()) {
                for (const std::string& command : Split(std::string_view(key).substr(2), '/')) {
                    if (AsciiLower(tools::StripBlanks(command)) == tools::Latin1ToUtf8(word)) {
                        keys.insert(key);
                        break;
                    }
                }
            }
        }
    }

    std::set<std::string> events;
    for (const Record& r : ReadTrace(text)) {
        if (const std::string* ev = r.text("ev")) {
            events.insert(*ev);
        }
        if (r.is("dbresult")) {
            const JsonValue* type = r.json.find("query_type");
            if (type != nullptr && type->kind == JsonValue::Kind::Number && type->integral) {
                const auto query = names.queries.find(static_cast<int>(type->number));
                if (query != names.queries.end() && query->first == type->number) {
                    keys.insert("D:" + query->second);
                }
            }
        } else if (r.is("tick") && r.json.find("rng") != nullptr) {
            events.insert("tick_rng");
        } else if (r.is("connect")) {
            const std::string* address = r.text("addr");
            if (address == nullptr || *address != "127.0.0.1") {
                events.insert("guarded_connect");
            }
        } else if (r.is("out") && r.text("hex") != nullptr) {
            const std::string raw = FromHex(*r.text("hex"));
            const std::string plain = tools::FlipEoBytes(raw.size() > 2 ? raw.substr(2) : std::string());
            std::string sorted = plain;
            std::sort(sorted.begin(), sorted.end(),
                      [](char a, char b) { return static_cast<unsigned char>(a) < static_cast<unsigned char>(b); });
            if (sorted == std::string{14, 35, 'r'}) {
                events.insert("shutdown"); // Server_Shutdown's SYSTEM/CLOSE "r": the window was closed
            }
        }
    }
    static const std::vector<std::pair<const char*, const char*>> kEventRows{
        {"mapload", "L:Startup"},   {"in", "L:Init"},        {"disconnect", "L:Disconnect"},
        {"tick_rng", "T:Npc_Tick"}, {"seed", "T:Game_Tick"}, {"guarded_connect", "T:Logins_Tick"},
        {"shutdown", "L:Shutdown"}};
    for (const auto& [event, key] : kEventRows) {
        if (events.count(event) != 0) {
            keys.insert(key);
        }
    }

    const fs::path run = trace.parent_path();
    for (const auto& [session, sessionRows] : SessionRows()) {
        if (HasEntry(run, "s", true, "_" + session + ".jsonl")) {
            keys.insert(sessionRows.begin(), sessionRows.end());
        }
    }
    // files the replay compares at the end: the chat logs, and (a run made with its own RefreshTime, replayed with
    // --status-tsv) the endl_server row
    if (HasEntry(run / "server_logs", "chat", false, ".log")) {
        keys.insert("L:ChatLog");
    }
    if (fs::is_regular_file(run / "server_logs" / "server.ini_used") &&
        fs::is_regular_file(run / "endl_server_at_end.tsv")) {
        keys.insert("T:Status_Tick");
    }

    std::set<std::string> reached;
    for (const std::string& row : rows) {
        if (keys.count(row) != 0) {
            reached.insert(row);
        }
    }
    return reached;
}

std::string Usage()
{
    return "usage: verity-replay-coverage [--oracle DIR] [--report] RUN [RUN ...]\n"
           "  --oracle DIR  the oracle-out folder, whose runs/<RUN>/full_trace.jsonl are read (default: oracle-out\n"
           "                next to the repository)\n"
           "  --report      print the rows each run adds, and the rows no run reaches; write nothing\n";
}

Options ParseOptions(const std::vector<std::string>& args, const fs::path& repo)
{
    Options options;
    options.oracle = repo.parent_path() / "oracle-out";
    bool positionalOnly = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (positionalOnly || arg.empty() || arg[0] != '-') {
            options.runs.push_back(arg);
        } else if (arg == "--") {
            positionalOnly = true;
        } else if (arg == "--report") {
            options.report = true;
        } else if (arg == "--help" || arg == "-h") {
            options.help = true;
        } else if (arg == "--oracle") {
            if (i + 1 == args.size()) {
                throw std::invalid_argument("--oracle needs a folder");
            }
            options.oracle = args[++i];
        } else if (arg.rfind("--oracle=", 0) == 0) {
            options.oracle = arg.substr(9);
        } else {
            throw std::invalid_argument("unknown argument " + arg);
        }
    }
    if (options.runs.empty() && !options.help) {
        throw std::invalid_argument("name at least one run");
    }
    return options;
}

std::string Cover(const Options& options, const fs::path& repo)
{
    const Names names = ReadNames(repo);
    const std::vector<std::string> rows = FeatureRows(tools::ReadFile(repo / FeaturesFile()));
    const fs::path statusFile = repo / StatusFile();
    Statuses statuses = fs::exists(statusFile) ? ReadStatuses(tools::ReadFile(statusFile)) : Statuses{};
    std::string out;
    for (const std::string& run : options.runs) {
        std::vector<std::string> added;
        for (const std::string& key : Reached(options.oracle / "runs" / run / "full_trace.jsonl", rows, names)) {
            if (statuses.count(key) == 0) {
                added.push_back(key); // in key order: Reached's set is sorted
            }
        }
        for (const std::string& key : added) {
            statuses[key] = "replay:" + run;
        }
        if (options.report) {
            out += run + ": +" + std::to_string(added.size()) + "\n";
            for (const std::string& key : added) {
                out += "  " + key + "\n";
            }
        }
    }
    if (options.report) {
        std::vector<std::string> left;
        for (const std::string& key : rows) {
            if (statuses.count(key) == 0) {
                left.push_back(key);
            }
        }
        out += "not reached: " + std::to_string(left.size()) + " of " + std::to_string(rows.size()) + "\n";
        for (const std::string& key : left) {
            out += "  " + key + "\n";
        }
        return out;
    }
    tools::WriteFile(statusFile, WriteStatuses(statuses));
    out += std::to_string(statuses.size()) + " of " + std::to_string(rows.size()) + " rows have a status\n";
    return out;
}

} // namespace verity::coverage
