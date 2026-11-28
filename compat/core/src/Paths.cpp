#include <compat/Paths.h>

#include <algorithm>
#include <filesystem>
#include <system_error>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace compat {

#if !defined(_WIN32)
namespace {

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c); });
    return s;
}

} // namespace
#endif

std::string ResolvePath(const std::string& path)
{
#if defined(_WIN32)
    return path;
#else
    std::string p = path;
    std::replace(p.begin(), p.end(), '\\', '/');
    std::error_code ec;
    if (p.empty() || std::filesystem::exists(p, ec)) {
        return p;
    }
    // Walk the components; for each one that does not exist, look for a case-insensitive match in its folder.
    const std::filesystem::path input(p);
    std::filesystem::path built = input.has_root_path() ? input.root_path() : std::filesystem::path();
    for (const auto& part : input.relative_path()) {
        std::filesystem::path candidate = built / part;
        if (part == "." || part == ".." || std::filesystem::exists(candidate, ec)) {
            built = candidate;
            continue;
        }
        const std::filesystem::path dir = built.empty() ? std::filesystem::path(".") : built;
        const std::string want = lower(part.string());
        bool found = false;
        // The non-throwing increment: a folder that cannot be listed, or an entry that cannot be read, ends the search
        // and the part is kept as written, as for a part that is not there.
        for (std::filesystem::directory_iterator entry(dir, ec), end; !ec && entry != end; entry.increment(ec)) {
            if (lower(entry->path().filename().string()) == want) {
                candidate = built / entry->path().filename();
                found = true;
                break;
            }
        }
        ec.clear();
        built = candidate;
        if (!found) {
            // Keep the rest as written (a file about to be created).
            continue;
        }
    }
    return built.string();
#endif
}

std::FILE* PathFopen(const char* path, const char* mode)
{
    return std::fopen(ResolvePath(path != nullptr ? path : "").c_str(), mode);
}

int PathRemove(const char* path)
{
    return std::remove(ResolvePath(path != nullptr ? path : "").c_str());
}

int PathAccess(const char* path, int mode)
{
#if defined(_WIN32)
    return _access(ResolvePath(path != nullptr ? path : "").c_str(), mode);
#else
    return ::access(ResolvePath(path != nullptr ? path : "").c_str(), mode);
#endif
}

} // namespace compat
