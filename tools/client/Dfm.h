// verity-clientdev dfm2cpp: a C++Builder 5 .dfm (text, or the binary form the IDE can also save) as the C++ that
// builds the same form at run time.
//
// The VCL streamed a form's .dfm resource when the form was created: it made each component (owned by the form), set
// its published properties, resolved references between components, and connected the event handlers to the form's
// methods. The generated code does that in order, as `CreateFormOf(application, &reference)` (declared by the project
// file's USEFORM), so the original .dfm stays the one source of the form's design.
//
// Every property in the .dfm must be known here. One that is not stops the build with its name, so nothing in the
// design is dropped without a decision (docs/client/ADAPTATIONS.md lists the design-time-only properties that are
// deliberately not emitted).
#pragma once

#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace verity::clientdev::dfm {

class DfmError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// One object of a text .dfm: its name, its class, its properties as written, its children. The text is Latin-1.
struct Object {
    std::string name;
    std::string className;
    std::vector<std::pair<std::string, std::string>> properties;
    std::vector<Object> children;
};

// The binary .dfm's value types (Classes.TValueType).
enum ValueType : unsigned char {
    kNull,
    kList,
    kInt8,
    kInt16,
    kInt32,
    kExtended,
    kString,
    kIdent,
    kFalse,
    kTrue,
    kBinary,
    kSet,
    kLString,
    kNil,
    kCollection,
    kSingle,
    kCurrency,
    kDate,
    kWString,
    kInt64,
    kUtf8String,
};

// The text .dfm's one top-level object; throws DfmError when it cannot be read.
Object Parse(std::string_view text);

// The code that creates the form, including `header` (UTF-8). Throws DfmError for anything it does not know.
std::string Generate(const Object& root, std::string_view header);

// A string as the text .dfm writes it: printable runs quoted (a quote doubled), other characters as #N.
std::string TextString(std::string_view value);

// True when `bytes` is a binary .dfm: TPF0, alone or behind its 16-bit resource header.
bool IsBinary(std::string_view bytes);

// The text .dfm of a binary one, as the IDE's "View as Text" shows it; only the value types a C++Builder 5 form uses.
std::string BinaryToText(std::string_view bytes);

// The command: dfm2cpp <form.dfm> <form header> <output.cpp>. 0 written, 1 the .dfm refused, 2 a usage error.
int Command(const std::vector<std::string>& args);

} // namespace verity::clientdev::dfm
