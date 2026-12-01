// The world tool's file access and its numbers: whole files read and written as bytes, and the original's base-253
// fields (verity_toollib's EoNumber) for the signed values the converters work in.
#pragma once

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace verity::tools::world {

// A file the tool cannot read, write or remove: "PATH: cannot be read (the system's reason)".
class FileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The path as the tool shows it: UTF-8, as given (its separators kept).
std::string Shown(const std::filesystem::path& path);

// A path from UTF-8 text.
std::filesystem::path PathFromUtf8(const std::string& text);

// The names in `folder` (UTF-8), sorted by their bytes; none when it is not a folder.
std::vector<std::string> NamesIn(const std::filesystem::path& folder);

// The file's bytes (verity_toollib's ReadFile). Throws FileError, also for a folder.
std::string ReadBytes(const std::filesystem::path& path);

// Writes `bytes` as the whole file, replacing one that is there. Throws FileError.
void WriteBytes(const std::filesystem::path& path, std::string_view bytes);

// EncodeEoNumber for a field of `width` bytes; throws std::out_of_range for a value below 0 or past the field's
// largest ("VALUE does not fit WIDTH byte(s)").
std::string EncodeField(std::int64_t value, int width);

// DecodeEoNumber: a 254, or a 0, ends the number; no bytes read as 0.
std::int64_t DecodeField(std::string_view bytes);

// The largest value a field of `width` (1 to 4) bytes holds.
std::int64_t FieldMax(int width);

} // namespace verity::tools::world
