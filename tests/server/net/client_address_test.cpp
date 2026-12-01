// [network] trusted_proxies, tcp_proxy_protocol, ws_proxy_protocol (docs/server/CONFIG.md): which address the
// original's per-address rules see behind a proxy.
#include "net/ClientAddress.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

using verity::net::ClientAddressFromHeaders;
using verity::net::NormaliseAddress;
using verity::net::ParseProxyV1;
using verity::net::ParseProxyV2;
using verity::net::ProxyHeader;
using verity::net::TrustedProxies;

namespace {

std::string parseError(const std::string& list)
{
    try {
        (void)TrustedProxies::Parse(list);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return "(no error)";
}

std::string v2(unsigned char command, unsigned char family, const std::string& addresses)
{
    std::string h("\r\n\r\n\0\r\nQUIT\n", 12);
    h += static_cast<char>(0x20U | command);
    h += static_cast<char>(family);
    h += static_cast<char>((addresses.size() >> 8U) & 0xFFU);
    h += static_cast<char>(addresses.size() & 0xFFU);
    return h + addresses;
}

} // namespace

TEST(TrustedProxies, AddressesAndRanges)
{
    const auto t = TrustedProxies::Parse(" 10.0.0.0/8, 192.168.1.10 ,fd00::/8, 172.16.0.0/12");
    EXPECT_EQ(t.describe(), "10.0.0.0/8, 192.168.1.10/32, fd00::/8, 172.16.0.0/12");
    EXPECT_TRUE(t.contains("10.1.2.3"));
    EXPECT_TRUE(t.contains("::ffff:10.1.2.3")); // IPv4-mapped, as a dual-stack socket reports it
    EXPECT_TRUE(t.contains("192.168.1.10"));
    EXPECT_FALSE(t.contains("192.168.1.11"));
    EXPECT_TRUE(t.contains("172.31.255.255"));
    EXPECT_FALSE(t.contains("172.32.0.1"));
    EXPECT_TRUE(t.contains("fd12:3456::1"));
    EXPECT_FALSE(t.contains("fe80::1"));
    EXPECT_FALSE(t.contains("not an address"));
    EXPECT_TRUE(TrustedProxies::Parse("").empty());
    EXPECT_TRUE(TrustedProxies::Parse("0.0.0.0/0").contains("203.0.113.9"));
}

TEST(TrustedProxies, BadEntriesNameThemselves)
{
    EXPECT_EQ(parseError("10.0.0.0/33"),
              "trusted_proxies: '10.0.0.0/33' is not an IP address or CIDR range (e.g. 10.0.0.0/8, 192.168.1.10, "
              "fd00::/8)");
    EXPECT_NE(parseError("proxy.example.com").find("'proxy.example.com'"), std::string::npos);
    EXPECT_NE(parseError("10.0.0.1,,10.0.0.2").find("''"), std::string::npos);
    EXPECT_NE(parseError("10.0.0.1/x").find("'10.0.0.1/x'"), std::string::npos);
}

TEST(ClientAddress, NormalisesTheHeaderForms)
{
    EXPECT_EQ(NormaliseAddress("203.0.113.5"), "203.0.113.5");
    EXPECT_EQ(NormaliseAddress(" 203.0.113.5:4711 "), "203.0.113.5");
    EXPECT_EQ(NormaliseAddress("[2001:db8::1]:4711"), "2001:db8::1");
    EXPECT_EQ(NormaliseAddress("\"[2001:db8::1]\""), "2001:db8::1");
    EXPECT_EQ(NormaliseAddress("2001:db8::1"), "2001:db8::1");
    EXPECT_EQ(NormaliseAddress("::ffff:203.0.113.5"), "203.0.113.5");
    EXPECT_FALSE(NormaliseAddress("unknown"));
    EXPECT_FALSE(NormaliseAddress("_hidden"));
    EXPECT_FALSE(NormaliseAddress("203.0.113.5:99999"));
}

// A trusted proxy's header is honoured.
TEST(ClientAddress, TrustedProxyIsHonoured)
{
    const auto t = TrustedProxies::Parse("127.0.0.1, 10.0.0.0/8");
    EXPECT_EQ(ClientAddressFromHeaders("127.0.0.1", "", "203.0.113.5", t), "203.0.113.5");
    EXPECT_EQ(ClientAddressFromHeaders("127.0.0.1", "for=203.0.113.5;proto=https", "", t), "203.0.113.5");
    EXPECT_EQ(ClientAddressFromHeaders("127.0.0.1", "for=\"[2001:db8::7]:4711\"", "", t), "2001:db8::7");
    // Forwarded wins over X-Forwarded-For when both are sent.
    EXPECT_EQ(ClientAddressFromHeaders("127.0.0.1", "For=198.51.100.1", "203.0.113.5", t), "198.51.100.1");
    // No header: the proxy itself.
    EXPECT_EQ(ClientAddressFromHeaders("127.0.0.1", "", "", t), "127.0.0.1");
}

// A header from a peer outside the list is ignored: a player cannot pick their address.
TEST(ClientAddress, UntrustedHeaderIsIgnored)
{
    const auto t = TrustedProxies::Parse("10.0.0.0/8");
    EXPECT_EQ(ClientAddressFromHeaders("203.0.113.5", "", "198.51.100.1", t), "203.0.113.5");
    EXPECT_EQ(ClientAddressFromHeaders("203.0.113.5", "for=198.51.100.1", "", t), "203.0.113.5");
    EXPECT_EQ(ClientAddressFromHeaders("203.0.113.5", "", "198.51.100.1", TrustedProxies{}), "203.0.113.5");
}

// The client sends its own X-Forwarded-For through the proxy chain; only the hops the trusted proxies added count.
TEST(ClientAddress, SpoofedChainYieldsTheRealClient)
{
    const auto t = TrustedProxies::Parse("10.0.0.0/8");
    // client 203.0.113.5 claimed 1.2.3.4; proxy 10.0.0.2 appended the client; proxy 10.0.0.3 appended 10.0.0.2.
    EXPECT_EQ(ClientAddressFromHeaders("10.0.0.3", "", "1.2.3.4, 203.0.113.5, 10.0.0.2", t), "203.0.113.5");
    // A claimed trusted address to the left of the real client does not help either.
    EXPECT_EQ(ClientAddressFromHeaders("10.0.0.3", "", "10.0.0.99, 203.0.113.5", t), "203.0.113.5");
    // Every hop trusted: the left-most.
    EXPECT_EQ(ClientAddressFromHeaders("10.0.0.3", "", "10.0.0.5, 10.0.0.2", t), "10.0.0.5");
    // Garbage ends the walk at the last trusted hop.
    EXPECT_EQ(ClientAddressFromHeaders("10.0.0.3", "", "203.0.113.5, unknown, 10.0.0.2", t), "10.0.0.2");
    EXPECT_EQ(ClientAddressFromHeaders("10.0.0.3", "for=unknown, for=10.0.0.2", "", t), "10.0.0.2");
}

TEST(ProxyProtocol, V1)
{
    const std::string tcp4 = "PROXY TCP4 203.0.113.5 10.0.0.1 51234 8078\r\n";
    auto h = ParseProxyV1(tcp4 + "game bytes");
    ASSERT_EQ(h.state, ProxyHeader::State::Done);
    EXPECT_EQ(h.length, tcp4.size());
    EXPECT_EQ(h.source, "203.0.113.5");
    h = ParseProxyV1("PROXY TCP6 2001:db8::5 2001:db8::1 51234 8078\r\n");
    EXPECT_EQ(h.source, "2001:db8::5");
    h = ParseProxyV1("PROXY UNKNOWN\r\n");
    ASSERT_EQ(h.state, ProxyHeader::State::Done);
    EXPECT_FALSE(h.source);
    EXPECT_EQ(ParseProxyV1("PROX").state, ProxyHeader::State::NeedMore);
    EXPECT_EQ(ParseProxyV1("PROXY TCP4 203.0.113.5").state, ProxyHeader::State::NeedMore);
    EXPECT_EQ(ParseProxyV1("GET / HTTP/1.1\r\n").state, ProxyHeader::State::Invalid);
    EXPECT_EQ(ParseProxyV1("PROXY TCP4 2001:db8::5 10.0.0.1 1 2\r\n").state, ProxyHeader::State::Invalid);
    EXPECT_EQ(ParseProxyV1("PROXY TCP4 203.0.113.5 10.0.0.1 1 99999\r\n").state, ProxyHeader::State::Invalid);
    EXPECT_EQ(ParseProxyV1("PROXY TCP4 203.0.113.5 10.0.0.1 1\r\n").state, ProxyHeader::State::Invalid);
    EXPECT_EQ(ParseProxyV1("PROXY " + std::string(120, 'x')).state, ProxyHeader::State::Invalid);
}

TEST(ProxyProtocol, V2)
{
    const std::string ipv4("\xCB\x00\x71\x05"
                           "\x0A\x00\x00\x01"
                           "\xC8\x22"
                           "\x1F\x8E",
                           12);
    auto h = ParseProxyV2(v2(1, 0x11, ipv4) + "game bytes");
    ASSERT_EQ(h.state, ProxyHeader::State::Done);
    EXPECT_EQ(h.length, 28U);
    EXPECT_EQ(h.source, "203.0.113.5");
    std::string ipv6(36, '\0');
    ipv6[0] = '\x20';
    ipv6[1] = '\x01';
    ipv6[2] = '\x0d';
    ipv6[3] = '\xb8';
    ipv6[15] = '\x05';
    h = ParseProxyV2(v2(1, 0x21, ipv6));
    EXPECT_EQ(h.source, "2001:db8::5");
    // LOCAL (a health check) and families without a TCP source: the peer address stands.
    h = ParseProxyV2(v2(0, 0x00, ""));
    ASSERT_EQ(h.state, ProxyHeader::State::Done);
    EXPECT_FALSE(h.source);
    EXPECT_FALSE(ParseProxyV2(v2(1, 0x31, std::string(216, '\0'))).source);
    // TLVs after the addresses are skipped with them.
    h = ParseProxyV2(v2(1, 0x11, ipv4 + std::string("\x04\x00\x01\x00", 4)) + "x");
    EXPECT_EQ(h.length, 32U);
    // Partial, wrong signature, wrong version, short address block.
    EXPECT_EQ(ParseProxyV2(std::string("\r\n\r\n", 4)).state, ProxyHeader::State::NeedMore);
    EXPECT_EQ(ParseProxyV2(v2(1, 0x11, ipv4).substr(0, 20)).state, ProxyHeader::State::NeedMore);
    EXPECT_EQ(ParseProxyV2("PROXY TCP4 ...").state, ProxyHeader::State::Invalid);
    std::string wrongVersion = v2(1, 0x11, ipv4);
    wrongVersion[12] = '\x11';
    EXPECT_EQ(ParseProxyV2(wrongVersion).state, ProxyHeader::State::Invalid);
    EXPECT_EQ(ParseProxyV2(v2(1, 0x11, ipv4.substr(0, 8))).state, ProxyHeader::State::Invalid);
}
