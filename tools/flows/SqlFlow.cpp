#include "SqlFlow.h"

#include "Flow.h"
#include "Play.h"
#include "Walk.h"

#include "verity/tools/EoNumber.h"

#include <chrono>
#include <functional>
#include <map>

namespace verity::flows::sql {

namespace fs = std::filesystem;
using namespace verity::flows::walk;

namespace {

constexpr int OP_GUILD = 39;
constexpr int AC_REMOVE = 28;
constexpr int AC_RANK = 29;
constexpr int AC_OPEN = 13;
constexpr long long kGuildMaster = 46;   // Guild Bob, of map 108 (8, 2)
constexpr long long kGuildReplyBusy = 1; // GuildReply_Busy: Server_TickOncePerFiveSeconds refused it
constexpr Seconds kQuiet{1.5};
constexpr Seconds kWrite{30.0}; // how long a check waits for the database queue's write to show
// Four bytes at least: GUILD RANK drops a connection whose name is shorter (data under 9 bytes).
// x' OR ident_rank='5 is the one that kicks: the lookup then finds a member who is not the leader, and the UPDATE that
// follows, with the same text, kicks every rank-5 member of the guild.
const std::vector<std::string>& Payloads()
{
    static const std::vector<std::string> payloads = {
        "ab'c", "ab\\c", "ends\\", "x' OR '1'='1", "x' OR ident_rank='5", "x'; DROP TABLE endl_characters; --"};
    return payloads;
}

constexpr int OP_CHAT = 18;
constexpr long long kHighGameMaster = 4; // AdminLevel_HighGameMaster: the `$>` ban's level
constexpr int kInitBanned = 3;           // Server_BuildInitBanReply's reply code
// A hardware id (32 bytes at most: serial_h is CHAR(32)) that would end its literal and add a row of its own.
constexpr const char* kVictimHdid = "h'1\\'),(NOW(),1,'x','1.2.3.4'";

struct Options {
    fs::path exe;
    fs::path dbtool;
    fs::path root;
};

// Rows written past the table's insert trigger, which calls functions only the server registers: set aside for this
// one write and put back, as Place does for an update.
void Insert(const fs::path& db, const std::string& table, const std::vector<Columns>& rows)
{
    Database con(db, Database::Mode::ReadWrite);
    const std::string name = table + "_mysql_insert";
    const std::string trigger =
        con.Rows("SELECT sql FROM sqlite_master WHERE type = 'trigger' AND name = ?", {Value(name)})
            .at(0)
            .cells.at(0)
            .bytes;
    con.Script("BEGIN IMMEDIATE; DROP TRIGGER " + name);
    for (const Columns& row : rows) {
        std::string names;
        std::string marks;
        std::vector<Value> values;
        for (const auto& [column, value] : row) {
            names += (names.empty() ? "" : ", ") + column;
            marks += marks.empty() ? "?" : ", ?";
            values.push_back(value);
        }
        std::string insert = "INSERT INTO ";
        insert.append(table).append(" (").append(names).append(") VALUES (").append(marks).append(")");
        con.Rows(insert, values);
    }
    con.Script(trigger);
    con.Script("COMMIT");
}

std::string Text(const Cell& cell)
{
    return cell.type == Cell::Type::Integer ? std::to_string(cell.integer)
           : cell.type == Cell::Type::Null  ? std::string("None")
                                            : cell.bytes;
}

// Each character's guild and rank, by name.
using Members = std::map<std::string, std::pair<std::string, std::string>>;
Members MembersOf(const fs::path& db)
{
    Members out;
    for (const Row& row : Query(db, "SELECT name, ident_guild, ident_rank FROM endl_characters ORDER BY name")) {
        out[row.cells[0].bytes] = {Text(row.cells[1]), Text(row.cells[2])};
    }
    return out;
}

std::string Shown(const Members& members)
{
    std::string out;
    for (const auto& [name, row] : members) {
        out += (out.empty() ? "" : ", ") + name + ": " + row.first + " " + row.second;
    }
    return out;
}

std::string GuildOf(const Members& members, const std::string& name)
{
    const auto found = members.find(name);
    return found != members.end() ? found->second.first : std::string("?");
}

bool Is(const Members& members, const std::string& name, const std::string& guild, const std::string& rank)
{
    const auto found = members.find(name);
    return found != members.end() && found->second == std::pair{guild, rank};
}

// What `read()` gives once `done` holds of it: the database queue's writes land in their order, so a later write that
// shows means every earlier one has run. The last reading after `timeout` otherwise.
template <class Read, class Done> auto Written(Read&& read, Done&& done, Seconds timeout = kWrite)
{
    const auto end =
        std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(timeout);
    for (;;) {
        auto value = read();
        if (done(value) || std::chrono::steady_clock::now() >= end) {
            return value;
        }
        Sleep(Seconds(0.1));
    }
}

// A guild request, sent again when the server's once-in-five-seconds guard answers Busy.
std::vector<Packet> GuildRequest(Client& c, int action, const std::string& data)
{
    for (int i = 0; i < 4; ++i) {
        c.s.Send(OP_GUILD, action, data);
        std::vector<Packet> answers;
        for (Packet& p : c.Packets(kQuiet)) {
            if (p.family == OP_GUILD) {
                answers.push_back(std::move(p));
            }
        }
        bool busy = false;
        for (const Packet& p : answers) {
            busy = busy || (p.action == AC_RESULT && tools::DecodeEoNumber(p.data.substr(0, 2)) == kGuildReplyBusy);
        }
        if (!busy) {
            return answers;
        }
        Sleep(Seconds(5.0));
    }
    throw TimeoutError("the guild requests stayed busy");
}

void GuildText(const Options& o, Checks& check)
{
    const Columns leader{{"nav_map", Value(108LL)},
                         {"nav_x", Value(8LL)},
                         {"nav_y", Value(5LL)},
                         {"ident_guild", Value(std::string("TST"))},
                         {"ident_rank", Value(1LL)},
                         {"guild", Value(std::string("Testers"))},
                         {"rank", Value(std::string("Leader"))}};
    Game game = NewGame(o.exe, o.dbtool, o.root, "guild", {}, leader);
    Client& c = *game.client;
    c.s.answerPings = true; // the guild requests come at most once in five seconds: a session of a minute or more
    Finally(
        [&] {
            try {
                Insert(game.db, "endl_guilds",
                       {{{"tag", Value(std::string("TST"))},
                         {"name", Value(std::string("Testers"))},
                         {"description", Value(std::string())},
                         {"rank1", Value(std::string("Leader"))},
                         {"rank2", Value(std::string("Officer"))},
                         {"rank3", Value(std::string("Member"))}}});
                auto member = [](const char* name, const char* guild) {
                    return Columns{{"ident_account", Value(9LL)},
                                   {"name", Value(std::string(name))},
                                   {"ident_guild", Value(std::string(guild))},
                                   {"ident_rank", Value(5LL)}};
                };
                Insert(game.db, "endl_characters",
                       {member("bobby", "TST"), member("carla", "TST"), member("other", "OTH")});
                const Members before = MembersOf(game.db);
                const View view = c.Look();
                std::optional<long long> index;
                std::string npcs;
                for (const auto& [at, npc] : view.npcs) {
                    if (!index && npc.id == kGuildMaster) {
                        index = at;
                    }
                    npcs += (npcs.empty() ? "" : ", ") + std::to_string(at) + ": (" + std::to_string(npc.id) + ", " +
                            std::to_string(npc.x) + ", " + std::to_string(npc.y) + ")";
                }
                check(index.has_value(), "the guild master is in view ({" + npcs + "})");
                const std::vector<Packet> opened =
                    GuildRequest(c, AC_OPEN, tools::EncodeEoNumber(static_cast<std::uint64_t>(index.value_or(0)), 2));
                std::vector<long long> token;
                for (const Packet& p : opened) {
                    if (p.action == AC_OPEN) {
                        token.push_back(static_cast<long long>(tools::DecodeEoNumber(p.data.substr(0, 3))));
                    }
                }
                check(token.size() == 1,
                      "GUILD OPEN gives the session token (" + std::to_string(opened.size()) + " guild packet(s))");
                const std::string tokenBytes =
                    tools::EncodeEoNumber(static_cast<std::uint64_t>(token.empty() ? 0 : token.front()), 4);
                const std::string rank3 = tools::EncodeEoNumber(3, 1);
                for (const std::string& payload : Payloads()) {
                    GuildRequest(c, AC_REMOVE, tokenBytes + payload);
                    std::string ranked = tokenBytes;
                    ranked.append(rank3).append(payload);
                    GuildRequest(c, AC_RANK, ranked);
                }
                // A plain kick after them: once it shows, every write the payloads made has run (Written)
                GuildRequest(c, AC_REMOVE, tokenBytes + "bobby");
                Members kicked = Written([&] { return MembersOf(game.db); },
                                         [](const Members& m) { return GuildOf(m, "bobby") == "0"; });
                Members kickedOthers = kicked;
                Members beforeOthers = before;
                kickedOthers.erase("bobby");
                beforeOthers.erase("bobby");
                check(kickedOthers == beforeOthers,
                      "no kick or rank change with text that would end its literal (" + Shown(kicked) + ")");
                std::set<std::string> tables;
                for (const Row& row : Query(game.db, "SELECT name FROM sqlite_master WHERE type = 'table'")) {
                    tables.insert(row.cells[0].bytes);
                }
                check(tables.count("endl_characters") && tables.count("endl_guilds") && tables.count("endl_accounts"),
                      "every table is still there");
                GuildRequest(c, AC_RANK, tokenBytes + rank3 + "carla");
                const Members after = Written([&] { return MembersOf(game.db); },
                                              [](const Members& m) { return Is(m, "carla", "TST", "3"); });
                check(GuildOf(after, "bobby") == "0" && Is(after, "carla", "TST", "3") &&
                          Is(after, "other", "OTH", "5"),
                      "plain names as before: bobby kicked, carla ranked 3, the other guild untouched (" +
                          Shown(after) + ")");
            } catch (const ConnectionError& e) {
                check(false, std::string("the connection stays (ConnectionError: ") + e.what() + ")");
            } catch (const TimeoutError& e) {
                check(false, std::string("the connection stays (TimeoutError: ") + e.what() + ")");
            } catch (...) {
                Checks::Line(LastLog(*game.started.server));
                throw;
            }
        },
        [&] {
            game.started.server->Stop();
            Remove(game.db);
        });
}

struct Ban {
    long long permanent = 0;
    std::string executor;
    std::string ip;
    std::string serial;
    std::string reason;
    bool operator==(const Ban&) const = default;
};

std::vector<Ban> Bans(const fs::path& db)
{
    std::vector<Ban> out;
    for (const Row& row : Query(db, "SELECT permanent, executor, ipaddress, serial_h, reason FROM endl_banlist")) {
        out.push_back(
            {row.cells[0].integer, row.cells[1].bytes, row.cells[2].bytes, row.cells[3].bytes, row.cells[4].bytes});
    }
    return out;
}

void BanRow(const Options& o, Checks& check)
{
    Game game = NewGame(o.exe, o.dbtool, o.root, "ban", {}, {{"privilege", Value(kHighGameMaster)}});
    Finally(
        [&] {
            try {
                Session victim = Session::WebSocket("127.0.0.1", game.started.ws);
                victim.Init(kVictimHdid);
                account::Create(victim, "victimacc", "secret1");
                check(play::LoginCode(victim, "victimacc", "secret1") == LOGIN_OK, "the player to ban logs in");
                play::Enter(victim, play::NewCharacter(victim, "victim"));
                game.client->s.Send(OP_CHAT, AC_PUBLIC, "$> victim");
                const std::vector<Ban> rows =
                    Written([&] { return Bans(game.db); }, [](const std::vector<Ban>& b) { return !b.empty(); });
                std::string shown;
                for (const Ban& b : rows) {
                    shown += (shown.empty() ? "" : ", ") + std::to_string(b.permanent) + " " + b.executor + " " + b.ip +
                             " " + Hex(b.serial) + " " + b.reason;
                }
                check(rows == std::vector<Ban>{{1, "walkerban", "127.0.0.1", kVictimHdid, "perm-ban by HGM"}},
                      "the ban writes one row, with the hardware id as it was sent (" + shown + ")");
            } catch (const ConnectionError& e) {
                check(false, std::string("the ban runs (ConnectionError: ") + e.what() + ")");
            } catch (const TimeoutError& e) {
                check(false, std::string("the ban runs (TimeoutError: ") + e.what() + ")");
            } catch (...) {
                Checks::Line(LastLog(*game.started.server));
                throw;
            }
        },
        [&] { game.started.server->Stop(); });
    // A new server reads its bans from the list: the banned hardware id is refused at init.
    Finally(
        [&] {
            account::Started next = Start(o.exe, o.root, Utf8(game.db.filename()), {});
            Finally(
                [&] {
                    Session s = Session::WebSocket("127.0.0.1", next.ws);
                    const std::string reply = s.Hello(kVictimHdid);
                    check(reply.size() > 2 && static_cast<unsigned char>(reply[2]) == kInitBanned,
                          "the next server refuses that hardware id at init (" + Hex(reply) + ")");
                    s.Close();
                },
                [&] { next.server->Stop(); });
        },
        [&] { Remove(game.db); });
}

} // namespace

int SqlFlow(const std::vector<std::string>& args)
{
    const Arguments a(args, {"--exe", "--dbtool", "--root"}, {});
    if (a.help) {
        Checks::Line("usage: verity-flow sql --exe EXE --dbtool DBTOOL --root ROOT");
        return 0;
    }
    const Options o{a.RequiredPath("--exe"), a.RequiredPath("--dbtool"), a.RequiredPath("--root")};
    Checks check;
    GuildText(o, check);
    BanRow(o, check);
    const std::size_t failed = check.failures().size();
    Checks::Line("sql flow: " + (failed == 0 ? std::string("OK") : std::to_string(failed) + " check(s) failed"));
    return failed == 0 ? 0 : 1;
}

} // namespace verity::flows::sql
