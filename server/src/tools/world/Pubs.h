// The client pubs (EIF, ENF, ESF, ECF; EOSERV_IMPORT.md 4.1, 4.2).
//
// Every source keeps the original's record layout; only the parts differ. A pub is read here from its first part and
// the parts after it (EOSERV's dat001.eif, dat002.eif ... or one file), and written as the original server and the
// 0.0.28 client read it: the same 10-byte header in every part, then the records in order, 900 a part (250 for
// classes). CheckParts is the server's own start-up rule for a mixed server (server/src/versions/Versions.cpp).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace verity::tools::world {

inline constexpr std::size_t kPubHeader = 10;
// A part a client lacks is sent over the protocol; a part over this many bytes of records cannot be
// (EOSERV src/eodata.cpp, the 63,992-byte check).
inline constexpr std::size_t kPubSendLimit = 63992;

struct PubKind {
    const char* name;   // eif, enf, esf, ecf
    const char* prefix; // pub/<prefix>NNN.<name>
    std::size_t fixed;  // the bytes after the name (and the shout)
    std::size_t perPart;
    bool twoNames; // ESF: a name and a shout

    std::string Magic() const; // EIF, ENF, ESF, ECF
    std::string PartName(int part) const;
};

// eif, enf, esf, ecf, in that order.
const std::array<PubKind, 4>& PubKinds();
// The kind named `name`; throws std::out_of_range for any other.
const PubKind& PubKindNamed(std::string_view name);

// A field in the bytes after the name: offset and width.
struct PubField {
    std::size_t offset;
    std::size_t width;
};

// ENF fields, as Npcvalues.cpp and EOSERV's eodata.cpp read them.
inline constexpr PubField kEnfType{7, 2};
inline constexpr PubField kEnfVendor{9, 2};
inline constexpr std::int64_t kNpcShop = 6;
inline constexpr std::int64_t kNpcInn = 7;
inline constexpr std::int64_t kNpcSkills = 14;
inline constexpr std::int64_t kNpcQuest = 15;

// A pub file that cannot be read as its kind.
class PubError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The size of the record at `at`, or 0 when it runs past the end (Versions.cpp's recordSize).
std::size_t PubRecordSize(const PubKind& kind, std::string_view data, std::size_t at);

struct Pub {
    const PubKind* kind = nullptr;
    std::string header;                           // the first part's 10 bytes: magic, rid (4), count (2), version (1)
    std::vector<std::string> records;             // each record's bytes, in order
    std::vector<std::filesystem::path> partsRead; // the files read, in order

    std::int64_t Count() const;
    std::string NameOf(std::size_t index) const;
    std::string FixedOf(std::size_t index) const;
    std::int64_t Field(std::size_t index, PubField at) const;
    // Throws std::out_of_range when `value` does not fit the field.
    void SetField(std::size_t index, PubField at, std::int64_t value);
};

// The files of a source pub: the first, and when its name holds 001, the 002, 003 ... after it that exist
// (EOSERV's convert_pub_filename turns the first "001" of the name into the part number).
std::vector<std::filesystem::path> PubSourceParts(const std::filesystem::path& first);

// A source pub: the header of its first part, then records from each part (after its own 10-byte header) until the
// header's count is read, as EOSERV's read_pub_files does. Bytes after the last counted record are ignored, as
// EOSERV ignores them. Throws PubError, or FileError for a file that cannot be read.
Pub ReadSourcePub(const PubKind& kind, const std::filesystem::path& first);

// The parts as the original writes them: each the 10-byte header, then up to perPart records.
std::vector<std::string> SplitPub(const Pub& pub);

// Writes pub/<prefix>001.<kind> ... into `folder`; returns (file name, bytes of records) for each.
std::vector<std::pair<std::string, std::size_t>> WritePubParts(const Pub& pub, const std::filesystem::path& folder);

// A part file of `kind`: <prefix>NNN.<kind>, three ASCII digits (the original's "%03d" names), its letters in
// any ASCII case (Windows, where the original ran, finds a file in any case).
bool IsPubPart(const PubKind& kind, std::string_view name);

// Every part file of `kind` in `folder`, sorted by name (its UTF-8 bytes); none when there is no folder.
std::vector<std::filesystem::path> PubPartFiles(const PubKind& kind, const std::filesystem::path& folder);

// Removes every part of `kind` from `folder` (a base folder's own, before the import writes its parts).
// Throws FileError.
void RemovePubParts(const PubKind& kind, const std::filesystem::path& folder);

// The server's start-up check of a mixed server's pubs (Versions.cpp CheckPubParts), word for word: the problems, or
// none when the 0.0.28 client reads every part. Each problem names its file with '/' between folders.
std::vector<std::string> CheckPubParts(const std::filesystem::path& folder);

} // namespace verity::tools::world
