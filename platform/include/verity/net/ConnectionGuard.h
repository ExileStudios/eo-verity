// Connection guard: which servers a build may dial.
//
// The shipped config/setup.ini names the official host (game2.endless-online.com) and port 8078. A development or test
// build must never reach either, nor anything but this machine. Every connect made by the platform socket goes through
// CheckEndpoint first, and a refused endpoint is never dialled. Three policies, one per kind of build:
//
// - LoopbackOnly (every development and test build): this machine only.
// - PrivateLan (the play build: verity-clientdev build web --play-lan, CMake VERITY_GUARD_ALLOW_LAN): also a private or
//   link-local IPv4 literal, so a phone on the same network can play against a server bound to this machine's LAN
//   address.
// - Operator (the operator release: verity-clientdev build web --operator, CMake VERITY_OPERATOR_BUILD): any host the
//   operator's setup.ini names, a DNS name or an address, for a private server on the public internet.
//
// Under every policy the host must be a well-formed name or address (it becomes part of a URL) and port 8078 is never
// dialled: it is the author's own service and the official servers' port.
#pragma once

#include <string_view>

namespace verity::net {

inline constexpr int kForbiddenPort = 8078;
inline constexpr int kMinPort = 1;
inline constexpr int kMaxPort = 65535;

enum class GuardPolicy {
    LoopbackOnly,
    PrivateLan,
    Operator,
};

#if defined(VERITY_OPERATOR_BUILD) && defined(VERITY_GUARD_ALLOW_LAN)
#error "VERITY_OPERATOR_BUILD and VERITY_GUARD_ALLOW_LAN are two different builds"
#elif defined(VERITY_OPERATOR_BUILD)
inline constexpr GuardPolicy kGuardPolicy = GuardPolicy::Operator;
#elif defined(VERITY_GUARD_ALLOW_LAN)
inline constexpr GuardPolicy kGuardPolicy = GuardPolicy::PrivateLan;
#else
inline constexpr GuardPolicy kGuardPolicy = GuardPolicy::LoopbackOnly;
#endif

enum class EndpointVerdict {
    Allowed,
    EmptyHost,
    InvalidHost,
    PortOutOfRange,
    ForbiddenPort,
    HostNotAllowed,
};

// True for "localhost", an IPv4 literal in 127.0.0.0/8, and the IPv6 loopback "::1" (optionally in brackets).
// Names that merely resolve to loopback are not accepted: the guard decides on the text alone, before any lookup.
bool IsLoopbackHost(std::string_view host);

// True for an IPv4 literal in 10.0.0.0/8, 172.16.0.0/12, 192.168.0.0/16 or 169.254.0.0/16 (text alone, no lookup).
bool IsPrivateLanHost(std::string_view host);

// True for a host a URL can carry as written: a DNS name (labels of letters, digits and inner hyphens, 1 to 63
// characters each, 253 in all, no trailing dot), an IPv4 dotted quad, or an IPv6 literal (hex digits, colons and an
// embedded IPv4 tail; bare or in brackets). Nothing else: no port, user, path, space or percent sign.
bool IsValidHost(std::string_view host);

// The verdict for dialling host:port under the policy.
EndpointVerdict CheckEndpoint(std::string_view host, int port, GuardPolicy policy = kGuardPolicy);

const char* DescribeVerdict(EndpointVerdict verdict);

} // namespace verity::net
