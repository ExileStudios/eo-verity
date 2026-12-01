#include <verity/net/ConnectionGuard.h>

#include <array>
#include <cstddef>

namespace verity::net {

namespace {

constexpr int kLoopbackFirstOctet = 127;
constexpr int kPrivateClassA = 10;  // 10.0.0.0/8
constexpr int kPrivateClassB = 172; // 172.16.0.0/12: second octet 16..31
constexpr int kPrivateClassBLow = 16;
constexpr int kPrivateClassBHigh = 31;
constexpr int kPrivateClassC = 192; // 192.168.0.0/16
constexpr int kPrivateClassCSecond = 168;
constexpr int kLinkLocalFirst = 169; // 169.254.0.0/16
constexpr int kLinkLocalSecond = 254;
constexpr int kMaxOctet = 255;
constexpr std::size_t kOctetCount = 4;
constexpr std::size_t kMaxOctetDigits = 3;
constexpr int kDecimalBase = 10;
constexpr std::size_t kMaxNameLength = 253; // RFC 1035, without the trailing dot
constexpr std::size_t kMaxLabelLength = 63; // RFC 1035
constexpr std::size_t kIpv6Groups = 8;      // 16-bit groups in an IPv6 address
constexpr std::size_t kIpv4TailGroups = 2;  // an embedded IPv4 tail fills two of them
constexpr std::size_t kMaxGroupDigits = 4;

bool IsDigit(char c)
{
    return c >= '0' && c <= '9';
}

bool IsLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool IsHexDigit(char c)
{
    return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool EqualsIgnoringCase(std::string_view left, std::string_view right)
{
    if (left.size() != right.size())
        return false;
    for (std::size_t i = 0; i < left.size(); ++i) {
        char a = left[i];
        char b = right[i];
        if (a >= 'A' && a <= 'Z')
            a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z')
            b = static_cast<char>(b - 'A' + 'a');
        if (a != b)
            return false;
    }
    return true;
}

std::string_view WithoutBrackets(std::string_view host)
{
    if (host.size() >= 2 && host.front() == '[' && host.back() == ']')
        return host.substr(1, host.size() - 2);
    return host;
}

// Parses a dotted-quad IPv4 literal: exactly four decimal octets of one to three digits, each at most 255.
bool ParseIpv4(std::string_view text, std::array<int, kOctetCount>& octets)
{
    std::size_t index = 0;
    std::size_t position = 0;
    while (index < kOctetCount) {
        std::size_t digits = 0;
        int value = 0;
        while (position < text.size() && IsDigit(text[position])) {
            value = value * kDecimalBase + (text[position] - '0');
            ++digits;
            ++position;
            if (digits > kMaxOctetDigits)
                return false;
        }
        if (digits == 0 || value > kMaxOctet)
            return false;
        octets[index++] = value;
        if (index < kOctetCount) {
            if (position >= text.size() || text[position] != '.')
                return false;
            ++position;
        }
    }
    return position == text.size();
}

bool IsIpv4(std::string_view text)
{
    std::array<int, kOctetCount> octets{};
    return ParseIpv4(text, octets);
}

// The groups of one side of an IPv6 literal's "::" (or of the whole literal without one): hex groups of one to four
// digits separated by single colons, the last one of the address possibly a dotted IPv4 tail. Counts the 16-bit groups.
bool CountIpv6Groups(std::string_view side, bool may_end_in_ipv4, std::size_t& groups)
{
    groups = 0;
    if (side.empty())
        return true;
    std::size_t start = 0;
    while (true) {
        const std::size_t colon = side.find(':', start);
        const std::string_view group = side.substr(start, colon == std::string_view::npos ? side.npos : colon - start);
        const bool last = colon == std::string_view::npos;
        if (last && may_end_in_ipv4 && group.find('.') != std::string_view::npos) {
            if (!IsIpv4(group))
                return false;
            groups += kIpv4TailGroups;
            return true;
        }
        if (group.empty() || group.size() > kMaxGroupDigits)
            return false;
        for (const char c : group) {
            if (!IsHexDigit(c))
                return false;
        }
        ++groups;
        if (last)
            return true;
        start = colon + 1;
    }
}

bool IsIpv6(std::string_view text)
{
    const std::size_t gap = text.find("::");
    if (gap == std::string_view::npos) {
        std::size_t groups = 0;
        return CountIpv6Groups(text, true, groups) && groups == kIpv6Groups;
    }
    if (text.find("::", gap + 1) != std::string_view::npos)
        return false;
    std::size_t before = 0;
    std::size_t after = 0;
    return CountIpv6Groups(text.substr(0, gap), false, before) && CountIpv6Groups(text.substr(gap + 2), true, after) &&
           before + after < kIpv6Groups;
}

// A DNS host name (RFC 1123): dot-separated labels of letters, digits and hyphens, none starting or ending with a
// hyphen; the last label is not all digits, so that "1.2.3" is not taken for a name.
bool IsDnsName(std::string_view name)
{
    if (name.empty() || name.size() > kMaxNameLength)
        return false;
    std::size_t start = 0;
    std::string_view label;
    while (start <= name.size()) {
        const std::size_t dot = name.find('.', start);
        label = name.substr(start, dot == std::string_view::npos ? name.npos : dot - start);
        if (label.empty() || label.size() > kMaxLabelLength || label.front() == '-' || label.back() == '-')
            return false;
        for (const char c : label) {
            if (!IsLetter(c) && !IsDigit(c) && c != '-')
                return false;
        }
        if (dot == std::string_view::npos)
            break;
        start = dot + 1;
    }
    for (const char c : label) {
        if (!IsDigit(c))
            return true;
    }
    return false;
}

} // namespace

bool IsLoopbackHost(std::string_view host)
{
    host = WithoutBrackets(host);
    if (host.empty())
        return false;
    if (EqualsIgnoringCase(host, "localhost") || host == "::1")
        return true;
    std::array<int, kOctetCount> octets{};
    return ParseIpv4(host, octets) && octets[0] == kLoopbackFirstOctet;
}

bool IsPrivateLanHost(std::string_view host)
{
    std::array<int, kOctetCount> octets{};
    if (!ParseIpv4(host, octets))
        return false;
    return octets[0] == kPrivateClassA ||
           (octets[0] == kPrivateClassB && octets[1] >= kPrivateClassBLow && octets[1] <= kPrivateClassBHigh) ||
           (octets[0] == kPrivateClassC && octets[1] == kPrivateClassCSecond) ||
           (octets[0] == kLinkLocalFirst && octets[1] == kLinkLocalSecond);
}

bool IsValidHost(std::string_view host)
{
    const std::string_view bare = WithoutBrackets(host);
    if (bare.size() != host.size())
        return IsIpv6(bare);
    return IsIpv4(host) || IsIpv6(host) || IsDnsName(host);
}

EndpointVerdict CheckEndpoint(std::string_view host, int port, GuardPolicy policy)
{
    if (host.empty())
        return EndpointVerdict::EmptyHost;
    if (IsOfficialHost(host))
        return EndpointVerdict::OfficialHost;
    if (!IsValidHost(host))
        return EndpointVerdict::InvalidHost;
    if (port < kMinPort || port > kMaxPort)
        return EndpointVerdict::PortOutOfRange;
    if (port == kForbiddenPort && !DialsPort8078(policy))
        return EndpointVerdict::ForbiddenPort;
    switch (policy) {
    case GuardPolicy::Operator:
        return EndpointVerdict::Allowed;
    case GuardPolicy::PrivateLan:
        return IsLoopbackHost(host) || IsPrivateLanHost(host) ? EndpointVerdict::Allowed
                                                              : EndpointVerdict::HostNotAllowed;
    case GuardPolicy::LoopbackOnly:
        break;
    }
    return IsLoopbackHost(host) ? EndpointVerdict::Allowed : EndpointVerdict::HostNotAllowed;
}

const char* DescribeVerdict(EndpointVerdict verdict)
{
    switch (verdict) {
    case EndpointVerdict::Allowed:
        return "allowed";
    case EndpointVerdict::EmptyHost:
        return "empty host";
    case EndpointVerdict::InvalidHost:
        return "not a host name or address";
    case EndpointVerdict::PortOutOfRange:
        return "port out of range";
    case EndpointVerdict::ForbiddenPort:
        return "this build never dials port 8078";
    case EndpointVerdict::HostNotAllowed:
        return "this build only connects to this machine (and, in the play build, a private LAN address)";
    case EndpointVerdict::OfficialHost:
        return "the official Endless Online servers are never dialled";
    }
    return "unknown verdict";
}

} // namespace verity::net
