// EOSERV's quest language (.eqf), read as its eoplus lexer and parser read it ([E] src/eoplus/lex.cpp, parse.cpp;
// etheos's and REOSERV's quests are the same language).
//
//   main { questname "..." version N[.M] hidden hidden_end disabled }
//   state Name { desc "..."  action F(args)  rule C(args) F(args)  goal C(args) F(args)
//                if C(args) F(args)  elseif/elif C(args) F(args)  else F(args) }
//
// Identifiers are lower-cased (keywords, function and state names alike); a string ends at its line's end, a
// backslash taking the next character as it is (a line end too); numbers are decimal digits only, saturating at
// INT_MAX; arguments are strings and numbers; `goto Name` is setstate("name"); comments are // to the end of the line;
// a stray ; is skipped. Line ends mean nothing else. Text is the file's bytes (latin-1, one character a byte).
#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace verity::tools::world {

// A file EOSERV's parser would refuse (the quest does not load there either). The message is latin-1.
class EqfError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// An argument: a string (latin-1) or a number.
using EqfArg = std::variant<std::string, std::int64_t>;

struct EqfCall {
    std::string name; // lower case
    std::vector<EqfArg> args;
};

struct EqfEntry {
    std::string kind;              // action, rule, goal, if, elseif, else
    EqfCall first;                 // the action (action, else) or the condition
    std::optional<EqfCall> second; // the action of a rule, goal, if or elseif
};

struct EqfState {
    std::string name; // lower case
    std::optional<std::string> desc;
    std::vector<EqfEntry> entries;
};

struct EqfQuest {
    std::string name;
    std::optional<std::pair<std::int64_t, std::int64_t>> version; // major, minor
    bool hidden = false;
    bool hiddenEnd = false;
    bool disabled = false;
    std::vector<EqfState> states;

    const EqfState* State(const std::string& wanted) const;
};

// Parses a quest; throws EqfError.
EqfQuest ParseEqf(const std::string& text);

// `text` (latin-1) in double quotes for a message, a quote or backslash in it escaped with a backslash and every
// control character as \xNN.
std::string Quoted(const std::string& text);

} // namespace verity::tools::world
