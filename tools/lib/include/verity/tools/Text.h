// Text as the host tools read it: a file's bytes, ASCII case and blanks, and the client's code page, Windows-1252
// (docs/server/EOSERV_IMPORT.md 3.1), against the UTF-8 newer servers keep.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace verity::tools {

// The bytes of the file at `path`; throws std::runtime_error("cannot read PATH") when it cannot be opened. A
// std::string is a path in the native narrow encoding, as main's argv gives it (on Windows the ANSI code page); give a
// std::filesystem::path made from UTF-8 (path(std::u8string)) for a name that came as UTF-8.
std::string ReadFile(const std::filesystem::path& path);

// Replaces the file at `path` with `bytes`, as they are (no line-break translation); throws
// std::runtime_error("cannot write PATH") when it cannot be written. The bytes go to a new file in the same folder,
// which then takes the old file's place: the file is the old one or the new one, never part of either, and a write
// that fails removes its new file and leaves the old one as it was.
void WriteFile(const std::filesystem::path& path, std::string_view bytes);

// Copies the file `from` to `to`, replacing a file already there, and every file and folder under the folder `from`
// into the folder `to` (made if missing), replacing a file of the same name and keeping what only `to` holds: what
// std::filesystem::copy_file and copy do with copy_options::overwrite_existing, which MinGW's libstdc++ 13 refuses
// with "File exists" whenever the target file is there. Throws std::filesystem::filesystem_error.
void CopyFileOver(const std::filesystem::path& from, const std::filesystem::path& to);
void CopyFolderInto(const std::filesystem::path& from, const std::filesystem::path& to);

// std::filesystem::remove_all, read-only files too (git's objects are): MSVC's library removes those on Windows,
// MinGW's libstdc++ stops at the first with "Access is denied". The second form reports in `ec` instead of throwing.
void RemoveAll(const std::filesystem::path& path);
void RemoveAll(const std::filesystem::path& path, std::error_code& ec);

// A path from UTF-8 text (an argument, a JSON or TOML value), and a path as UTF-8 text, its separators as the system
// writes them. std::filesystem::path(std::string) and path::string() take and give the narrow encoding instead (on
// Windows the ANSI code page, which throws for a character it lacks); these hold every name.
std::filesystem::path PathFromUtf8(std::string_view text);
std::string PathToUtf8(const std::filesystem::path& path);

// ASCII letters lowered; every other byte as it is.
std::string Lower(std::string s);
// ASCII letters raised; every other byte as it is.
std::string Upper(std::string s);
// Without the spaces, tabs, carriage returns and newlines at either end.
std::string Trim(const std::string& s);

// True when `bytes` has a byte above 0x7F and every such byte is part of a well-formed UTF-8 sequence: text that
// reads as UTF-8 and could not be plain ASCII.
bool ReadsAsUtf8(const std::string& bytes);

// The Windows-1252 byte of the code point `code`, or -1 when it has none.
int Cp1252Of(unsigned code);

// UTF-8 to Windows-1252: a character with no Windows-1252 form, or a broken sequence, becomes '?' and sets
// `unmappable`.
std::string Utf8ToCp1252(const std::string& s, bool& unmappable);

// True when every byte of `s` is part of well-formed UTF-8 (plain ASCII is).
bool IsUtf8(const std::string& s);

// Windows-1252 to UTF-8. The five bytes the code page leaves undefined (0x81 0x8D 0x8F 0x90 0x9D) become U+0081 ...,
// as Windows' MultiByteToWideChar reads them, so no byte is lost.
std::string Cp1252ToUtf8(const std::string& s);

// `s` when it is UTF-8; otherwise `s` read as Windows-1252: text whose encoding is not known (a path from the command
// line, a database's message) made safe for a UTF-8 document.
std::string AsUtf8(const std::string& s);

// Latin-1 (ISO 8859-1) to UTF-8, and back: a character above U+00FF, or a broken sequence, becomes '?' and sets
// `unmappable`.
std::string Latin1ToUtf8(const std::string& s);
std::string Utf8ToLatin1(const std::string& s, bool& unmappable);

} // namespace verity::tools
