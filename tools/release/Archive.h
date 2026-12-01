// The release's archives. The writers make the same bytes for the same files every time, so a package is reproducible
// from its files alone: zip entries deflated at level 9 with a DOS time, Unix permissions and no extra fields; tar
// entries as ustar blocks (a pax header only for a name ustar cannot hold), owned by no one; gzip with no name and no
// time; xz at its default preset on one thread (the LXC template). The readers serve the release's checks and the
// font sources: zip (stored or deflated), tar (ustar, pax and GNU long names and links, with each entry's owner and
// permissions), gzip, xz and ar (a .deb).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace verity::release {

// An archive that cannot be read: not the format, cut short, a checksum that does not match.
class ArchiveError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// A package's files: path (relative, with '/') -> bytes, in path order (the byte order of the UTF-8 names).
using Files = std::map<std::string, std::string>;

// Raw deflate (no zlib or gzip wrapper) at `level`, with a 32 KB window.
std::string Deflate(std::string_view data, int level);

// zlib's CRC-32.
std::uint32_t Crc32(std::string_view data);

// A zip of `files`, each named STEM/PATH, in path order, all stamped `when` (seconds since 1970, UTC, taken as
// 1980-01-01 when earlier, the first time a zip holds), deflated at level 9, as permissions 0644 on Unix.
std::string WriteZip(const std::string& stem, const Files& files, std::int64_t when);

// A tar of `files` under STEM/: a folder entry (0755) for STEM and for each folder a file is in, in name order, then
// the files (0644, or 0755 where `executable` says so of the path), every entry stamped `when` and owned by uid and
// gid 0 with no owner names; two zero blocks end it, padded to a whole 10240-byte record. An empty STEM puts the
// files at the tar's root (an Incus image's metadata.yaml).
std::string WriteTar(const std::string& stem, const Files& files, std::int64_t when,
                     const std::function<bool(const std::string&)>& executable);

// `data` in gzip at level 9, with no file name and a time of 0.
std::string Gzip(std::string_view data);

// `data` in xz at preset 6 (xz's default), one thread, with a CRC-64: the same bytes on every machine.
std::string Xz(std::string_view data);

// One entry of an archive read back: its name as the archive gives it (a folder's without a trailing '/'), what it
// is, and a file's bytes. A tar's entries also carry their permissions, owner and, for a link, its target.
struct Entry {
    enum class Kind { File, Folder, Link, Other };
    std::string name;
    Kind kind = Kind::File;
    std::string data;
    unsigned mode = 0;     // the permission bits (07777)
    std::uint64_t uid = 0; // the owner's number
    std::string target;    // a symbolic or hard link's target
    bool hardLink = false; // tar type '1'
};

// Every entry of a zip, in its central directory's order; a name ending in '/' is a folder.
std::vector<Entry> ReadZip(std::string_view bytes);

// Every entry of an uncompressed tar, in order. Long names (pax "path" records, GNU 'L' entries) are applied;
// ustar's prefix is joined to the name.
std::vector<Entry> ReadTar(std::string_view bytes);

// The bytes of a gzip file (every member, when there are several).
std::string Gunzip(std::string_view bytes);

// The bytes of an xz file (every stream, when there are several).
std::string Unxz(std::string_view bytes);

// The members of an ar archive (a .deb is one), by the name in each header without its padding.
std::vector<Entry> ReadAr(std::string_view bytes);

} // namespace verity::release
