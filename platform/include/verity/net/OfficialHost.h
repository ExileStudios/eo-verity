// The official Endless Online servers, which nothing EO Verity ships ever points at: the client's connection guard
// (ConnectionGuard.h, every build) and verity-assets' --site-server and --server (client/tools/assets) refuse them on
// every port. Header only, with nothing but the standard library, so the asset tools share it without linking the
// client's platform.
#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace verity::net {

// True for endless-online.com and any name under it (game2.endless-online.com, ...), without regard to case and with
// one trailing dot allowed, and for the literal addresses the official names were written as in the shipped files
// (none so far). The text alone decides; nothing is looked up.
inline bool IsOfficialHost(std::string_view host)
{
    // The official domain; every official name found (the archive's setup.ini files: game.endless-online.com,
    // game2.endless-online.com; the codebase: www.endless-online.com) is under it.
    constexpr std::string_view kOfficialDomain = "endless-online.com";
    // The literal addresses the official names were written as in the shipped files: none so far.
    constexpr std::array<std::string_view, 0> kOfficialAddresses{};
    if (!host.empty() && host.back() == '.')
        host.remove_suffix(1);
    for (const std::string_view address : kOfficialAddresses) {
        if (host == address)
            return true;
    }
    if (host.size() < kOfficialDomain.size())
        return false;
    const std::size_t start = host.size() - kOfficialDomain.size();
    for (std::size_t i = 0; i < kOfficialDomain.size(); ++i) {
        char c = host[start + i];
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
        if (c != kOfficialDomain[i])
            return false;
    }
    return start == 0 || host[start - 1] == '.';
}

} // namespace verity::net
