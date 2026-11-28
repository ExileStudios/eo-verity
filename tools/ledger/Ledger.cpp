#include "Ledger.h"

#include "verity/tools/Diff.h"
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <cstddef>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace verity::ledger {

namespace fs = std::filesystem;
using tools::IsBlank;

bool Hunk::operator<(const Hunk& other) const
{
    return std::tie(file, original, ported) < std::tie(other.file, other.original, other.ported);
}

std::string Hunk::block(std::string_view adaptation) const
{
    std::string out = "@@ " + file + " " + std::string(adaptation);
    for (const std::string& line : original) {
        out += "\n-" + line;
    }
    for (const std::string& line : ported) {
        out += "\n+" + line;
    }
    return out;
}

namespace {

std::vector<std::string> SplitAt(std::string_view text, char separator)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (std::size_t at = text.find(separator); at != std::string_view::npos; at = text.find(separator, start)) {
        parts.emplace_back(text.substr(start, at - start));
        start = at + 1;
    }
    parts.emplace_back(text.substr(start));
    return parts;
}

// The words of `line`, split at runs of blanks.
std::vector<std::string> Words(std::string_view line)
{
    std::vector<std::string> words;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && IsBlank(static_cast<unsigned char>(line[i]))) {
            ++i;
        }
        const std::size_t start = i;
        while (i < line.size() && !IsBlank(static_cast<unsigned char>(line[i]))) {
            ++i;
        }
        if (i > start) {
            words.emplace_back(line.substr(start, i - start));
        }
    }
    return words;
}

// The blocks of the ledger: its text cut at each blank line (a line break, then blanks holding another).
std::vector<std::string> Blocks(std::string_view text)
{
    std::vector<std::string> blocks;
    std::size_t start = 0;
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '\n') {
            std::size_t end = i + 1;
            std::size_t lastBreak = std::string_view::npos;
            while (end < text.size() && IsBlank(static_cast<unsigned char>(text[end]))) {
                if (text[end] == '\n') {
                    lastBreak = end;
                }
                ++end;
            }
            if (lastBreak != std::string_view::npos) {
                blocks.emplace_back(text.substr(start, i - start));
                start = lastBreak + 1;
                i = start;
                continue;
            }
        }
        ++i;
    }
    blocks.emplace_back(text.substr(start));
    return blocks;
}

std::string Quoted(const std::string& s)
{
    return "'" + s + "'";
}

// The names in `dir` of the units: .cpp, .h and .dfm.
std::set<std::string> UnitNames(const fs::path& dir)
{
    std::set<std::string> names;
    for (const auto& entry : fs::directory_iterator(dir)) {
        const fs::path& p = entry.path();
        const std::string extension = p.extension().string();
        if (extension == ".cpp" || extension == ".h" || extension == ".dfm") {
            names.insert(p.filename().string());
        }
    }
    return names;
}

} // namespace

Ledger ParseLedger(std::string_view text)
{
    Ledger ledger;
    const std::string body = tools::StripBlanks(tools::UnixNewlines(text));
    if (body.empty()) {
        return ledger;
    }
    std::map<Hunk, std::size_t> at; // where each hunk is in `entries`
    for (const std::string& block : Blocks(body)) {
        std::vector<std::string> lines;
        for (std::string& line : SplitAt(block, '\n')) {
            if (line.empty() || line[0] != '#') {
                lines.push_back(std::move(line));
            }
        }
        if (lines.empty()) {
            continue;
        }
        const std::vector<std::string> head = Words(lines[0]);
        if (head.size() < 3 || head[0] != "@@") {
            throw std::runtime_error("ledger: bad block header: " + Quoted(lines[0]));
        }
        const std::string& file = head[1];
        const std::string& adaptation = head[2];
        if (head.size() == 4 && head[3] == "removed") {
            ledger.removed[file] = adaptation;
            continue;
        }
        Hunk hunk{file, {}, {}};
        for (std::size_t k = 1; k < lines.size(); ++k) {
            if (!lines[k].empty() && lines[k][0] == '-') {
                hunk.original.push_back(lines[k].substr(1));
            } else if (!lines[k].empty() && lines[k][0] == '+') {
                hunk.ported.push_back(lines[k].substr(1));
            }
        }
        if (const auto found = at.find(hunk); found != at.end()) {
            ledger.entries[found->second].second = adaptation;
        } else {
            at.emplace(hunk, ledger.entries.size());
            ledger.entries.emplace_back(std::move(hunk), adaptation);
        }
    }
    return ledger;
}

std::vector<std::string> AdaptationIds(std::string_view text)
{
    std::vector<std::string> ids;
    for (const std::string& line : SplitAt(tools::UnixNewlines(text), '\n')) {
        if (line.rfind("| A-", 0) != 0) {
            continue;
        }
        std::size_t end = 4;
        while (end < line.size() &&
               ((line[end] >= 'A' && line[end] <= 'Z') || (line[end] >= '0' && line[end] <= '9') || line[end] == '-')) {
            ++end;
        }
        if (end > 4 && line.compare(end, 2, " |") == 0) {
            ids.push_back(line.substr(2, end - 2));
        }
    }
    return ids;
}

std::vector<std::string> UnitLines(std::string_view bytes)
{
    std::string text;
    text.reserve(bytes.size());
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] == '\r' && i + 1 < bytes.size() && bytes[i + 1] == '\n') {
            continue; // the LF that follows ends the line
        }
        text += bytes[i];
    }
    return SplitAt(text, '\n');
}

std::vector<Hunk> HunksOf(const std::string& file, const std::vector<std::string>& original,
                          const std::vector<std::string>& ported)
{
    std::vector<Hunk> hunks;
    for (const tools::DiffOp& op : tools::DiffLines(original, ported)) {
        if (op.tag == tools::DiffTag::Equal) {
            continue;
        }
        hunks.push_back({file,
                         {original.begin() + static_cast<std::ptrdiff_t>(op.aBegin),
                          original.begin() + static_cast<std::ptrdiff_t>(op.aEnd)},
                         {ported.begin() + static_cast<std::ptrdiff_t>(op.bBegin),
                          ported.begin() + static_cast<std::ptrdiff_t>(op.bEnd)}});
    }
    return hunks;
}

Result Check(const fs::path& archiveSrc, const fs::path& portDir, const Ledger& ledger,
             const std::vector<std::string>& ids)
{
    Result result;
    const std::set<std::string> archiveFiles = UnitNames(archiveSrc);
    const std::set<std::string> portFiles = UnitNames(portDir);
    result.units = portFiles.size();
    for (const std::string& name : archiveFiles) {
        if (portFiles.count(name) == 0 && ledger.removed.count(name) == 0) {
            result.errors.push_back(name + ": in the archive but not ported, and no 'removed' ledger entry");
        }
    }
    for (const std::string& name : portFiles) {
        if (archiveFiles.count(name) == 0) {
            result.errors.push_back(name + ": not in the archive (new code belongs outside server/src/game)");
        }
    }
    for (const std::string& name : archiveFiles) {
        if (portFiles.count(name) == 0) {
            continue;
        }
        std::vector<Hunk> hunks =
            HunksOf(name, UnitLines(tools::ReadFile(archiveSrc / name)), UnitLines(tools::ReadFile(portDir / name)));
        result.hunks.insert(result.hunks.end(), std::make_move_iterator(hunks.begin()),
                            std::make_move_iterator(hunks.end()));
    }

    std::map<Hunk, std::string> listed;
    for (const auto& [hunk, adaptation] : ledger.entries) {
        listed.emplace(hunk, adaptation);
    }
    const std::set<Hunk> found(result.hunks.begin(), result.hunks.end());
    for (const Hunk& h : result.hunks) {
        const auto entry = listed.find(h);
        if (entry == listed.end()) {
            result.unlisted.push_back(h);
        } else {
            ++result.hunksPerId[entry->second];
        }
    }
    for (const Hunk& h : result.unlisted) {
        result.errors.push_back(h.file + ": unlisted hunk\n" + h.block("A-?"));
    }
    for (const auto& [hunk, adaptation] : ledger.entries) {
        if (found.count(hunk) == 0) {
            result.errors.push_back(hunk.file + ": ledger entry matches nothing (stale)\n" + hunk.block(adaptation));
        }
    }
    std::set<std::string> used;
    for (const auto& entry : ledger.entries) {
        used.insert(entry.second);
    }
    for (const auto& entry : ledger.removed) {
        used.insert(entry.second);
    }
    for (const std::string& adaptation : used) {
        if (std::find(ids.begin(), ids.end(), adaptation) == ids.end()) {
            result.errors.push_back("adaptation id " + adaptation + " is not defined in ADAPTATIONS.md");
        }
    }
    return result;
}

std::string Report(const Result& result)
{
    std::string out = "source ledger: " + std::to_string(result.units) + " units, " +
                      std::to_string(result.hunks.size()) + " hunks, " + std::to_string(result.errors.size()) +
                      " problems\n";
    for (const auto& [adaptation, count] : result.hunksPerId) {
        out += "  " + adaptation + ": " + std::to_string(count) + " hunk(s)\n";
    }
    for (const std::string& e : result.errors) {
        out += "ERROR " + e + "\n";
    }
    return tools::Latin1ToUtf8(out);
}

std::string Proposal(const Result& result)
{
    std::string out;
    for (std::size_t i = 0; i < result.unlisted.size(); ++i) {
        out += (i > 0 ? "\n\n" : "") + result.unlisted[i].block("A-?");
    }
    return tools::Latin1ToUtf8(out + "\n");
}

} // namespace verity::ledger
