#include "verity/tools/Diff.h"

#include <gtest/gtest.h>

#include <string>
#include <tuple>
#include <vector>

namespace {

using verity::tools::DiffLines;
using verity::tools::DiffTag;
using Lines = std::vector<std::string>;
using Op = std::tuple<char, std::size_t, std::size_t, std::size_t, std::size_t>;

// The operations as (tag, a begin, a end, b begin, b end): '=' equal, 'r' replace, 'd' delete, 'i' insert.
std::vector<Op> Ops(const Lines& a, const Lines& b)
{
    std::vector<Op> ops;
    for (const auto& op : DiffLines(a, b)) {
        const char tag = op.tag == DiffTag::Equal     ? '='
                         : op.tag == DiffTag::Replace ? 'r'
                         : op.tag == DiffTag::Delete  ? 'd'
                                                      : 'i';
        ops.emplace_back(tag, op.aBegin, op.aEnd, op.bBegin, op.bEnd);
    }
    return ops;
}

// Each expectation is the Ratcliff/Obershelp operations for the same lines (no junk), the hunks the ledger was
// written with.
TEST(Diff, TheOperationsCoverBothSides)
{
    EXPECT_EQ(Ops({}, {}), std::vector<Op>{});
    EXPECT_EQ(Ops({}, {"a", "b"}), (std::vector<Op>{{'i', 0, 0, 0, 2}}));
    EXPECT_EQ(Ops({"a", "b"}, {}), (std::vector<Op>{{'d', 0, 2, 0, 0}}));
    EXPECT_EQ(Ops({"a", "b", "c"}, {"a", "b", "c"}), (std::vector<Op>{{'=', 0, 3, 0, 3}}));
    EXPECT_EQ(Ops({"a", "x", "c"}, {"a", "y", "c"}),
              (std::vector<Op>{{'=', 0, 1, 0, 1}, {'r', 1, 2, 1, 2}, {'=', 2, 3, 2, 3}}));
}

TEST(Diff, OfTheLongestRunsTheFirstWins)
{
    EXPECT_EQ(Ops({"a", "b", "a", "b"}, {"b", "a"}),
              (std::vector<Op>{{'d', 0, 1, 0, 0}, {'=', 1, 3, 0, 2}, {'d', 3, 4, 2, 2}}));
    EXPECT_EQ(Ops({"}", "", "}", "x", "}", ""}, {"", "}", "y", "}", "", "}"}),
              (std::vector<Op>{{'i', 0, 0, 0, 3}, {'=', 0, 3, 3, 6}, {'d', 3, 6, 6, 6}}));
    EXPECT_EQ(Ops({"1", "2", "3", "4", "5"}, {"4", "5", "1", "2", "3"}),
              (std::vector<Op>{{'i', 0, 0, 0, 2}, {'=', 0, 3, 2, 5}, {'d', 3, 5, 5, 5}}));
}

} // namespace
