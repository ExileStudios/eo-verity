// EOSERV's and etheos's INI files as the world import reads them: verity_toollib's EoservConfig (Config::Read,
// [E] src/config.cpp) rooted at the source server's folder, and the numbers and flags in them as EOSERV reads them
// (util::tdparse, util::to_int, util::to_float, util::explode; [E] src/util.cpp, src/util/variant.cpp).
#pragma once

#include "verity/tools/Config.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace verity::tools::world {

class EoservSettings {
public:
    explicit EoservSettings(std::filesystem::path root);

    // Reads `name` (a path from the root) and what it includes; throws verity::tools::ConfigError when it cannot.
    void Read(const std::filesystem::path& name);

    // A file a setting names: the root, then the value (latin-1 bytes, as EOSERV opens them), normalised, with no
    // separator at its end.
    std::filesystem::path PathOf(const std::string& value) const;

    // The value of `key` (latin-1 bytes), if the files set it.
    std::optional<std::string> Get(const std::string& key) const;
    std::string Get(const std::string& key, const std::string& fallback) const;
    bool Has(const std::string& key) const { return config_.get(key) != nullptr; }
    // The keys in the order they first appear.
    const std::vector<std::string>& Keys() const { return config_.keys(); }
    // The file (from the root, with '/', UTF-8) that set `key` last, or "".
    std::string Where(const std::string& key) const;
    // Every file read, from the root with '/', UTF-8, in order.
    std::vector<std::string> Files() const;
    const std::filesystem::path& Root() const { return root_; }

private:
    std::filesystem::path root_;
    EoservConfig config_;
};

// util::tdparse: digits with a decimal point, each run ended by a unit (s, m, ms, %, k, h, d) or by the end; a "-"
// anywhere negates the whole; any other character is skipped.
double TdParse(const std::string& text);
// util::to_int: tdparse toward zero. A value past what 64 bits hold is the nearest that fits.
std::int64_t ToInt(const std::string& text);
// util::explode: every piece, empty ones included.
std::vector<std::string> Explode(char delimiter, const std::string& text);

// The source's text (latin-1, one character a byte) as UTF-8, for the report.
std::string ShownText(const std::string& latin1);

} // namespace verity::tools::world
