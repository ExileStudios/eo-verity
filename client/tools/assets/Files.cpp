#include "Files.h"

#include "verity/tools/Text.h"

#include <algorithm>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <climits>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace fs = std::filesystem;

namespace verity::tools::assets {

fs::path PathFromUtf8(const std::string& text)
{
    return fs::path(std::u8string(text.begin(), text.end()));
}

std::string Utf8(const fs::path& path)
{
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

std::string Shown(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::vector<std::string> NamesIn(const fs::path& folder)
{
    std::vector<std::string> names;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        const std::u8string name = it->path().filename().u8string();
        names.emplace_back(name.begin(), name.end());
    }
    if (error) {
        throw AssetError(Shown(folder) + ": cannot be listed (" + error.message() + ")");
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string ReadBytes(const fs::path& path)
{
    if (IsFolder(path)) {
        throw AssetError(Shown(path) + ": a folder, not a file");
    }
    try {
        return tools::ReadFile(path);
    } catch (const std::runtime_error&) {
        throw AssetError(Shown(path) + ": cannot be read");
    }
}

void WriteBytes(const fs::path& path, std::string_view bytes)
{
    try {
        tools::WriteFile(path, bytes);
    } catch (const std::runtime_error&) {
        throw AssetError(Shown(path) + ": cannot be written");
    }
}

void CopyWithTime(const fs::path& from, const fs::path& to)
{
    // whole or not at all (WriteBytes); the time last, so a copy stopped before it has a time of its own and is not
    // taken for current
    WriteBytes(to, ReadBytes(from));
    std::error_code error;
    fs::last_write_time(to, fs::last_write_time(from, error), error);
    if (!error) {
        fs::permissions(to, fs::status(from).permissions(), error);
    }
    if (error) {
        throw AssetError(Shown(from) + ": cannot be copied to " + Shown(to) + " (" + error.message() + ")");
    }
}

void CopyAsNew(const fs::path& from, const fs::path& to)
{
    WriteBytes(to, ReadBytes(from));
}

bool SameTime(const fs::path& a, const fs::path& b)
{
    std::error_code error;
    const auto timeA = fs::last_write_time(a, error);
    if (error) {
        return false;
    }
    const auto timeB = fs::last_write_time(b, error);
    return !error && timeA == timeB;
}

bool IsFile(const fs::path& path)
{
    std::error_code error;
    return fs::is_regular_file(path, error);
}

bool IsFolder(const fs::path& path)
{
    std::error_code error;
    return fs::is_directory(path, error);
}

bool Exists(const fs::path& path)
{
    std::error_code error;
    return fs::exists(path, error);
}

void RemoveFile(const fs::path& path)
{
    std::error_code error;
    if (fs::exists(path, error) && !fs::remove(path, error)) {
        throw AssetError(Shown(path) + ": cannot be removed (" + error.message() + ")");
    }
}

fs::path ProgramFolder()
{
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    buffer.resize(size);
    return fs::path(buffer).parent_path();
#elif defined(__APPLE__)
    char buffer[PATH_MAX];
    std::uint32_t size = sizeof buffer;
    if (_NSGetExecutablePath(buffer, &size) != 0) {
        return fs::current_path();
    }
    std::error_code error;
    const fs::path real = fs::canonical(buffer, error);
    return (error ? fs::path(buffer) : real).parent_path();
#else
    std::error_code error;
    const fs::path self = fs::read_symlink("/proc/self/exe", error);
    return error ? fs::current_path() : self.parent_path();
#endif
}

void LowerOwnPriority()
{
#ifdef _WIN32
    SetPriorityClass(GetCurrentProcess(), IDLE_PRIORITY_CLASS);
#else
    (void)!nice(19);
#endif
}

namespace {

void need(std::string_view data, std::size_t at, std::size_t size, const char* what)
{
    if (at > data.size() || data.size() - at < size) {
        throw AssetError(std::string(what) + ": truncated");
    }
}

} // namespace

std::uint16_t U16(std::string_view data, std::size_t at, const char* what)
{
    need(data, at, 2, what);
    const unsigned low = static_cast<unsigned char>(data[at]);
    const unsigned high = static_cast<unsigned char>(data[at + 1]);
    return static_cast<std::uint16_t>(low | high << 8U);
}

std::uint32_t U32(std::string_view data, std::size_t at, const char* what)
{
    need(data, at, 4, what);
    std::uint32_t value = 0;
    for (std::size_t i = 4; i-- > 0;) {
        value = value << 8U | static_cast<unsigned>(static_cast<unsigned char>(data[at + i]));
    }
    return value;
}

void PutU16(std::string& data, std::size_t at, std::uint16_t value)
{
    data[at] = static_cast<char>(static_cast<unsigned>(value) & 0xFFU);
    data[at + 1] = static_cast<char>(static_cast<unsigned>(value) >> 8U);
}

void PutU32(std::string& data, std::size_t at, std::uint32_t value)
{
    for (std::size_t i = 0; i < 4; ++i) {
        data[at + i] = static_cast<char>((value >> (8U * i)) & 0xFFU);
    }
}

void AppendU16(std::string& data, std::uint16_t value)
{
    data.append(2, '\0');
    PutU16(data, data.size() - 2, value);
}

void AppendU32(std::string& data, std::uint32_t value)
{
    data.append(4, '\0');
    PutU32(data, data.size() - 4, value);
}

} // namespace verity::tools::assets
