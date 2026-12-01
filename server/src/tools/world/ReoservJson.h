// REOSERV's JSON pubs (Config.toml server.generate_pub = true), read as REOSERV reads them at start-up.
//
// With generate_pub, REOSERV builds every pub from data/pub/<kind>/*.json each time it starts and writes the binary
// files from them ([R] src/utils/load_*_file.rs, load_json): one record a file, the files in name order (glob), a
// record's id its place in that order. The client pubs get an "eof" record at the end, version 0, and a rid that is
// the CRC-32/CKSUM of the file from its count on, as eolib numbers. Drops and npc talk come from the npcs' files too
// (`drops`, `talk_rate`, `talk_messages`), by the same place.
//
// Each field is read as REOSERV reads it: a number that is not a whole number of 0 or more is 0 (as_u64,
// unwrap_or), a missing text is empty, and a value is cut to 32 bits (as i32). What eolib cannot write stops REOSERV
// at start-up (an `unwrap` or a failed save), and is reported as source_unreadable: a missing array, a fixed array of
// the wrong length, a number past its field (0 to 253 a char, 253^2 a short, 253^3 a three; the top value written
// as 0, as eolib's encode_number pads it), a file that is not JSON as serde_json reads it.
//
// One thing is not copied: eolib writes a text's length as its UTF-8 bytes and the text in Windows-1252, so a name
// with a character outside ASCII comes out one record off in REOSERV's own file. The pubs here hold the right length.
#pragma once

#include "verity/tools/Json.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace verity::tools::world {

// What stops REOSERV at start-up: its message names the file and the field.
class JsonPubError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// One field of a client pub record: REOSERV's JSON key and the field's width in bytes. A field with no key is a
// constant byte eo-protocol writes ([P] xml/pub/protocol.xml); a flag is a bool written as a short.
struct JsonPubField {
    const char* key;
    int width;
    bool flag = false;
    std::int64_t constant = 0;
};

// A client pub's JSON: its kind (eif, enf, esf, ecf), its folder under data/pub, its fields in record order.
struct JsonClientPub {
    const char* kind;
    const char* folder;
    const std::vector<JsonPubField>* fields;
};
const std::vector<JsonClientPub>& JsonClientPubs();

// The folder under data/pub of a server pub's records: shops, masters, inns, drops, talk.
std::string JsonServerFolder(const std::string& what);

// `v.as_u64().unwrap_or(0) as i32`: a whole number from 0 to 2^64 - 1, cut to 32 bits; anything else 0.
std::int64_t JsonAsI32(const JsonValue* value);

// eolib's add_char/add_short/add_three/add_int: the first `width` bytes of encode_number. Throws JsonPubError for a
// value the field cannot hold.
std::string EolibNumber(std::int64_t value, int width, const std::string& where);

// CRC-32/CKSUM (the crc crate's CRC_32_CKSUM): poly 0x04C11DB7, no reflection, init 0, out xor 0xFFFFFFFF.
std::uint32_t Cksum(std::string_view data);

// REOSERV's rid for a client pub whose bytes from the count on are `afterRid`: the checksum as an i32, encoded as 4
// eolib bytes, read back as two shorts. Nothing when encode_number refuses it (REOSERV stops at start-up).
std::optional<std::pair<std::int64_t, std::int64_t>> RidFor(std::string_view afterRid);

// (file name, the JSON value) for data/pub/<label>/*.json in glob's order; REOSERV reads each file as UTF-8 and
// parses it as strict JSON (serde_json: a number past a double's range is an error). Throws JsonPubError.
std::vector<std::pair<std::string, JsonValue>> LoadJsonFolder(const std::filesystem::path& folder,
                                                              const std::string& label);

// v[key] as serde_json's Value indexes it: nothing for a missing key or a value that is not an object.
const JsonValue* JsonGet(const JsonValue& value, const std::string& key);
// v[key].as_array().unwrap(), and try_into().unwrap() for a fixed length. Throws JsonPubError. The array is part of
// `value`, whatever the other arguments are (gcc's -Wdangling-reference would take a temporary key for its owner).
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 14
#define VERITY_NO_DANGLING [[gnu::no_dangling]]
#else
#define VERITY_NO_DANGLING
#endif
VERITY_NO_DANGLING const std::vector<JsonValue>& JsonArray(const JsonValue& value, const std::string& key,
                                                           const std::string& where,
                                                           std::optional<std::size_t> length = std::nullopt);
// The text v[key] (UTF-8), or empty.
std::string JsonText(const JsonValue& value, const std::string& key);
// The bool v[key], or false.
bool JsonFlag(const JsonValue& value, const std::string& key);
// A number as REOSERV keeps it in memory; throws JsonPubError when eolib cannot write it.
std::int64_t JsonNumber(const JsonValue& value, const std::string& key, int width, const std::string& where);
// Throws JsonPubError for a text whose UTF-8 is longer than eolib's one-byte length holds.
void JsonTextLength(const std::string& utf8, const std::string& where);

// The fixed bytes of a client pub record as eolib writes them, and the fields whose value the bytes do not hold (a
// top value, written as 0): (key, value, what the original reads).
struct JsonRecordFields {
    std::string bytes;
    std::vector<std::tuple<std::string, std::int64_t, std::int64_t>> changed;
};
JsonRecordFields JsonRecord(const JsonValue& value, const std::vector<JsonPubField>& fields, const std::string& where);

} // namespace verity::tools::world
