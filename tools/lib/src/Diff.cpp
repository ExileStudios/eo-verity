#include "verity/tools/Diff.h"

#include <algorithm>
#include <string_view>
#include <tuple>
#include <unordered_map>

namespace verity::tools {

namespace {

struct Match {
    std::size_t a;
    std::size_t b;
    std::size_t size;
};

class Matcher {
public:
    Matcher(const std::vector<std::string>& a, const std::vector<std::string>& b)
        : a_(a), b_(b), length_{std::vector<std::size_t>(b.size()), std::vector<std::size_t>(b.size())},
          row_{std::vector<std::size_t>(b.size()), std::vector<std::size_t>(b.size())}
    {
        for (std::size_t j = 0; j < b.size(); ++j) {
            where_[b[j]].push_back(j);
        }
    }

    // The longest run a[i, i+size) == b[j, j+size) inside a[aLow, aHigh) and b[bLow, bHigh); of the longest, the one
    // that ends first in `a`, then first in `b`. Size 0 when the ranges share no line.
    Match longest(std::size_t aLow, std::size_t aHigh, std::size_t bLow, std::size_t bHigh)
    {
        Match best{aLow, bLow, 0};
        // length of the run ending at a[i], b[j], for the previous i (`before`) and this one (`now`); a slot counts
        // only when its row stamp is that row's
        int before = 0;
        int now = 1;
        ++rowCount_; // no run carries over from the last call's rows
        for (std::size_t i = aLow; i < aHigh; ++i) {
            ++rowCount_;
            const auto found = where_.find(a_[i]);
            if (found == where_.end()) {
                continue;
            }
            for (const std::size_t j : found->second) {
                if (j < bLow) {
                    continue;
                }
                if (j >= bHigh) {
                    break;
                }
                const bool extends = j > 0 && row_[before][j - 1] == rowCount_ - 1;
                const std::size_t k = (extends ? length_[before][j - 1] : 0) + 1;
                length_[now][j] = k;
                row_[now][j] = rowCount_;
                if (k > best.size) {
                    best = {i + 1 - k, j + 1 - k, k};
                }
            }
            std::swap(before, now);
        }
        // a run of equal lines next to the best one belongs to it (none can, as no line is junk; kept for the
        // algorithm's shape)
        while (best.a > aLow && best.b > bLow && a_[best.a - 1] == b_[best.b - 1]) {
            --best.a;
            --best.b;
            ++best.size;
        }
        while (best.a + best.size < aHigh && best.b + best.size < bHigh &&
               a_[best.a + best.size] == b_[best.b + best.size]) {
            ++best.size;
        }
        return best;
    }

    // Every matching run, in order, adjacent runs joined, ending with the empty run at (|a|, |b|).
    std::vector<Match> matchingRuns()
    {
        std::vector<Match> runs;
        std::vector<std::tuple<std::size_t, std::size_t, std::size_t, std::size_t>> pending{
            {0, a_.size(), 0, b_.size()}};
        while (!pending.empty()) {
            const auto [aLow, aHigh, bLow, bHigh] = pending.back();
            pending.pop_back();
            const Match m = longest(aLow, aHigh, bLow, bHigh);
            if (m.size == 0) {
                continue;
            }
            runs.push_back(m);
            if (aLow < m.a && bLow < m.b) {
                pending.emplace_back(aLow, m.a, bLow, m.b);
            }
            if (m.a + m.size < aHigh && m.b + m.size < bHigh) {
                pending.emplace_back(m.a + m.size, aHigh, m.b + m.size, bHigh);
            }
        }
        std::sort(runs.begin(), runs.end(), [](const Match& x, const Match& y) {
            return std::tie(x.a, x.b, x.size) < std::tie(y.a, y.b, y.size);
        });
        std::vector<Match> joined;
        Match current{0, 0, 0};
        for (const Match& m : runs) {
            if (current.a + current.size == m.a && current.b + current.size == m.b) {
                current.size += m.size;
            } else {
                if (current.size > 0) {
                    joined.push_back(current);
                }
                current = m;
            }
        }
        if (current.size > 0) {
            joined.push_back(current);
        }
        joined.push_back({a_.size(), b_.size(), 0});
        return joined;
    }

private:
    const std::vector<std::string>& a_;
    const std::vector<std::string>& b_;
    std::unordered_map<std::string_view, std::vector<std::size_t>> where_; // each line of b: where it is, ascending
    std::vector<std::size_t> length_[2];
    std::vector<std::size_t> row_[2];
    std::size_t rowCount_ = 1; // never 0, so a slot never written reads as no run
};

} // namespace

std::vector<DiffOp> DiffLines(const std::vector<std::string>& a, const std::vector<std::string>& b)
{
    Matcher matcher(a, b);
    std::vector<DiffOp> ops;
    std::size_t i = 0;
    std::size_t j = 0;
    for (const Match& m : matcher.matchingRuns()) {
        if (i < m.a && j < m.b) {
            ops.push_back({DiffTag::Replace, i, m.a, j, m.b});
        } else if (i < m.a) {
            ops.push_back({DiffTag::Delete, i, m.a, j, m.b});
        } else if (j < m.b) {
            ops.push_back({DiffTag::Insert, i, m.a, j, m.b});
        }
        i = m.a + m.size;
        j = m.b + m.size;
        if (m.size > 0) {
            ops.push_back({DiffTag::Equal, m.a, i, m.b, j});
        }
    }
    return ops;
}

} // namespace verity::tools
