// The differences between two sequences of lines, by the Ratcliff/Obershelp algorithm ("gestalt pattern matching"):
// the longest common run of lines, then the same on each side of it, recursively, with no line treated as junk. The
// choice is fixed so a ledger of hunks (docs/server/adaptations.ledger) always reads the same: of the longest runs,
// the one that starts first in `a`, then first in `b`, wins.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace verity::tools {

enum class DiffTag { Equal, Replace, Delete, Insert };

// a[aBegin, aEnd) becomes b[bBegin, bEnd).
struct DiffOp {
    DiffTag tag;
    std::size_t aBegin;
    std::size_t aEnd;
    std::size_t bBegin;
    std::size_t bEnd;
};

// The operations that turn `a` into `b`, in order, covering both whole: equal runs and the changes between them.
std::vector<DiffOp> DiffLines(const std::vector<std::string>& a, const std::vector<std::string>& b);

} // namespace verity::tools
