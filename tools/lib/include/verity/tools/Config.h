// The settings of the servers an import reads: EOSERV's and etheos's INI files, read as their Config::Read reads them
// (EOSERV src/config.cpp), and REOSERV's TOML (config/Config.toml, then config/Config.local.toml over it, as REOSERV's
// src/settings.rs layers them; read with toml++). Each keeps the files it read and the file every key came from, for
// a fingerprint and for an issue's `file`.
#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace verity::tools {

// A settings file that cannot be read, or is not what its format allows: the message names the file.
class ConfigError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// An EOSERV INI file and the files it reads. A line is trimmed; an empty line, one starting with '#' and one with no
// '=' are skipped; the key is the text before the first '=', the value the text after it, its escapes (\t, \r,
// \n and a doubled backslash) unescaped. REQUIRE and INCLUDE read another file, INCLUDE_NOWARN one that may be missing
// (paths from the root, the server's own folder). A later value of a key replaces an earlier one. A line longer than
// 4095 bytes is read in pieces, as fgets reads it. Values are the bytes the files hold.
class EoservConfig {
public:
    explicit EoservConfig(std::filesystem::path root) : root_(std::move(root)) {}

    // Reads `name` (from the root); a missing file throws ConfigError when `required`, and is false otherwise. A file
    // that includes itself, directly or not and by any name (another case of its letters on Windows, a link to it),
    // throws ConfigError, as do files that include each other more than kMaxIncludeDepth deep (EOSERV has no bound:
    // it recurses until its stack runs out).
    bool read(const std::filesystem::path& name, bool required = true);

    static constexpr std::size_t kMaxIncludeDepth = 64;

    const std::string* get(const std::string& key) const;
    const std::map<std::string, std::string>& values() const { return values_; }
    // The keys in the order they first appear.
    const std::vector<std::string>& keys() const { return keys_; }
    // The file (relative to the root, with '/') that set `key` last, or "".
    std::string where(const std::string& key) const;
    // Every file read, relative to the root with '/', in order.
    const std::vector<std::string>& files() const { return files_; }

private:
    std::filesystem::path root_;
    std::map<std::string, std::string> values_;
    std::map<std::string, std::string> where_;
    std::vector<std::string> keys_;
    std::vector<std::string> files_;
    std::vector<std::filesystem::path> reading_; // the files being read, innermost last
};

// config.ini of `folder` and every file it reads; none when it has no config.ini.
EoservConfig ReadEoservConfig(const std::filesystem::path& folder);

// One setting of a TOML document, under its dotted name ("board.admin_board"). Tables are flattened; an array (an
// array of tables too) stays one setting.
struct TomlSetting {
    enum class Kind { String, Integer, Float, Boolean, Date, Time, DateTime, Array };
    Kind kind = Kind::String;
    // String: the value (UTF-8). Every other kind: the value as TOML writes it (toml++'s formatter).
    std::string text;
    long long integer = 0;
    double number = 0;
    bool boolean = false;
    std::string file; // the file it came from, as named to ReadTomlSettings
};

struct TomlSettings {
    std::map<std::string, TomlSetting> values;
    std::vector<std::string> files; // the files read, in order

    const TomlSetting* find(const std::string& name) const;
};

// The TOML files `names` of `root`, in order, each over the ones before it, key by key; a missing file is skipped.
// Throws ConfigError ("NAME: line L, column C: what") for one that is not UTF-8 TOML.
TomlSettings ReadTomlSettings(const std::filesystem::path& root, const std::vector<std::string>& names);

// REOSERV's: config/Config.toml, then config/Config.local.toml.
TomlSettings ReadReoservSettings(const std::filesystem::path& root);

} // namespace verity::tools
