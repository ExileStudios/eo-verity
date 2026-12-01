// The issues the import tools report (docs/server/EOSERV_IMPORT.md 8.5 and 13): one table of stable codes and their
// severities for verity-dbtool and verity-worldtool, and the losses an operator accepts, by --accept-loss or by an
// --accept-loss-file (docs/server/accept-loss.schema.json).
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace verity::tools {

enum class Severity { Error, Loss, Warning, Info };

// The severity of a code of 8.5 and 13; throws std::logic_error for a code the document does not list, so a new
// code goes through the design first.
Severity SeverityOf(const std::string& code);
const char* SeverityName(Severity severity);

struct Issue {
    Issue() = default;
    Issue(std::string code_, std::string table_, std::string key_, std::string field_, std::string detail_,
          std::vector<std::pair<long long, long long>> lost_ = {})
        : code(std::move(code_)), table(std::move(table_)), key(std::move(key_)), field(std::move(field_)),
          detail(std::move(detail_)), lost(std::move(lost_))
    {
    }

    std::string code;
    std::string file;   // the world tool's: the source file, or ""; the database import names none
    std::string table;  // "accounts", "characters", "guilds", "bans", or "" for the whole source
    std::string key;    // "name=alice", "tag=abc", ...
    std::string field;  // the source field, or ""
    std::string detail; // plain words for the operator
    std::vector<std::pair<long long, long long>> lost; // list entries not carried: (id, amount or level)
    // A loss the run accepts (--accept-loss, or an entry of --accept-loss-file), and with a file the index of the
    // first entry of its list that covers it (8.5: accepted, accepted_entry).
    bool accepted = false;
    std::optional<std::size_t> acceptedEntry;
};

// The issues of `severity` among `issues`.
std::size_t CountOf(const std::vector<Issue>& issues, Severity severity);

// One entry of an --accept-loss-file: a code and, optionally, the file, table, key and field of one instance.
struct AcceptedLoss {
    std::string code;
    std::optional<std::string> file;
    std::optional<std::string> table;
    std::optional<std::string> key;
    std::optional<std::string> field;

    // The code is the issue's, and every member the entry names is the issue's too (an issue with no file has the
    // file "").
    bool covers(const Issue& issue) const;
};

// Reads and checks an --accept-loss-file for `tool` ("verity-dbtool import-eoserv", "verity-worldtool import");
// throws std::invalid_argument naming what is wrong (a usage error, exit 2).
std::vector<AcceptedLoss> ReadAcceptedLosses(const std::string& text, const std::string& tool);

// Marks the losses of `issues` that are accepted: with `list` (an --accept-loss-file), each loss its first covering
// entry accepts, with that entry's index; without one (--accept-loss), every loss. Returns the losses `list` leaves
// out (none without a list).
std::vector<Issue> AcceptLosses(std::vector<Issue>& issues, const std::vector<AcceptedLoss>* list);

} // namespace verity::tools
