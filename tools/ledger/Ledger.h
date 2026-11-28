// The source ledger: the ported game units (server/src/game) may differ from the archive's GameServer/src only by
// the hunks docs/server/adaptations.ledger lists, each under an adaptation id that docs/server/ADAPTATIONS.md
// defines.
//
// Each unit (.cpp, .h, .dfm) is compared with its original line by line, CRLF read as LF and nothing else changed; the
// differences are split into hunks (verity/tools/Diff.h), and each hunk must be in the ledger, exactly. An unlisted
// hunk, a ledger entry that no longer matches (stale), an unknown id, and a file added or dropped without a ledger
// entry are each a problem.
//
// Ledger format, blocks separated by blank lines; a line starting '#' is a comment:
//     @@ <file> <ADAPTATION-ID>
//     -<original line>            (zero or more)
//     +<ported line>              (zero or more)
//     @@ <file> <ADAPTATION-ID> removed        (a whole archive file not ported)
//
// Every text is the files' bytes (the units are Latin-1); the report turns them into UTF-8.
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace verity::ledger {

// The lines of one difference in `file`: the original's, then the port's.
struct Hunk {
    std::string file;
    std::vector<std::string> original;
    std::vector<std::string> ported;

    bool operator<(const Hunk& other) const;
    bool operator==(const Hunk& other) const = default;

    // The hunk as a ledger block under `adaptation`.
    std::string block(std::string_view adaptation) const;
};

struct Ledger {
    std::vector<std::pair<Hunk, std::string>> entries; // in the ledger's order; a hunk listed twice takes the last id
    std::map<std::string, std::string> removed;        // file -> adaptation id
};

// The ledger's text; throws std::runtime_error for a block whose first line is not "@@ <file> <id> ...".
Ledger ParseLedger(std::string_view text);

// The adaptation ids ADAPTATIONS.md defines: its table rows "| A-... |".
std::vector<std::string> AdaptationIds(std::string_view text);

// The lines of a unit: CRLF as LF, split at LF (a last LF leaves an empty last line).
std::vector<std::string> UnitLines(std::string_view bytes);

// The hunks between two versions of `file`.
std::vector<Hunk> HunksOf(const std::string& file, const std::vector<std::string>& original,
                          const std::vector<std::string>& ported);

struct Result {
    std::size_t units = 0;           // the port's units
    std::vector<Hunk> hunks;         // every hunk found, by file name, then in order
    std::vector<Hunk> unlisted;      // of those, the ones the ledger does not list
    std::vector<std::string> errors; // each problem, as its report text
    std::map<std::string, std::size_t> hunksPerId;
};

// The archive's src/ against `portDir`, by `ledger` and the defined `ids`.
Result Check(const std::filesystem::path& archiveSrc, const std::filesystem::path& portDir, const Ledger& ledger,
             const std::vector<std::string>& ids);

// The report: "source ledger: N units, M hunks, K problems", the hunks per id, then "ERROR ..." for each problem.
std::string Report(const Result& result);

// The unlisted hunks as ledger blocks under "A-?", for pasting into the ledger.
std::string Proposal(const Result& result);

} // namespace verity::ledger
