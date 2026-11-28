// The asset tools' files and bytes: UTF-8 paths, whole files, the copies the step makes, and little-endian fields
// read from a buffer with their bounds checked.
#pragma once

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace verity::tools::assets {

// A failure the step reports as one line and exit 1.
class AssetError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// A path from UTF-8 text, and a path as UTF-8 text with '/' between its parts on every system.
std::filesystem::path PathFromUtf8(const std::string& text);
std::string Utf8(const std::filesystem::path& path);
// The path as the step shows it: UTF-8, its separators as the system writes them.
std::string Shown(const std::filesystem::path& path);

// The entries in `folder` (UTF-8 names), sorted by their bytes, which is the order of their characters.
std::vector<std::string> NamesIn(const std::filesystem::path& folder);

std::string ReadBytes(const std::filesystem::path& path);
// Whole or not at all: tools::WriteFile's new file in the old one's place.
void WriteBytes(const std::filesystem::path& path, std::string_view bytes);

// A copy with the source's modification time and permissions (the data copy keeps a copy whose size and time are
// its source's exactly, and copies again on any difference), and a copy that is a new file (its time now).
void CopyWithTime(const std::filesystem::path& from, const std::filesystem::path& to);
void CopyAsNew(const std::filesystem::path& from, const std::filesystem::path& to);

// The ending of a record the step keeps of what an output was made from (FILE.inputs): read by the step, never listed
// in the manifest or sent.
inline constexpr const char* kRecordSuffix = ".inputs";

// Whether `a` and `b` have the same modification time, exactly.
bool SameTime(const std::filesystem::path& a, const std::filesystem::path& b);

bool IsFile(const std::filesystem::path& path);
bool IsFolder(const std::filesystem::path& path);
bool Exists(const std::filesystem::path& path);
void RemoveFile(const std::filesystem::path& path);

// The folder this program runs from.
std::filesystem::path ProgramFolder();

// This process at the lowest CPU priority: Idle on Windows, nice 19 elsewhere.
void LowerOwnPriority();

// Little-endian fields of `data` at `at`; past the end throws AssetError("WHAT: truncated").
std::uint16_t U16(std::string_view data, std::size_t at, const char* what);
std::uint32_t U32(std::string_view data, std::size_t at, const char* what);
void PutU16(std::string& data, std::size_t at, std::uint16_t value);
void PutU32(std::string& data, std::size_t at, std::uint32_t value);
void AppendU16(std::string& data, std::uint16_t value);
void AppendU32(std::string& data, std::uint32_t value);

} // namespace verity::tools::assets
