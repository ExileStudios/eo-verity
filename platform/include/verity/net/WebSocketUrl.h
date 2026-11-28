// The URL the browser transport dials (WebSocketTransport.cpp): the scheme follows the page, the host and port come
// from setup.ini's Host= and Port=, and the path from the site's verity-site.json ("server.path", verity-site.js).
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace verity::net {

inline constexpr int kDefaultWsPort = 80;
inline constexpr int kDefaultWssPort = 443;
inline constexpr std::size_t kMaxWebSocketPathLength = 256;

// True for the path a WebSocket may be routed on: "/" followed by segments of letters, digits, "-", ".", "_", "~" and
// %XX escapes, separated by single slashes, with no "." or ".." segment, at most kMaxWebSocketPathLength characters.
// The same rule as verity-site.js's check of "server.path"; every such path is one the server's ws_path accepts.
bool IsValidWebSocketPath(std::string_view path);

// "ws://" or, with secure, "wss://"; the host, an IPv6 literal in brackets; ":port" unless it is the scheme's default
// (80 or 443); then the path. The caller has checked the host (CheckEndpoint) and the path (IsValidWebSocketPath).
std::string WebSocketUrl(bool secure, std::string_view host, int port, std::string_view path);

} // namespace verity::net
