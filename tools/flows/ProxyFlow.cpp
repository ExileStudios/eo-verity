#include "ProxyFlow.h"

#include "EoClient.h"
#include "Flow.h"
#include "Server.h"

#include <functional>
#include <optional>
#include <set>
#include <utility>

namespace verity::flows::proxy {

namespace fs = std::filesystem;

namespace {

std::string ProxyV1(const std::string& source)
{
    return "PROXY TCP4 " + source + " 127.0.0.1 51234 8078\r\n";
}

// Whether a session opens and the server takes its init.
bool Connects(const std::function<Session()>& open)
{
    try {
        Session s = open();
        s.Init();
        s.Close();
        return true;
    } catch (const ConnectionError&) {
        return false;
    } catch (const TimeoutError&) {
        return false;
    }
}

} // namespace

int ProxyFlow(const std::vector<std::string>& args)
{
    const Arguments a(args, {"--exe", "--dbtool", "--root"}, {});
    if (a.help) {
        Checks::Line("usage: verity-flow proxy --exe EXE --dbtool DBTOOL --root ROOT");
        return 0;
    }
    const fs::path exe = a.RequiredPath("--exe");
    const fs::path root = a.RequiredPath("--root");
    const fs::path db = root / "data" / "proxy_flow.sqlite";
    Remove(db);
    Dbtool(a.RequiredPath("--dbtool"), {"init", Utf8(db)});
    Checks check;
    Finally(
        [&] {
            std::set<int> taken;
            const int tcp = FreePort(taken);
            const int ws = FreePort(taken);
            Server server(exe, root,
                          {{"VERITY_NETWORK_TCP_BIND", "127.0.0.1"},
                           {"VERITY_NETWORK_WS_BIND", "127.0.0.1"},
                           {"VERITY_NETWORK_TCP_PORT", std::to_string(tcp)},
                           {"VERITY_NETWORK_WS_PORT", std::to_string(ws)},
                           {"VERITY_NETWORK_TRUSTED_PROXIES", "127.0.0.1"},
                           {"VERITY_NETWORK_TCP_PROXY_PROTOCOL", "v1"},
                           {"VERITY_SERVER_LOG_LEVEL", "debug"},
                           {"VERITY_DATABASE_SQLITE_PATH", "data/" + Utf8(db.filename())}});
            auto viaWs = [&](std::optional<std::string> client) {
                return [ws, client = std::move(client)] {
                    std::vector<std::pair<std::string, std::string>> headers;
                    if (client) {
                        headers.emplace_back("X-Forwarded-For", *client);
                    }
                    return Session::WebSocket("127.0.0.1", ws, "/", headers);
                };
            };
            auto viaTcp = [&](std::string client) {
                return [tcp, client = std::move(client)] { return Session::Tcp("127.0.0.1", tcp, ProxyV1(client)); };
            };
            int code = -1;
            bool started = false;
            Finally(
                [&] {
                    if (!server.WaitForListening()) {
                        return;
                    }
                    started = true;
                    check(Connects(viaWs("203.0.113.5")), "ws, client A: accepted");
                    check(!Connects(viaWs("203.0.113.5")),
                          "ws, client A again within 12 s: refused (the original's guard, per client)");
                    check(Connects(viaWs("203.0.113.6")), "ws, client B through the same proxy: accepted");
                    check(!Connects(viaWs("10.9.9.9, 203.0.113.6")),
                          "ws, a client's own spoofed hop is skipped: client B again, refused");
                    check(Connects(viaTcp("198.51.100.7")), "tcp PROXY v1, client C: accepted");
                    check(!Connects(viaTcp("198.51.100.7")), "tcp PROXY v1, client C again: refused");
                    check(Connects(viaWs(std::nullopt)),
                          "ws without a header: the proxy itself (127.0.0.1, exempt): accepted");
                    check(Connects(viaWs(std::nullopt)), "ws without a header, again: accepted");
                    Sleep(Seconds(25.0));
                    check(Connects(viaWs("203.0.113.5")), "ws, client A after the guard ran out: accepted again");
                },
                [&] { code = server.Stop(); });
            std::string log;
            for (const std::string& line : server.log()) {
                log += line + "\n";
            }
            if (!started) {
                throw FlowError("server did not start:\n" + log);
            }
            check(log.find("ws client 203.0.113.5 (via proxy 127.0.0.1)") != std::string::npos,
                  "debug log names the forwarded client");
            check(log.find("tcp client 198.51.100.7 (PROXY header from 127.0.0.1)") != std::string::npos,
                  "debug log names the PROXY client");
            check(log.find("argon2id$") == std::string::npos, "no log line carries a password or a hash");
            check(code == 0, "server exits 0");
        },
        [&] { Remove(db); });
    const std::size_t failed = check.failures().size();
    Checks::Line("proxy flow: " + (failed == 0 ? std::string("OK") : std::to_string(failed) + " check(s) failed"));
    return failed == 0 ? 0 : 1;
}

} // namespace verity::flows::proxy
