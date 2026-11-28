// The player's address behind a reverse proxy or load balancer ([network] trusted_proxies, docs/server/CONFIG.md).
//
// The original keys several rules on the peer address (Logins::HandleAddress's 12-second reconnect guard, bans, the
// account's ipaddress column, logs). Behind a proxy every player would share the proxy's address. When, and only
// when, the peer is a configured trusted proxy, the address it reports for the client is used instead:
// - WebSocket: the X-Forwarded-For or Forwarded header of the upgrade request, walked from the right, taking the
//   first hop that is not itself a trusted proxy (so a client cannot spoof its address by sending the header);
// - TCP or WebSocket: a PROXY protocol header (v1 text or v2 binary, HAProxy's spec) before any other byte.
// A peer outside the list is always taken at its own address, whatever it sends. The units see the result through
// TCustomWinSocket::RemoteAddress, as before; no game text changes.
#pragma once

#include <boost/asio/ip/address.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace verity::net {

// A list of addresses and CIDR ranges, IPv4 and IPv6 ("10.0.0.0/8, 192.168.1.10, fd00::/8").
class TrustedProxies {
public:
    TrustedProxies() = default;
    // Throws std::runtime_error naming the bad entry.
    static TrustedProxies Parse(std::string_view list);

    bool empty() const { return ranges_.empty(); }
    // True when `address` (text, IPv4, IPv6 or IPv4-mapped IPv6) is in one of the ranges.
    bool contains(std::string_view address) const;
    // The list as given, normalised ("10.0.0.0/8, 127.0.0.1/32").
    std::string describe() const;

private:
    struct Range {
        boost::asio::ip::address network;
        unsigned prefix = 0;
    };
    std::vector<Range> ranges_;
};

// The canonical text of an address (IPv4-mapped IPv6 becomes IPv4), or nullopt when `text` is not one. Accepts the
// forms the headers use: "1.2.3.4", "1.2.3.4:5678", "2001:db8::1", "[2001:db8::1]", "[2001:db8::1]:5678".
std::optional<std::string> NormaliseAddress(std::string_view text);

// The client address for a WebSocket upgrade request from `peer`. `forwarded` and `xForwardedFor` are the header
// values (several header lines joined with ","; empty when absent). Forwarded (RFC 7239, its for= parameters) wins
// when present. Without a trusted peer, or without a usable header, the result is `peer`.
std::string ClientAddressFromHeaders(const std::string& peer, std::string_view forwarded,
                                     std::string_view xForwardedFor, const TrustedProxies& trusted);

enum class ProxyProtocol { Off, V1, V2 };

// Parses "off", "v1", "v2"; throws std::runtime_error with `where` otherwise.
ProxyProtocol ParseProxyProtocol(const std::string& value, const std::string& where);

// The result of reading a PROXY header from the bytes received so far.
struct ProxyHeader {
    enum class State { NeedMore, Invalid, Done } state = State::NeedMore;
    std::size_t length = 0;            // Done: the header's size in bytes (the stream continues after it)
    std::optional<std::string> source; // Done: the client address; nullopt for LOCAL / UNKNOWN (use the peer)
    std::size_t needed = 0;            // NeedMore: how many bytes in total are needed at least
};

// v1: "PROXY TCP4 <src> <dst> <sport> <dport>\r\n" (at most 107 bytes) or "PROXY UNKNOWN...\r\n".
ProxyHeader ParseProxyV1(std::string_view bytes);
// v2: the 12-byte signature, version/command, family, length, then the addresses (TCP over IPv4 or IPv6).
ProxyHeader ParseProxyV2(std::string_view bytes);

} // namespace verity::net
