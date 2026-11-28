// The JSON the host tools read and write (docs/server/EOSERV_IMPORT.md, 8.5 and 14.1): string escaping for the
// reports verity-dbtool writes, a reader for world-map.json, --accept-loss-file and REOSERV's JSON pubs, and a writer
// with one fixed layout (JsonWriting), byte for byte the same on every platform, for the files the tools write.
#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace verity::tools {

// A JSON string literal for `text` (its bytes as they are, quotes, backslashes and control characters escaped).
// The text as a JSON string. A report is UTF-8 (docs/server/EOSERV_IMPORT.md 8.5): text that is not is read as
// Windows-1252 (AsUtf8), so the document is always valid; the tools give it UTF-8.
std::string JsonString(const std::string& text);

struct JsonValue {
    enum class Kind { Null, Bool, Number, String, Array, Object };
    Kind kind = Kind::Null;
    bool boolean = false;
    // A number: `number` holds it when it is whole and fits 64 bits; `integral` says it was written with no fraction
    // or exponent (an integer, not a real); `real` is its value as a double; `numberText` its digits as written
    // (any size), which the writer gives back as they are.
    std::int64_t number = 0;
    bool integral = true;
    double real = 0;
    std::string numberText;
    std::string text;
    std::vector<JsonValue> items;
    std::vector<std::pair<std::string, JsonValue>> members; // in the order they were read or added

    // Declared, and defaulted in Json.cpp: an implicit one makes a `{}` value ask whether std::pair<std::string,
    // JsonValue> is default-constructible while that pair is still being defined, which clang 18 with libstdc++ 13
    // (the Linux build image) refuses.
    JsonValue();

    static JsonValue Null() { return {}; }
    static JsonValue Bool(bool b);
    static JsonValue Integer(std::int64_t n);
    // A whole number of any size, as its decimal digits (an optional '-' first).
    static JsonValue BigInteger(const std::string& digits);
    static JsonValue Real(double d);
    static JsonValue String(std::string s);
    static JsonValue Array();
    static JsonValue Object();

    // The member `key` of an object, or nullptr (also when this is no object).
    const JsonValue* find(const std::string& key) const;
    // Adds `key` to an object, after its other members (a key that is there already keeps its place, as in an
    // insertion-ordered map, and takes the new value); returns the value added.
    JsonValue& set(const std::string& key, JsonValue value);
    // Adds `value` to the end of an array; returns it.
    JsonValue& push(JsonValue value);
    // A whole number from 0 to 2^64 - 1 as it was written, or nullopt (another number, or not a number): serde_json's
    // as_u64.
    std::optional<std::uint64_t> asU64() const;
};

class JsonError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// What ParseJson takes. The default is the strict reading of the tools' own files: whole numbers in 64 bits only, and
// a member named twice an error. The lenient reading takes any number (a real, or a whole number of any size) and
// keeps the last value of a member named twice.
struct JsonReading {
    bool wholeNumbersOnly = true;
    bool repeatedMembers = false;

    static JsonReading Lenient() { return {false, true}; }
};

// Parses one JSON document of UTF-8 text. NaN, Infinity and a lone surrogate (\ud800 without its pair) are never
// read. Throws JsonError with the byte offset of the problem.
JsonValue ParseJson(const std::string& text, const JsonReading& reading = {});

// How WriteJson lays a document out.
struct JsonWriting {
    std::optional<int> indent;       // indent=N: each item on its own line, N spaces a level; none: one line
    std::optional<std::string> item; // between items; default "," with an indent, ", " without
    std::string key = ": ";          // between a key and its value
    bool ensureAscii = true;         // every character past ASCII as \uXXXX (two for one past U+FFFF)
    bool sortKeys = false;           // members by key (their UTF-8 bytes, which is code point order)
};

// `value` as text, without a final newline. A number written as text keeps that text; a double is written in its
// shortest round-trip form (NaN, Infinity and -Infinity as those words). Text is UTF-8: bytes that are not are read
// as Windows-1252 first (AsUtf8).
std::string WriteJson(const JsonValue& value, const JsonWriting& writing = {});

} // namespace verity::tools
