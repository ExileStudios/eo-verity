// verity-flow proxy: the original's per-address rules behind a proxy ([network] trusted_proxies, docs/server/CONFIG.md)
// on a live server. Logins::HandleAddress lets an address other than 127.0.0.1 connect once per 12 of the game's
// "seconds", each 100 game ticks: 18.75 s at the default tick_ms of 15.625, the rate the original ran at
// (SEMANTICS.md S-TIMER). With 127.0.0.1 as the trusted proxy, the rule must apply per forwarded client address
// (X-Forwarded-For on the WebSocket, a PROXY v1 header on TCP), not per proxy.
//
//   verity-flow proxy --exe <verity-server> --dbtool <verity-dbtool> --root <server folder>
//
// The server runs on a new SQLite database in <root>/data (verity-dbtool init, removed afterwards); listeners on
// 127.0.0.1 only, on proved-free high ports, the server at below-normal priority (Server.h). Expected behaviour
// derived from Logins.cpp, not yet trace-confirmed. One PASS or FAIL line per check, "proxy flow: OK" last; exit 0
// when every check passes.
#pragma once

#include <string>
#include <vector>

namespace verity::flows::proxy {

int ProxyFlow(const std::vector<std::string>& args);

} // namespace verity::flows::proxy
