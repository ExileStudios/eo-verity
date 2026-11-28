#include <verity/net/WebSocketUrl.h>

namespace verity::net {

namespace {

constexpr std::size_t kEscapeLength = 3; // "%" and two hex digits

bool IsHexDigit(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool IsPlainPathCharacter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
           c == '_' || c == '~';
}

bool IsValidSegment(std::string_view segment)
{
    if (segment.empty() || segment == "." || segment == "..")
        return false;
    for (std::size_t i = 0; i < segment.size(); ++i) {
        if (segment[i] == '%') {
            if (i + kEscapeLength > segment.size() || !IsHexDigit(segment[i + 1]) || !IsHexDigit(segment[i + 2]))
                return false;
            i += kEscapeLength - 1;
        } else if (!IsPlainPathCharacter(segment[i])) {
            return false;
        }
    }
    return true;
}

} // namespace

bool IsValidWebSocketPath(std::string_view path)
{
    if (path.empty() || path.front() != '/' || path.size() > kMaxWebSocketPathLength)
        return false;
    if (path == "/")
        return true;
    std::size_t start = 1;
    while (true) {
        const std::size_t slash = path.find('/', start);
        if (slash == std::string_view::npos)
            return IsValidSegment(path.substr(start));
        // A trailing slash ends the path ("/game/"); an empty segment anywhere else is a doubled slash.
        if (slash + 1 == path.size())
            return IsValidSegment(path.substr(start, slash - start));
        if (!IsValidSegment(path.substr(start, slash - start)))
            return false;
        start = slash + 1;
    }
}

std::string WebSocketUrl(bool secure, std::string_view host, int port, std::string_view path)
{
    std::string url = secure ? "wss://" : "ws://";
    const bool ipv6 = !host.empty() && host.front() != '[' && host.find(':') != std::string_view::npos;
    if (ipv6)
        url += '[';
    url += host;
    if (ipv6)
        url += ']';
    if (port != (secure ? kDefaultWssPort : kDefaultWsPort))
        url += ':' + std::to_string(port);
    url += path;
    return url;
}

} // namespace verity::net
