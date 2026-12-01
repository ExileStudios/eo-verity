#include "ListenersFlow.h"

#include "EoClient.h"
#include "Flow.h"
#include "Net.h"
#include "Server.h"
#include "Sqlite.h"

#include "verity/tools/Text.h"

#include <algorithm>

namespace verity::flows::listeners {

namespace fs = std::filesystem;
using SteadyClock = std::chrono::steady_clock;

namespace {

// The init packet a 0.0.28 client sends (its numbers as the client writes them: each base-253 digit plus one, no
// padding), framed by its length.
std::string InitPacket()
{
    auto number = [](long long value, int width) {
        std::string out;
        for (int i = 0; i < width; ++i) {
            out += static_cast<char>(value % 253 + 1);
            value /= 253;
        }
        return out;
    };
    const std::string hdid = "1234567890";
    const std::string payload = std::string("\xff\xff", 2) + number(12345, 3) + std::string("\x01\x01\x1d\x71", 4) +
                                static_cast<char>(hdid.size() + 1) + hdid;
    return number(static_cast<long long>(payload.size()), 2) + payload;
}

// What comes within `wait`, ending at the first pause once something came, or when the peer closes.
std::string ReadSome(Socket& s, Seconds wait = Seconds(2.0))
{
    std::string data;
    const auto end = SteadyClock::now() + std::chrono::duration_cast<SteadyClock::duration>(wait);
    while (SteadyClock::now() < end) {
        std::string chunk;
        try {
            chunk = s.Receive(4096, Seconds(0.2));
        } catch (const ConnectionError&) {
            break;
        }
        if (chunk.empty()) {
            if (!data.empty()) {
                break;
            }
            continue;
        }
        data += chunk;
    }
    return data;
}

std::string TcpInit(int port)
{
    Socket s = Socket::Connect("127.0.0.1", port, Seconds(3));
    s.SendAll(InitPacket());
    return ReadSome(s);
}

// The init reply over a WebSocket on `path`: "HTTP <status line>" when the upgrade is refused, "FRAME <bytes>" when
// the reply is no binary frame.
std::string WsInit(int port, const std::string& path)
{
    Socket s = Socket::Connect("127.0.0.1", port, Seconds(3));
    s.SendAll("GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
              "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + Base64(RandomBytes(16)) +
              "\r\nSec-WebSocket-Version: 13\r\n\r\n");
    std::string head;
    while (head.find("\r\n\r\n") == std::string::npos) {
        std::string chunk;
        try {
            chunk = s.Receive(1, Seconds(3));
        } catch (const ConnectionError&) {
            break;
        }
        if (chunk.empty()) {
            break;
        }
        head += chunk;
    }
    const std::string status = head.substr(0, head.find("\r\n"));
    if (status.find(" 101 ") == std::string::npos) {
        return "HTTP " + status;
    }
    const std::string payload = InitPacket();
    const std::string mask = RandomBytes(4);
    std::string frame = std::string(1, '\x82') + static_cast<char>(0x80U | payload.size()) + mask;
    for (std::size_t i = 0; i < payload.size(); ++i) {
        frame += static_cast<char>(static_cast<unsigned char>(payload[i]) ^ static_cast<unsigned char>(mask[i % 4]));
    }
    s.SendAll(frame);
    const std::string raw = ReadSome(s);
    if (raw.size() < 2 || raw[0] != '\x82') {
        return "FRAME " + raw.substr(0, 8);
    }
    return raw.substr(2, static_cast<std::size_t>(static_cast<unsigned char>(raw[1]) & 0x7FU));
}

// Creates (or drops) the verity_smoke database with the server's own schema file, through the mariadb client inside
// the throwaway container (docker exec; the password goes in the environment, not the command line).
void MysqlSetup(const std::string& container, const std::string& user, bool create)
{
    std::string sql = "DROP DATABASE IF EXISTS verity_smoke;";
    if (create) {
        sql += "CREATE DATABASE verity_smoke DEFAULT CHARACTER SET latin1; USE verity_smoke;\n" +
               tools::ReadFile(fs::current_path() / "server" / "sql" / "schema.mysql.sql");
    }
    tools::Environment env = tools::CurrentEnvironment();
    const auto password = env.find("VERITY_DB_PASSWORD");
    env["MYSQL_PWD"] = password == env.end() ? "" : password->second;
    ToolOptions options;
    options.input = sql;
    options.environment = &env;
    const ToolRun run =
        RunTool({"docker", "exec", "-i", "-e", "MYSQL_PWD", container, "mariadb", "-u" + user}, options);
    if (run.code != 0) {
        throw FlowError("mysql setup failed: " + run.err);
    }
}

// The PID listening on 127.0.0.1:`port` (netstat); none when nothing listens there, and always none but on Windows.
std::optional<long long> ListeningPid(int port)
{
#ifdef _WIN32
    const ToolRun run = RunTool({"netstat", "-ano", "-p", "tcp"});
    std::size_t at = 0;
    while (at < run.out.size()) {
        const std::size_t end = std::min(run.out.find('\n', at), run.out.size());
        std::vector<std::string> parts;
        const std::string line = run.out.substr(at, end - at);
        for (std::size_t i = 0; i < line.size();) {
            const std::size_t from = line.find_first_not_of(" \t\r", i);
            if (from == std::string::npos) {
                break;
            }
            const std::size_t to = std::min(line.find_first_of(" \t\r", from), line.size());
            parts.push_back(line.substr(from, to - from));
            i = to;
        }
        const std::string suffix = ":" + std::to_string(port);
        if (parts.size() >= 5 && parts[3] == "LISTENING" && parts[1].size() >= suffix.size() &&
            parts[1].compare(parts[1].size() - suffix.size(), suffix.size(), suffix) == 0) {
            return std::stoll(parts[4]);
        }
        at = end + 1;
    }
#else
    (void)port;
#endif
    return std::nullopt;
}

std::string ShownPid(const std::optional<long long>& pid)
{
    return pid ? std::to_string(*pid) : "None";
}

bool StartsWith(std::string_view text, std::string_view start)
{
    return text.substr(0, start.size()) == start;
}

class Report {
public:
    void operator()(const std::string& name, bool ok, const std::string& detail = "")
    {
        Checks::Line(std::string(ok ? "PASS " : "FAIL ") + name + (!detail.empty() && !ok ? ": " + detail : ""));
        failures += ok ? 0 : 1;
    }
    int failures = 0;
};

std::string Joined(const std::vector<std::string>& lines)
{
    std::string text;
    for (const std::string& line : lines) {
        text += (text.empty() ? "" : "\n") + line;
    }
    return text;
}

std::string Stripped(const std::string& text)
{
    const std::size_t from = text.find_first_not_of(" \t\r\n");
    const std::size_t to = text.find_last_not_of(" \t\r\n");
    return from == std::string::npos ? std::string() : text.substr(from, to - from + 1);
}

} // namespace

int ListenersFlow(const std::vector<std::string>& args)
{
    const Arguments a(args, {"--exe", "--root", "--dbtool", "--mysql", "--mysql-container"}, {});
    if (a.help) {
        Checks::Line("usage: verity-flow listeners --exe EXE --root ROOT [--dbtool DBTOOL] [--mysql HOST:PORT "
                     "--mysql-container NAME]");
        return 0;
    }
    const fs::path exe = a.RequiredPath("--exe");
    const fs::path root = a.RequiredPath("--root");
    const std::optional<std::string> mysqlServer = a.Value("--mysql");
    const std::string container = a.Value("--mysql-container", "");
    // A folder without data/endless_db.sqlite gets one for the run when --dbtool is given (verity-check's gate
    // folder has none), removed afterwards; one that is there is used as it is.
    const fs::path db = root / "data" / "endless_db.sqlite";
    const std::optional<fs::path> dbtool = a.Path("--dbtool");
    const bool make = dbtool && !fs::exists(db);
    if (make) {
        Dbtool(*dbtool, {"init", Utf8(db)});
    }
    int failures = 0;
    Finally(
        [&] {
            Report check;
            std::set<int> taken;
            const std::map<std::string, std::string> base{
                {"VERITY_NETWORK_TCP_BIND", "127.0.0.1"},
                {"VERITY_NETWORK_WS_BIND", "127.0.0.1"},
                {"VERITY_DATABASE_SQLITE_PATH", "data/endless_db.sqlite"},
            };
            const tools::Environment here = tools::CurrentEnvironment();
            auto variable = [&](const std::string& name, const std::string& fallback) {
                const auto it = here.find(name);
                return it == here.end() ? fallback : it->second;
            };
            struct Run {
                bool tcp;
                bool ws;
                std::optional<std::string> mysql;
            };
            std::vector<Run> runs{{true, true, std::nullopt}, {true, false, std::nullopt}, {false, true, std::nullopt}};
            if (mysqlServer) {
                runs.push_back({true, true, mysqlServer});
            }
            for (const Run& run : runs) {
                std::string name = run.tcp && run.ws ? "tcp+ws" : run.tcp ? "tcp" : "ws";
                if (run.mysql) {
                    name += " on mysql";
                }
                const int tcpPort = FreePort(taken);
                const int wsPort = FreePort(taken);
                std::map<std::string, std::string> env = base;
                env["VERITY_NETWORK_TCP_ENABLED"] = run.tcp ? "on" : "off";
                env["VERITY_NETWORK_TCP_PORT"] = std::to_string(tcpPort);
                env["VERITY_NETWORK_WS_ENABLED"] = run.ws ? "on" : "off";
                env["VERITY_NETWORK_WS_PORT"] = std::to_string(wsPort);
                env["VERITY_NETWORK_WS_PATH"] = "/eo";
                std::string dbLine = "database: sqlite data/endless_db.sqlite";
                const std::string user = variable("VERITY_DATABASE_MYSQL_USER", "root");
                if (run.mysql) {
                    const std::size_t colon = run.mysql->rfind(':');
                    const std::string host = run.mysql->substr(0, colon);
                    const std::string port = run.mysql->substr(colon + 1);
                    MysqlSetup(container, user, true);
                    env["VERITY_DATABASE_BACKEND"] = "mysql";
                    env["VERITY_DATABASE_MYSQL_HOST"] = host;
                    env["VERITY_DATABASE_MYSQL_PORT"] = port;
                    env["VERITY_DATABASE_MYSQL_USER"] = user;
                    env["VERITY_DATABASE_MYSQL_DATABASE"] = "verity_smoke";
                    dbLine = "database: mysql ";
                    dbLine.append(user).append("@").append(host).append(":").append(port).append("/verity_smoke");
                }
                Server server(exe, root, env);
                Finally(
                    [&] {
                        const bool up = server.WaitForListening();
                        check(name + ": starts", up, Joined(server.log()));
                        if (!up) {
                            return;
                        }
                        for (const auto& [port, on] : {std::pair{tcpPort, run.tcp}, std::pair{wsPort, run.ws}}) {
                            const auto pid = ListeningPid(port);
                            if (on) {
                                check(name + ": port " + std::to_string(port) + " is ours",
                                      !pid || *pid == server.pid(), "pid " + ShownPid(pid));
                            } else {
                                check(name + ": port " + std::to_string(port) + " closed", !pid,
                                      "pid " + ShownPid(pid));
                            }
                        }
                        const std::string tcpReply = run.tcp ? TcpInit(tcpPort) : "";
                        const std::string wsReply = run.ws ? WsInit(wsPort, "/eo") : "";
                        if (run.tcp) {
                            check(name + ": tcp init reply", tcpReply.size() > 4 && tcpReply.substr(2, 2) == "\xff\xff",
                                  Hex(tcpReply));
                        }
                        if (run.ws) {
                            check(name + ": ws init reply", wsReply.size() > 4 && wsReply.substr(2, 2) == "\xff\xff",
                                  Hex(wsReply));
                            check(name + ": ws other path refused", StartsWith(WsInit(wsPort, "/"), "HTTP"));
                        }
                        if (run.tcp && run.ws) {
                            check(name + ": same reply layout",
                                  tcpReply.substr(0, 4) == wsReply.substr(0, 4) && tcpReply.size() == wsReply.size());
                        }
                        // the status command answers on two lines: the listeners, then the database
                        const std::string status = server.Command("status");
                        const std::string line = status + " | " + server.ConsoleLine();
                        std::vector<std::string> want;
                        if (run.tcp) {
                            want.push_back("tcp 127.0.0.1:" + std::to_string(tcpPort));
                        }
                        if (run.ws) {
                            want.push_back("ws 127.0.0.1:" + std::to_string(wsPort) + "/eo");
                        }
                        want.push_back(dbLine);
                        check(name + ": status names listeners and database",
                              std::all_of(want.begin(), want.end(),
                                          [&](const std::string& w) { return line.find(w) != std::string::npos; }),
                              line);
                        const std::string password = variable("VERITY_DB_PASSWORD", "");
                        if (run.mysql && !password.empty()) {
                            const auto& log = server.log();
                            check(name + ": password never shown",
                                  line.find(password) == std::string::npos &&
                                      std::none_of(log.begin(), log.end(), [&](const std::string& entry) {
                                          return entry.find(password) != std::string::npos;
                                      }));
                        }
                    },
                    [&] {
                        const int code = server.Stop();
                        check(name + ": stops cleanly", code == 0, "exit " + std::to_string(code));
                        if (run.mysql) {
                            MysqlSetup(container, user, false);
                        }
                    });
            }

            // Bad settings: the server stops before listening, with the documented message and exit code.
            const int port = FreePort(taken);
            // argon2id on a database without the password_hash column: a copy of the folder's without it (verity-dbtool
            // init makes a new database with the column)
            const fs::path noColumn = root / "data" / "smoke_no_password_hash.sqlite";
            tools::CopyFileOver(root / "data" / "endless_db.sqlite", noColumn);
            {
                Database con(noColumn, Database::Mode::ReadWrite);
                const auto columns = con.Columns("endl_accounts");
                if (std::find(columns.begin(), columns.end(), "password_hash") != columns.end()) {
                    con.Script("ALTER TABLE endl_accounts DROP COLUMN password_hash");
                }
            }
            const std::string forbidden = std::to_string(kForbiddenPort);
            const struct {
                std::string name;
                std::map<std::string, std::string> extra;
                int code;
                std::string text;
            } cases[] = {
                {"both listeners off",
                 {{"VERITY_NETWORK_TCP_ENABLED", "off"}, {"VERITY_NETWORK_WS_ENABLED", "off"}},
                 2,
                 "nothing to listen on"},
                {"port clash",
                 {{"VERITY_NETWORK_TCP_PORT", std::to_string(port)}, {"VERITY_NETWORK_WS_PORT", std::to_string(port)}},
                 2,
                 "tcp_port and ws_port are both " + std::to_string(port)},
                {"forbidden port",
                 {{"VERITY_NETWORK_WS_PORT", forbidden}},
                 2,
                 "ws_port " + forbidden + " is in forbid_ports"},
                {"forbidden tcp port",
                 {{"VERITY_NETWORK_TCP_PORT", forbidden}},
                 2,
                 "tcp_port " + forbidden + " is in forbid_ports"},
                {"bad value",
                 {{"VERITY_NETWORK_WS_ENABLED", "maybe"}},
                 2,
                 "VERITY_NETWORK_WS_ENABLED: expected on or off"},
                {"no database", {{"VERITY_DATABASE_SQLITE_PATH", "data/missing.sqlite"}}, 2, "does not exist"},
                {"bad argon2id parameter",
                 {{"VERITY_SECURITY_MEMORY_KIB", "1024"}},
                 2,
                 "[security] memory_kib must be from 8192 to 1048576, got 1024"},
                {"argon2id without the column",
                 {{"VERITY_SECURITY_PASSWORD_HASH", "argon2id"},
                  {"VERITY_DATABASE_SQLITE_PATH", "data/" + Utf8(noColumn.filename())}},
                 2,
                 "needs the password_hash column; add it with: verity-dbtool upgrade-schema"},
            };
            Finally(
                [&] {
                    for (const auto& c : cases) {
                        std::map<std::string, std::string> env = base;
                        env["VERITY_NETWORK_TCP_PORT"] = std::to_string(FreePort(taken));
                        env["VERITY_NETWORK_WS_PORT"] = std::to_string(FreePort(taken));
                        for (const auto& [key, value] : c.extra) {
                            env[key] = value;
                        }
                        Server server(exe, root, env);
                        const auto [code, err] = server.Finish();
                        check("bad settings, " + c.name + ": exit " + std::to_string(c.code) + " with message",
                              code == c.code && err.find(c.text) != std::string::npos,
                              "exit " + std::to_string(code) + ": " + Stripped(err));
                    }
                },
                [&] { Remove(noColumn); });

            // A port already taken by another listener: the server says so and stops (as the original's Terminate did).
            {
                Listener holder = Listener::Loopback();
                const int busy = holder.port();
                std::map<std::string, std::string> env = base;
                env["VERITY_NETWORK_TCP_PORT"] = std::to_string(busy);
                env["VERITY_NETWORK_WS_PORT"] = std::to_string(FreePort(taken));
                Server server(exe, root, env);
                const auto [code, err] = server.Finish();
                check("port in use: exit 3 with message",
                      code == 3 &&
                          err.find("cannot listen: tcp 127.0.0.1:" + std::to_string(busy)) != std::string::npos,
                      "exit " + std::to_string(code) + ": " + Stripped(err));
            }

            failures = check.failures;
        },
        [&] {
            if (make) {
                Remove(db);
            }
        });
    Checks::Line(std::to_string(failures) + " failure(s)");
    return failures == 0 ? 0 : 1;
}

} // namespace verity::flows::listeners
