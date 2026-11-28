// The compressed forms the asset step writes: a file's gzip and brotli copies (FILE.gz, FILE.br), which a static server
// sends for Accept-Encoding, and each bitmap of a library's pack as raw deflate, which browsers inflate with
// DecompressionStream. The settings are the step's own since 1.0.0, so a site's files come out byte for byte the same:
// zlib at level 9 with its default memory level and strategy, and brotli in its generic mode.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace verity::tools::assets {

// gzip at level 9: zlib's gzip wrapper with no name and a time of 0.
std::string Gzip(std::string_view data);

// Raw deflate (no header) at level 9, with a 32 KiB window.
std::string DeflateRaw(std::string_view data);
// Raw deflate back to the bytes; throws AssetError on data that is not.
std::string InflateRaw(std::string_view data);

// Brotli at `quality` with a window of 2^lgwin bytes; the block size is brotli's choice for the quality.
std::string Brotli(std::string_view data, int quality, int lgwin);

// A gzip or brotli file back to its bytes, for checking a copy the step wrote before: none when it is not one whole
// stream with nothing after it (a copy cut short, or not one at all), or when it holds more than `limit` bytes.
std::optional<std::string> Gunzip(std::string_view data, std::size_t limit);
std::optional<std::string> Unbrotli(std::string_view data, std::size_t limit);

} // namespace verity::tools::assets
