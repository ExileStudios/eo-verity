// A strict reader for the part of RON (Rusty Object Notation, https://github.com/ron-rs/ron) that REOSERV's
// config/Arenas.ron is written in ([R] config/Arenas.ron, read through config-rs's RON format: config 0.15,
// src/file/format/ron.rs). As the import reads REOSERV's TOML, a file it cannot read whole is refused, never half
// read: RonError names the line and column and what is wrong, and the import reports it as source_unreadable.
//
// What it reads:
//   a struct      `( name: value, ... )` or `Name( name: value, ... )`: named fields, a trailing comma allowed, no
//                 field twice. The struct's own name is not kept (config-rs keeps none)
//   a list        `[ value, ... ]`, a trailing comma allowed
//   an integer    an optional sign and decimal digits, within 64 bits
//   a float       decimal digits with a fraction or an exponent (`1.5`, `2e3`)
//   a string      `"..."` with the escapes \" \\ \/ \n \r \t \0
//   a bool        `true`, `false`
//   comments      `// ...` to the end of the line, and `/* ... */`, which may nest
// What it refuses (RON has them; Arenas.ron does not use them): tuples, maps, unit `()`, Option (`Some`, `None`),
// chars, raw and byte strings, hexadecimal, octal and binary numbers, digit separators, `inf` and `NaN`, unicode
// escapes, the `#![enable(...)]` extensions, and anything after the value but spaces and comments.
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace verity::tools::world {

class RonError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct RonValue {
    enum class Kind { Integer, Float, String, Bool, List, Struct };
    Kind kind = Kind::Struct;
    std::int64_t integer = 0;
    double number = 0;
    bool boolean = false;
    std::string text;                                     // a String's value (UTF-8)
    std::vector<RonValue> items;                          // a List's
    std::vector<std::pair<std::string, RonValue>> fields; // a Struct's, in file order
    int line = 0;                                         // where the value starts, from 1
    int column = 0;

    // Defined in Ron.cpp: an implicit one has clang with libstdc++ 13 instantiate `fields` while its pair is
    // incomplete.
    RonValue();
    // A Struct's field, or nullptr.
    const RonValue* Field(const std::string& name) const;
    // "line L, column C".
    std::string Where() const;
};

// The one value of `text` (UTF-8). Throws RonError: "line L, column C: what".
RonValue ParseRon(std::string_view text);

// The kind's name for a message: "an integer", "a struct", ...
const char* RonKindName(RonValue::Kind kind);

} // namespace verity::tools::world
