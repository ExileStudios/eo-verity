#include "Walk.h"

#include "Flow.h"
#include "Play.h"

#include "verity/tools/EoNumber.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <thread>

namespace verity::flows::walk {

namespace fs = std::filesystem;
using SteadyClock = std::chrono::steady_clock;

namespace {

long long Number(std::string_view data, std::size_t at, std::size_t width)
{
    return static_cast<long long>(tools::DecodeEoNumber(data.substr(at, width)));
}

std::string Encoded(long long value, int width)
{
    return tools::EncodeEoNumber(static_cast<std::uint64_t>(value), width);
}

// A map file's number: its bytes with a 0 read as 254, the original's way.
long long EmfNumber(std::string data)
{
    for (char& b : data) {
        if (b == '\0') {
            b = '\xFE';
        }
    }
    return static_cast<long long>(tools::DecodeEoNumber(data));
}

void UpdateWithoutTrigger(const fs::path& db, const std::string& table, const std::string& trigger,
                          const Columns& columns, const std::string& key, const Value& keyValue)
{
    Database con(db, Database::Mode::ReadWrite);
    const std::vector<Row> found =
        con.Rows("SELECT sql FROM sqlite_master WHERE type = 'trigger' AND name = ?", {Value(trigger)});
    if (found.empty()) {
        throw FlowError(Utf8(db) + " has no trigger " + trigger);
    }
    const std::string sql = found.front().cells.at(0).bytes;
    std::string assignments;
    std::vector<Value> values;
    for (const auto& [column, value] : columns) {
        assignments += (assignments.empty() ? "" : ", ") + column + " = ?";
        values.push_back(value);
    }
    values.push_back(keyValue);
    con.Script("BEGIN IMMEDIATE; DROP TRIGGER " + trigger);
    con.Rows("UPDATE " + table + " SET " + assignments + " WHERE " + key + " = ?", values);
    con.Script(sql);
    con.Script("COMMIT");
}

} // namespace

Columns Fighter()
{
    return {{"stat_constitution", Value(400LL)}, {"hp_now", Value(500LL)}};
}

const Npc* View::Find(long long index) const
{
    for (const auto& [at, npc] : npcs) {
        if (at == index) {
            return &npc;
        }
    }
    return nullptr;
}

View ParseRefresh(std::string_view data, std::string_view name)
{
    const long long count = Number(data, 0, 1);
    std::size_t pos = 2;
    std::optional<std::pair<long long, long long>> own;
    for (long long i = 0; i < count; ++i) {
        const std::size_t end = data.find(static_cast<char>(kBreak), pos);
        if (end == std::string_view::npos) {
            throw FlowError("a refresh with a player cut short");
        }
        const std::string_view player = data.substr(pos, end - pos);
        pos = end + 1;
        if (player == name) {
            own = std::pair{Number(data, pos + 4, 2), Number(data, pos + 6, 2)};
        }
        pos += 47;
    }
    View view;
    while (data.at(pos) != static_cast<char>(kBreak)) {
        const long long index = Number(data, pos, 1);
        const Npc npc{Number(data, pos + 1, 2), Number(data, pos + 3, 1), Number(data, pos + 4, 1)};
        bool known = false;
        for (auto& [at, old] : view.npcs) {
            if (at == index) {
                old = npc;
                known = true;
            }
        }
        if (!known) {
            view.npcs.emplace_back(index, npc);
        }
        pos += 6;
    }
    if (!own) {
        throw FlowError("the refresh does not list " + std::string(name) + ": it has left the map (died, or warped)");
    }
    view.x = own->first;
    view.y = own->second;
    return view;
}

std::array<long long, 3> SlowSpawn(const fs::path& maps)
{
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(maps)) {
        if (entry.path().extension() == ".emf") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& path : files) {
        const std::string all = tools::ReadFile(path);
        const std::string body = all.size() > 46 ? all.substr(46) : std::string();
        const long long spawns = EmfNumber(body.substr(0, 1));
        for (long long i = 0; i < spawns; ++i) {
            const std::string spawn = body.substr(static_cast<std::size_t>(1 + 8 * i), 8);
            const long long x = EmfNumber(spawn.substr(0, 1));
            const long long y = EmfNumber(spawn.substr(1, 1));
            const long long kind = EmfNumber(spawn.substr(4, 1));
            const long long amount = EmfNumber(spawn.substr(7, 1));
            if (kind >= kSlowSpawnKind && amount == 1 && x > 0) {
                return {std::stoll(Utf8(path.stem())), x, y};
            }
        }
    }
    throw FlowError("no map in " + Utf8(maps) + " has a spawn of kind " + std::to_string(kSlowSpawnKind) + " or more");
}

void Place(const fs::path& db, long long character, const Columns& columns)
{
    UpdateWithoutTrigger(db, "endl_characters", "endl_characters_mysql_update", columns, "ident", Value(character));
}

void SetAccount(const fs::path& db, const std::string& account, const Columns& columns)
{
    UpdateWithoutTrigger(db, "endl_accounts", "endl_accounts_mysql_update", columns, "account", Value(account));
}

std::string Client::Tick()
{
    if (last_) {
        const auto wait = *last_ + std::chrono::duration_cast<SteadyClock::duration>(kActionGap) - SteadyClock::now();
        if (wait > SteadyClock::duration::zero()) {
            std::this_thread::sleep_for(wait);
        }
    }
    last_ = SteadyClock::now();
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &seconds);
#else
    localtime_r(&seconds, &local);
#endif
    const auto micros =
        std::chrono::duration_cast<std::chrono::microseconds>(now - std::chrono::system_clock::from_time_t(seconds))
            .count();
    const long long hundredths =
        (static_cast<long long>(local.tm_hour) * 3600 + static_cast<long long>(local.tm_min) * 60 + local.tm_sec) *
            100 +
        micros / 10000;
    return Encoded(hundredths, 3);
}

std::vector<Packet> Client::Packets(Seconds seconds)
{
    std::vector<Packet> out;
    const auto end = SteadyClock::now() + std::chrono::duration_cast<SteadyClock::duration>(seconds);
    while (SteadyClock::now() < end) {
        const Seconds left = std::chrono::duration_cast<Seconds>(end - SteadyClock::now());
        try {
            out.push_back(s.Recv(std::max(Seconds(0.05), left)));
        } catch (const TimeoutError&) {
            break;
        }
    }
    return out;
}

View Client::Look()
{
    Packets(Seconds(0.2));                                                     // what was still on its way
    s.Send(OP_REFRESH, AC_REQUEST, std::string(1, static_cast<char>(kBreak))); // RequestRefresh's one byte
    View view = ParseRefresh(s.Expect(OP_REFRESH, AC_RESULT), name);
    last_ = SteadyClock::now();
    return view;
}

std::vector<Packet> Client::Step(int direction, long long x, long long y)
{
    const auto [dx, dy] = kSteps.at(static_cast<std::size_t>(direction));
    std::string data(1, static_cast<char>(direction + 1));
    data += Tick();
    data += Encoded(x + dx, 1) + Encoded(y + dy, 1);
    s.Send(OP_MOVE, AC_SET, data);
    return Packets(kAnswer);
}

std::vector<Packet> Client::Swing(int direction)
{
    std::string data(1, static_cast<char>(direction + 1));
    data += Tick();
    s.Send(OP_ATTACK, AC_DO, data);
    return Packets(kAnswer);
}

std::optional<std::pair<int, long long>> Beside(const View& view, const std::optional<std::set<long long>>& ids)
{
    for (const auto& [index, npc] : view.npcs) {
        if (ids && ids->count(npc.id) == 0) {
            continue;
        }
        for (int direction = 0; direction < 4; ++direction) {
            const auto [dx, dy] = kSteps[static_cast<std::size_t>(direction)];
            if (view.x + dx == npc.x && view.y + dy == npc.y) {
                return std::pair{direction, index};
            }
        }
    }
    return std::nullopt;
}

void Towards(Client& c, const View& view, const std::optional<std::set<long long>>& ids)
{
    std::optional<std::pair<long long, long long>> nearest;
    long long best = 0;
    for (const auto& [index, npc] : view.npcs) {
        if (ids && ids->count(npc.id) == 0) {
            continue;
        }
        const long long distance = std::llabs(npc.x - view.x) + std::llabs(npc.y - view.y);
        if (!nearest || distance < best) {
            nearest = std::pair{npc.x, npc.y};
            best = distance;
        }
    }
    if (!nearest) {
        c.Packets(kActionGap);
        return;
    }
    const auto [x, y] = *nearest;
    int direction = 0;
    if (std::llabs(x - view.x) >= std::llabs(y - view.y)) {
        direction = x > view.x ? 3 : 1;
    } else {
        direction = y > view.y ? 0 : 2;
    }
    const auto [dx, dy] = kSteps[static_cast<std::size_t>(direction)];
    for (const auto& [index, npc] : view.npcs) {
        if (npc.x == view.x + dx && npc.y == view.y + dy) {
            return;
        }
    }
    c.Step(direction, view.x, view.y);
}

std::vector<std::string> Has(const std::vector<Packet>& packets, int family, const std::vector<int>& actions)
{
    std::vector<std::string> out;
    for (const Packet& p : packets) {
        if (p.family == family && std::find(actions.begin(), actions.end(), p.action) != actions.end()) {
            out.push_back(p.data);
        }
    }
    return out;
}

std::vector<std::pair<long long, long long>> NpcMoves(const std::vector<Packet>& packets, long long index)
{
    std::vector<std::pair<long long, long long>> tiles;
    for (const std::string& data : Has(packets, OP_NPC, {AC_SET})) {
        const std::string moves = data.substr(0, data.find(static_cast<char>(kBreak)));
        for (std::size_t at = 0; at + 3 < moves.size(); at += 4) {
            if (Number(moves, at, 1) == index) {
                tiles.emplace_back(Number(moves, at + 1, 1), Number(moves, at + 2, 1));
            }
        }
    }
    return tiles;
}

account::Started Start(const fs::path& exe, const fs::path& root, const std::string& dbName,
                       const std::map<std::string, std::string>& env)
{
    return account::Start(exe, root, dbName, "legacy", env);
}

Client Join(int ws, const fs::path& db, const std::string& label, const Columns& columns, Version version)
{
    const std::string account = "walk" + label;
    const std::string name = "walker" + label;
    Session s = Session::WebSocket("127.0.0.1", ws);
    s.Init(kHdid, version);
    s.answerPings = true; // the join may outlast two pings (kSilence), which the server would remove it for
    account::Create(s, account, "secret1");
    if (play::LoginCode(s, account, "secret1") != LOGIN_OK) {
        throw FlowError("login " + account + " failed");
    }
    const long long character = play::NewCharacter(s, name);
    // The login reads the account's characters, so the new place is written between two logins.
    s.Close();
    Place(db, character, columns);
    Session again = Session::WebSocket("127.0.0.1", ws);
    again.Init(kHdid, version);
    again.answerPings = true;
    if (play::LoginCode(again, account, "secret1", false, true) != LOGIN_OK) {
        throw FlowError("second login " + account + " failed");
    }
    play::Enter(again, character);
    Client c(std::move(again), name);
    c.Packets(Seconds(1.0)); // the welcome's packets; entering counts as an action (last_action_tick)
    return c;
}

Game NewGame(const fs::path& exe, const fs::path& dbtool, const fs::path& root, const std::string& label,
             const std::map<std::string, std::string>& env, const Columns& columns, Version version)
{
    Game game;
    const std::string dbName = "walk_flow_" + label + ".sqlite";
    game.db = root / "data" / dbName;
    Remove(game.db);
    Dbtool(dbtool, {"init", Utf8(game.db)});
    game.started = Start(exe, root, dbName, env);
    try {
        game.client = std::make_unique<Client>(Join(game.started.ws, game.db, label, columns, version));
    } catch (...) {
        game.started.server->Stop();
        throw;
    }
    return game;
}

std::string LastLog(Server& server)
{
    server.Drain();
    const auto& log = server.log();
    std::string text = "server log (last lines):";
    for (std::size_t i = log.size() > 25 ? log.size() - 25 : 0; i < log.size(); ++i) {
        text += "\n  " + log[i];
    }
    return text;
}

} // namespace verity::flows::walk
