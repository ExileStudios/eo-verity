#include "tools/world/Files.h"

#include "verity/tools/EoNumber.h"
#include "verity/tools/Text.h"

#include <algorithm>
#include <system_error>

namespace verity::tools::world {

namespace {

[[noreturn]] void fail(const std::filesystem::path& path, const char* what, const std::error_code& error)
{
    std::string text = Shown(path) + ": " + what;
    if (error) {
        text += " (" + error.message() + ")";
    }
    throw FileError(text);
}

} // namespace

std::string Shown(const std::filesystem::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::filesystem::path PathFromUtf8(const std::string& text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::vector<std::string> NamesIn(const std::filesystem::path& folder)
{
    std::vector<std::string> names;
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error)) {
        return names;
    }
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(folder)) {
        names.push_back(Shown(entry.path().filename()));
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string ReadBytes(const std::filesystem::path& path)
{
    std::error_code error;
    if (!std::filesystem::exists(path, error)) {
        fail(path, "cannot be read (no such file)", error);
    }
    try {
        return ReadFile(path);
    } catch (const std::runtime_error&) {
        fail(path, "cannot be read", {});
    }
}

void WriteBytes(const std::filesystem::path& path, std::string_view bytes)
{
    try {
        WriteFile(path, bytes);
    } catch (const std::runtime_error&) {
        std::error_code error;
        const std::filesystem::path folder = path.parent_path().empty() ? "." : path.parent_path();
        const bool there = std::filesystem::is_directory(folder, error);
        fail(path, there ? "cannot be written" : "cannot be written (no such folder)", error);
    }
}

std::string EncodeField(std::int64_t value, int width)
{
    if (value < 0) {
        throw std::out_of_range(std::to_string(value) + " does not fit " + std::to_string(width) + " byte(s)");
    }
    return EncodeEoNumber(static_cast<std::uint64_t>(value), width);
}

std::int64_t DecodeField(std::string_view bytes)
{
    return static_cast<std::int64_t>(DecodeEoNumber(bytes));
}

std::int64_t FieldMax(int width)
{
    return static_cast<std::int64_t>(EoNumberMax(width));
}

} // namespace verity::tools::world
