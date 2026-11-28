#include "net/ClientAddress.h"

#include <boost/asio/ip/address_v4.hpp>
#include <boost/asio/ip/address_v6.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <stdexcept>

namespace verity::net {

namespace asio = boost::asio;

namespace {

std::string_view trim(std::string_view s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0) {
        s.remove_suffix(1);
    }
    return s;
}

std::vector<std::string_view> split(std::string_view s, char by)
{
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t at = s.find(by, start);
        out.push_back(trim(s.substr(start, at == std::string_view::npos ? std::string_view::npos : at - start)));
        if (at == std::string_view::npos) {
            return out;
        }
        start = at + 1;
    }
}

std::optional<asio::ip::address> parse(std::string_view text)
{
    boost::system::error_code ec;
    auto address = asio::ip::make_address(std::string(text), ec);
    if (ec) {
        return std::nullopt;
    }
    if (address.is_v6() && address.to_v6().is_v4_mapped()) {
        address = asio::ip::make_address_v4(asio::ip::v4_mapped, address.to_v6());
    }
    return address;
}

bool lowerEquals(std::string_view a, std::string_view b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

// The for= value of one Forwarded element ("for=192.0.2.60;proto=http;by=203.0.113.43"), unquoted; "" if none.
std::string_view forwardedFor(std::string_view element)
{
    for (const auto pair : split(element, ';')) {
        const std::size_t eq = pair.find('=');
        if (eq != std::string_view::npos && lowerEquals(trim(pair.substr(0, eq)), "for")) {
            std::string_view value = trim(pair.substr(eq + 1));
            if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
                value = value.substr(1, value.size() - 2);
            }
            return value;
        }
    }
    return {};
}

std::optional<unsigned> parsePort(std::string_view s)
{
    if (s.empty() || s.size() > 5 || (s.size() > 1 && s.front() == '0')) {
        return std::nullopt;
    }
    unsigned n = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        n = n * 10 + static_cast<unsigned>(c - '0');
    }
    return n <= 65535 ? std::optional<unsigned>(n) : std::nullopt;
}

ProxyHeader invalid()
{
    ProxyHeader h;
    h.state = ProxyHeader::State::Invalid;
    return h;
}

ProxyHeader needMore(std::size_t needed)
{
    ProxyHeader h;
    h.needed = needed;
    return h;
}

ProxyHeader done(std::size_t length, std::optional<std::string> source)
{
    ProxyHeader h;
    h.state = ProxyHeader::State::Done;
    h.length = length;
    h.source = std::move(source);
    return h;
}

constexpr std::string_view kV1Prefix = "PROXY ";
constexpr std::size_t kV1Max = 107;
constexpr std::array<unsigned char, 12> kV2Signature = {0x0D, 0x0A, 0x0D, 0x0A, 0x00, 0x0D,
                                                        0x0A, 0x51, 0x55, 0x49, 0x54, 0x0A};

} // namespace

TrustedProxies TrustedProxies::Parse(std::string_view list)
{
    TrustedProxies t;
    if (trim(list).empty()) {
        return t;
    }
    for (const auto entry : split(list, ',')) {
        const auto bad = [&] {
            return std::runtime_error("trusted_proxies: '" + std::string(entry) +
                                      "' is not an IP address or CIDR range (e.g. 10.0.0.0/8, 192.168.1.10, fd00::/8)");
        };
        if (entry.empty()) {
            throw bad();
        }
        const std::size_t slash = entry.find('/');
        const auto address = parse(entry.substr(0, slash));
        if (!address) {
            throw bad();
        }
        const unsigned bits = address->is_v4() ? 32 : 128;
        unsigned prefix = bits;
        if (slash != std::string_view::npos) {
            const auto p = parsePort(entry.substr(slash + 1)); // a small decimal number
            if (!p || *p > bits) {
                throw bad();
            }
            prefix = *p;
        }
        t.ranges_.push_back(Range{*address, prefix});
    }
    return t;
}

bool TrustedProxies::contains(std::string_view text) const
{
    const auto address = parse(trim(text));
    if (!address) {
        return false;
    }
    for (const Range& r : ranges_) {
        if (r.network.is_v4() != address->is_v4()) {
            continue;
        }
        std::vector<unsigned char> a;
        std::vector<unsigned char> n;
        if (address->is_v4()) {
            const auto x = address->to_v4().to_bytes();
            const auto y = r.network.to_v4().to_bytes();
            a.assign(x.begin(), x.end());
            n.assign(y.begin(), y.end());
        } else {
            const auto x = address->to_v6().to_bytes();
            const auto y = r.network.to_v6().to_bytes();
            a.assign(x.begin(), x.end());
            n.assign(y.begin(), y.end());
        }
        bool match = true;
        for (unsigned bit = 0; bit < r.prefix && match; ++bit) {
            const unsigned mask = 0x80U >> (bit % 8);
            match = (a[bit / 8] & mask) == (n[bit / 8] & mask);
        }
        if (match) {
            return true;
        }
    }
    return false;
}

std::string TrustedProxies::describe() const
{
    std::string out;
    for (const Range& r : ranges_) {
        out += (out.empty() ? "" : ", ") + r.network.to_string() + "/" + std::to_string(r.prefix);
    }
    return out;
}

std::optional<std::string> NormaliseAddress(std::string_view text)
{
    text = trim(text);
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
        text = text.substr(1, text.size() - 2);
    }
    if (!text.empty() && text.front() == '[') {
        const std::size_t close = text.find(']');
        if (close == std::string_view::npos) {
            return std::nullopt;
        }
        const std::string_view rest = text.substr(close + 1);
        if (!rest.empty() && (rest.front() != ':' || !parsePort(rest.substr(1)))) {
            return std::nullopt;
        }
        text = text.substr(1, close - 1);
    } else if (std::count(text.begin(), text.end(), ':') == 1) {
        const std::size_t colon = text.find(':');
        if (!parsePort(text.substr(colon + 1))) {
            return std::nullopt;
        }
        text = text.substr(0, colon);
    }
    const auto address = parse(text);
    if (!address) {
        return std::nullopt;
    }
    return address->to_string();
}

std::string ClientAddressFromHeaders(const std::string& peer, std::string_view forwarded,
                                     std::string_view xForwardedFor, const TrustedProxies& trusted)
{
    if (trusted.empty() || !trusted.contains(peer)) {
        return peer; // never believe a header from a peer outside the list
    }
    std::vector<std::string_view> hops;
    if (!trim(forwarded).empty()) {
        for (const auto element : split(forwarded, ',')) {
            hops.push_back(forwardedFor(element));
        }
    } else if (!trim(xForwardedFor).empty()) {
        hops = split(xForwardedFor, ',');
    }
    // From the right: each trusted hop vouches for the one before it; the first hop that is not a trusted proxy is
    // the client. A hop that is not an address ("unknown", an obfuscated name, garbage) ends the walk: the last
    // trusted hop is the best that can be said.
    std::string client = peer;
    for (auto it = hops.rbegin(); it != hops.rend(); ++it) {
        const auto address = NormaliseAddress(*it);
        if (!address) {
            break;
        }
        client = *address;
        if (!trusted.contains(*address)) {
            break;
        }
    }
    return client;
}

ProxyProtocol ParseProxyProtocol(const std::string& value, const std::string& where)
{
    if (lowerEquals(value, "off")) {
        return ProxyProtocol::Off;
    }
    if (lowerEquals(value, "v1")) {
        return ProxyProtocol::V1;
    }
    if (lowerEquals(value, "v2")) {
        return ProxyProtocol::V2;
    }
    throw std::runtime_error(where + ": expected off, v1 or v2, got '" + value + "'");
}

ProxyHeader ParseProxyV1(std::string_view bytes)
{
    const std::size_t prefix = std::min(bytes.size(), kV1Prefix.size());
    if (bytes.substr(0, prefix) != kV1Prefix.substr(0, prefix)) {
        return invalid();
    }
    const std::size_t end = bytes.substr(0, kV1Max).find("\r\n");
    if (end == std::string_view::npos) {
        return bytes.size() >= kV1Max ? invalid() : needMore(bytes.size() + 1);
    }
    const auto words = split(bytes.substr(kV1Prefix.size(), end - kV1Prefix.size()), ' ');
    if (words.empty()) {
        return invalid();
    }
    if (words[0] == "UNKNOWN") {
        return done(end + 2, std::nullopt);
    }
    if ((words[0] != "TCP4" && words[0] != "TCP6") || words.size() != 5) {
        return invalid();
    }
    const auto source = parse(words[1]);
    const auto destination = parse(words[2]);
    if (!source || !destination || !parsePort(words[3]) || !parsePort(words[4]) ||
        source->is_v4() != (words[0] == "TCP4") || destination->is_v4() != source->is_v4()) {
        return invalid();
    }
    return done(end + 2, source->to_string());
}

ProxyHeader ParseProxyV2(std::string_view bytes)
{
    const std::size_t have = std::min(bytes.size(), kV2Signature.size());
    for (std::size_t i = 0; i < have; ++i) {
        if (static_cast<unsigned char>(bytes[i]) != kV2Signature[i]) {
            return invalid();
        }
    }
    if (bytes.size() < 16) {
        return needMore(16);
    }
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(bytes[i]); };
    const unsigned version = byte(12) >> 4U;
    const unsigned command = byte(12) & 0x0FU;
    if (version != 2 || command > 1) {
        return invalid();
    }
    const std::size_t length = (static_cast<std::size_t>(byte(14)) << 8U) | byte(15);
    const std::size_t total = 16 + length;
    if (bytes.size() < total) {
        return needMore(total);
    }
    if (command == 0) { // LOCAL: the proxy's own connection (a health check): the peer address stands
        return done(total, std::nullopt);
    }
    const unsigned family = byte(13);
    if (family == 0x11) { // TCP over IPv4
        if (length < 12) {
            return invalid();
        }
        const asio::ip::address_v4::bytes_type b{byte(16), byte(17), byte(18), byte(19)};
        return done(total, asio::ip::address_v4(b).to_string());
    }
    if (family == 0x21) { // TCP over IPv6
        if (length < 36) {
            return invalid();
        }
        asio::ip::address_v6::bytes_type b{};
        for (std::size_t i = 0; i < b.size(); ++i) {
            b[i] = byte(16 + i);
        }
        auto address = asio::ip::address(asio::ip::address_v6(b));
        if (address.to_v6().is_v4_mapped()) {
            address = asio::ip::make_address_v4(asio::ip::v4_mapped, address.to_v6());
        }
        return done(total, address.to_string());
    }
    return done(total, std::nullopt); // UNSPEC, UDP, UNIX: no usable source; the peer address stands
}

} // namespace verity::net
