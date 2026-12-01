#include <verity/net/ConnectionGuard.h>

#include <doctest/doctest.h>

#include <string>

using verity::net::CheckEndpoint;
using verity::net::EndpointVerdict;
using verity::net::GuardPolicy;
using verity::net::IsLoopbackHost;
using verity::net::IsValidHost;

TEST_CASE("the shipped setup.ini endpoint is refused")
{
    CHECK(CheckEndpoint("game2.endless-online.com", 8078, GuardPolicy::LoopbackOnly) == EndpointVerdict::OfficialHost);
    CHECK(CheckEndpoint("game2.endless-online.com", 47001, GuardPolicy::LoopbackOnly) == EndpointVerdict::OfficialHost);
    CHECK(CheckEndpoint("eo.example.org", 8078, GuardPolicy::LoopbackOnly) == EndpointVerdict::ForbiddenPort);
    CHECK(CheckEndpoint("eo.example.org", 47001, GuardPolicy::LoopbackOnly) == EndpointVerdict::HostNotAllowed);
}

TEST_CASE("port 8078 is refused even on loopback")
{
    CHECK(CheckEndpoint("127.0.0.1", 8078, GuardPolicy::LoopbackOnly) == EndpointVerdict::ForbiddenPort);
    CHECK(CheckEndpoint("localhost", 8078, GuardPolicy::LoopbackOnly) == EndpointVerdict::ForbiddenPort);
    CHECK(CheckEndpoint("::1", 8078, GuardPolicy::LoopbackOnly) == EndpointVerdict::ForbiddenPort);
}

TEST_CASE("loopback hosts on a high port are allowed")
{
    for (const char* host : {"127.0.0.1", "127.4.5.6", "localhost", "LocalHost", "::1", "[::1]"})
        CHECK(CheckEndpoint(host, 47001, GuardPolicy::LoopbackOnly) == EndpointVerdict::Allowed);
}

TEST_CASE("anything that only looks like loopback is refused")
{
    CHECK_FALSE(IsLoopbackHost("128.0.0.1"));
    CHECK_FALSE(IsLoopbackHost("127.0.0.1.example.com"));
    CHECK_FALSE(IsLoopbackHost("127.0.0"));
    CHECK_FALSE(IsLoopbackHost("127.0.0.256"));
    CHECK_FALSE(IsLoopbackHost("127.0.0.01x"));
    CHECK_FALSE(IsLoopbackHost("localhost.example.com"));
    CHECK_FALSE(IsLoopbackHost("0.0.0.0"));
    CHECK_FALSE(IsLoopbackHost("192.168.1.10"));
    CHECK_FALSE(IsLoopbackHost("::2"));
    CHECK_FALSE(IsLoopbackHost(""));
    CHECK(CheckEndpoint("192.168.1.10", 47001, GuardPolicy::LoopbackOnly) == EndpointVerdict::HostNotAllowed);
}

TEST_CASE("the play build also allows private and link-local IPv4 literals, and nothing else")
{
    for (const char* host : {"192.168.1.20", "10.1.2.3", "172.16.0.1", "172.31.255.254", "169.254.1.1", "127.0.0.1"})
        CHECK(CheckEndpoint(host, 43401, GuardPolicy::PrivateLan) == EndpointVerdict::Allowed);
    CHECK(CheckEndpoint("192.168.1.20", 8078, GuardPolicy::PrivateLan) == EndpointVerdict::ForbiddenPort);
    for (const char* host : {"eo.example.org", "172.32.0.1", "172.15.0.1", "192.169.0.1", "8.8.8.8", "0.0.0.0",
                             "192.168.1.10.example.com"})
        CHECK(CheckEndpoint(host, 43401, GuardPolicy::PrivateLan) == EndpointVerdict::HostNotAllowed);
    CHECK(CheckEndpoint("10.0.0.1", 43401, GuardPolicy::LoopbackOnly) == EndpointVerdict::HostNotAllowed);
}

TEST_CASE("the operator build allows any well-formed host but the official ones, port 8078 included")
{
    for (const char* host :
         {"eo.example.org", "203.0.113.5", "8.8.8.8", "localhost", "192.168.1.10", "2001:db8::5", "[2001:db8::5]",
          "xn--bcher-kva.example", "endless-online.com.example.org", "notendless-online.com"})
        CHECK(CheckEndpoint(host, 443, GuardPolicy::Operator) == EndpointVerdict::Allowed);
    CHECK(CheckEndpoint("eo.example.org", 8078, GuardPolicy::Operator) == EndpointVerdict::Allowed);
    CHECK(CheckEndpoint("127.0.0.1", 8078, GuardPolicy::Operator) == EndpointVerdict::Allowed);
    for (const int port : {8078, 443, 47001}) {
        for (const char* host : {"game2.endless-online.com", "game.endless-online.com", "endless-online.com",
                                 "www.endless-online.com", "GAME2.Endless-Online.COM", "game2.endless-online.com.",
                                 "Endless-Online.com.", "eu.game2.endless-online.com"})
            CHECK(CheckEndpoint(host, port, GuardPolicy::Operator) == EndpointVerdict::OfficialHost);
    }
    CHECK(CheckEndpoint("", 443, GuardPolicy::Operator) == EndpointVerdict::EmptyHost);
    CHECK(CheckEndpoint("eo.example.org", 0, GuardPolicy::Operator) == EndpointVerdict::PortOutOfRange);
    CHECK(CheckEndpoint("eo.example.org", 65536, GuardPolicy::Operator) == EndpointVerdict::PortOutOfRange);
    CHECK(CheckEndpoint("eo.example.org/game", 443, GuardPolicy::Operator) == EndpointVerdict::InvalidHost);
}

TEST_CASE("a host must be a name or an address a URL carries as written, under every policy")
{
    for (const char* host : {"a", "example.com", "a-b.example.com", "EO.Example.ORG", "127.0.0.1", "::1", "[::1]",
                             "::", "fe80::1", "2001:db8:0:0:0:0:0:1", "::ffff:192.0.2.1", "64:ff9b::192.0.2.33"})
        CHECK(IsValidHost(host));
    for (const char* host : {"",
                             "example.com.",
                             ".example.com",
                             "exa mple.com",
                             "example..com",
                             "-example.com",
                             "example-.com",
                             "exa_mple.com",
                             "user@example.com",
                             "example.com:443",
                             "example.com/path",
                             "example.com?x",
                             "1.2.3",
                             "1.2.3.256",
                             "999.1.1.1",
                             "[127.0.0.1]",
                             "fe80::1%eth0",
                             "1::2::3",
                             "1:2:3:4:5:6:7:8:9",
                             "12345::1",
                             "[::1",
                             "::1]",
                             "1:2:3:4:5:6:7::8"})
        CHECK_FALSE(IsValidHost(host));
    CHECK(IsValidHost(std::string(63, 'a') + ".example"));
    CHECK_FALSE(IsValidHost(std::string(64, 'a') + ".example"));
    const std::string label(63, 'a');
    CHECK(IsValidHost(label + "." + label + "." + label + "." + std::string(61, 'a'))); // 253 characters
    CHECK_FALSE(IsValidHost(label + "." + label + "." + label + "." + std::string(62, 'a')));
    for (const GuardPolicy policy : {GuardPolicy::LoopbackOnly, GuardPolicy::PrivateLan, GuardPolicy::Operator})
        CHECK(CheckEndpoint("localhost:47001", 47001, policy) == EndpointVerdict::InvalidHost);
}

TEST_CASE("the official hosts are refused by every policy; only the operator policy dials port 8078")
{
    for (const GuardPolicy policy : {GuardPolicy::LoopbackOnly, GuardPolicy::PrivateLan, GuardPolicy::Operator}) {
        CHECK(CheckEndpoint("game2.endless-online.com", 8078, policy) == EndpointVerdict::OfficialHost);
        CHECK(CheckEndpoint("Game2.Endless-Online.Com.", 47001, policy) == EndpointVerdict::OfficialHost);
    }
    CHECK_FALSE(verity::net::DialsPort8078(GuardPolicy::LoopbackOnly));
    CHECK_FALSE(verity::net::DialsPort8078(GuardPolicy::PrivateLan));
    CHECK(verity::net::DialsPort8078(GuardPolicy::Operator));
    CHECK(verity::net::IsOfficialHost("endless-online.com"));
    CHECK_FALSE(verity::net::IsOfficialHost("endless-online.com.au"));
    CHECK_FALSE(verity::net::IsOfficialHost("xendless-online.com"));
    CHECK_FALSE(verity::net::IsOfficialHost(""));
    CHECK_FALSE(verity::net::IsOfficialHost("."));
}

TEST_CASE("this test build is guarded to loopback")
{
    CHECK(verity::net::kGuardPolicy == GuardPolicy::LoopbackOnly);
}
