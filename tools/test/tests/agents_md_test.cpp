// AGENTS.md, CLAUDE.md, README.md, docs/OPERATING.md and docs/MIGRATING_FROM_EOSERV.md name only what a clone has:
// every path they cite exists, every link and section they name resolves, and nothing points outside. And no file
// names how the work was once split.
//
// The documents are read as Markdown is written here: a fence opens at a line starting with ``` and closes at the next
// such line; a word character is an ASCII letter, digit or '_', or any byte of a non-ASCII character.
#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Strings = std::vector<std::string>;

const fs::path& Repo()
{
    static const fs::path repo = fs::path(reinterpret_cast<const char8_t*>(VERITY_SOURCE_ROOT));
    return repo;
}

std::string Utf8(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

fs::path PathOf(std::string_view utf8)
{
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string Text(const std::string& name)
{
    return verity::tools::ReadTextFile(Repo() / PathOf(name));
}

bool StartsWith(std::string_view text, std::string_view head)
{
    return text.substr(0, head.size()) == head;
}

bool EndsWith(std::string_view text, std::string_view tail)
{
    return text.size() >= tail.size() && text.substr(text.size() - tail.size()) == tail;
}

bool Contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

bool IsWord(char c)
{
    const auto byte = static_cast<unsigned char>(c);
    return verity::tools::IsIdentifierChar(byte) || byte >= 0x80;
}

char LowerAscii(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string Lower(std::string_view text)
{
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), LowerAscii);
    return out;
}

// `text` split at its blanks, as words.
Strings Words(std::string_view text)
{
    Strings out;
    std::size_t at = 0;
    while (at < text.size()) {
        while (at < text.size() && verity::tools::IsBlank(static_cast<unsigned char>(text[at]))) {
            ++at;
        }
        std::size_t end = at;
        while (end < text.size() && !verity::tools::IsBlank(static_cast<unsigned char>(text[end]))) {
            ++end;
        }
        if (end > at) {
            out.emplace_back(text.substr(at, end - at));
        }
        at = end;
    }
    return out;
}

// What a document's fences hold, and the rest of it (its prose) with the fences left out: a fence runs from a line
// starting with ``` to the end of the ``` that starts a later line.
struct Fenced {
    Strings fences;
    std::string prose;
};

Fenced SplitFences(const std::string& doc)
{
    Fenced out;
    std::size_t at = 0;
    while (at < doc.size()) {
        const bool lineStart = at == 0 || doc[at - 1] == '\n';
        const std::size_t open =
            lineStart && StartsWith(std::string_view(doc).substr(at), "```") ? at : doc.find("\n```", at);
        if (open == std::string::npos) {
            out.prose += doc.substr(at);
            break;
        }
        const std::size_t fenceAt = doc[open] == '\n' ? open + 1 : open;
        const std::size_t lineEnd = doc.find('\n', fenceAt);
        std::size_t close = lineEnd == std::string::npos ? std::string::npos : lineEnd + 1;
        while (close != std::string::npos && !StartsWith(std::string_view(doc).substr(close), "```")) {
            const std::size_t next = doc.find('\n', close);
            close = next == std::string::npos ? std::string::npos : next + 1;
        }
        if (close == std::string::npos) { // an unclosed fence is prose
            out.prose += doc.substr(at);
            break;
        }
        out.prose += doc.substr(at, fenceAt - at);
        out.fences.push_back(doc.substr(lineEnd + 1, close - lineEnd - 1));
        at = close + 3;
    }
    return out;
}

// Each `code span` of `prose` (one line, not empty).
Strings CodeSpans(std::string_view prose)
{
    Strings out;
    for (std::size_t at = prose.find('`'); at != std::string_view::npos; at = prose.find('`', at + 1)) {
        std::size_t end = at + 1;
        while (end < prose.size() && prose[end] != '`' && prose[end] != '\n') {
            ++end;
        }
        if (end > at + 1 && end < prose.size() && prose[end] == '`') {
            out.emplace_back(prose.substr(at + 1, end - at - 1));
            at = end;
        }
    }
    return out;
}

// Each Markdown link's target, "](target)": not empty, and with no blank in it when `noBlanks`.
Strings LinkTargets(std::string_view prose, bool noBlanks)
{
    Strings out;
    for (std::size_t at = prose.find("]("); at != std::string_view::npos; at = prose.find("](", at + 1)) {
        std::size_t end = at + 2;
        while (end < prose.size() && prose[end] != ')' &&
               !(noBlanks && verity::tools::IsBlank(static_cast<unsigned char>(prose[end])))) {
            ++end;
        }
        if (end > at + 2 && end < prose.size() && prose[end] == ')') {
            out.emplace_back(prose.substr(at + 2, end - at - 2));
            at = end;
        }
    }
    return out;
}

// `text` with every "](target)" as "]".
std::string Unlinked(std::string_view text)
{
    std::string out;
    std::size_t from = 0;
    for (std::size_t at = text.find("]("); at != std::string_view::npos; at = text.find("](", from)) {
        const std::size_t close = text.find(')', at + 2);
        if (close == std::string_view::npos) {
            break;
        }
        out += text.substr(from, at + 1 - from);
        from = close + 1;
    }
    return out + std::string(text.substr(from));
}

// A word's {a,b} choices: one word per choice of its first brace group, each expanded again.
Strings Expand(const std::string& token)
{
    std::size_t open = std::string::npos;
    std::size_t close = std::string::npos;
    for (std::size_t at = 0; at < token.size(); ++at) {
        if (token[at] == '{') {
            open = at;
        } else if (token[at] == '}' && open != std::string::npos) {
            close = at;
            break;
        }
    }
    if (close == std::string::npos) {
        return {token};
    }
    Strings out;
    const std::string choices = token.substr(open + 1, close - open - 1);
    std::size_t from = 0;
    while (true) {
        const std::size_t comma = choices.find(',', from);
        const std::string part = choices.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
        for (std::string& word : Expand(token.substr(0, open) + part + token.substr(close + 1))) {
            out.push_back(std::move(word));
        }
        if (comma == std::string::npos) {
            break;
        }
        from = comma + 1;
    }
    return out;
}

constexpr std::array<std::string_view, 12> kExtensions = {".md",   ".py",  ".mjs",    ".js",    ".cpp", ".h",
                                                          ".json", ".ini", ".ledger", ".steps", ".txt", ".sql"};

std::string StripPunctuation(const std::string& word)
{
    constexpr std::string_view kStrip = ",;:()";
    const std::size_t start = word.find_first_not_of(kStrip);
    if (start == std::string::npos) {
        return {};
    }
    return word.substr(start, word.find_last_not_of(kStrip) - start + 1);
}

std::set<std::string> CitedPaths(const std::string& doc)
{
    const Fenced split = SplitFences(doc);
    Strings spans = split.fences;
    for (Strings more : {CodeSpans(split.prose), LinkTargets(split.prose, false)}) {
        spans.insert(spans.end(), more.begin(), more.end());
    }
    std::set<std::string> paths;
    for (const std::string& span : spans) {
        for (const std::string& raw : Words(span)) {
            const std::string word = StripPunctuation(raw);
            if (word.empty() || std::string_view("-<|@$").find(word[0]) != std::string_view::npos ||
                word.find_first_of("<>|=") != std::string::npos) {
                continue;
            }
            const bool extension = std::any_of(kExtensions.begin(), kExtensions.end(),
                                               [&](std::string_view e) { return EndsWith(word, e); });
            if (Contains(word, "/") || extension) {
                for (const std::string& path : Expand(word)) {
                    paths.insert(path);
                }
            }
        }
    }
    return paths;
}

const std::set<std::string>& SkipDirs()
{
    static const std::set<std::string> dirs = {".git",   "build",          "out",        "node_modules",
                                               "assets", "assets-0.3.29k", "__pycache__"};
    return dirs;
}

bool Skipped(const fs::path& dir, bool dotDirs)
{
    const std::string name = Utf8(dir.filename());
    return SkipDirs().count(name) > 0 || (dotDirs && StartsWith(name, "."));
}

// Every file under the repository, but in the skipped folders (and, with `dotDirs`, every folder whose name starts
// with a dot), as paths from the repository's top with '/'.
Strings RepoFiles(bool dotDirs)
{
    Strings out;
    for (auto it = fs::recursive_directory_iterator(Repo()); it != fs::recursive_directory_iterator(); ++it) {
        if (it->is_directory() && Skipped(it->path(), dotDirs)) {
            it.disable_recursion_pending();
        } else if (it->is_regular_file()) {
            const std::u8string rel = it->path().lexically_relative(Repo()).generic_u8string();
            out.emplace_back(rel.begin(), rel.end());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool RepoFilesNamed(const std::string& name)
{
    static const Strings files = RepoFiles(false);
    return std::any_of(files.begin(), files.end(),
                       [&](const std::string& file) { return file == name || EndsWith(file, "/" + name); });
}

// glob's '*' and '?' within one name; a name starting with '.' only when the pattern's does.
bool NameMatches(std::string_view pattern, std::string_view name)
{
    if (!name.empty() && name[0] == '.' && (pattern.empty() || pattern[0] != '.')) {
        return false;
    }
    std::size_t p = 0;
    std::size_t n = 0;
    std::optional<std::pair<std::size_t, std::size_t>> star;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == name[n])) {
            ++p;
            ++n;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = std::make_pair(p++, n);
        } else if (star) {
            p = star->first + 1;
            n = ++star->second;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') {
        ++p;
    }
    return p == pattern.size();
}

// Whether a path with wildcards names anything, each of its names matched as glob matches it (a folder when the
// path ends with '/').
bool GlobFinds(const fs::path& folder, const Strings& parts, std::size_t at, bool folderLast)
{
    if (at == parts.size()) {
        return !folderLast || fs::is_directory(folder);
    }
    if (parts[at].find_first_of("*?") == std::string::npos) {
        const fs::path next = folder / PathOf(parts[at]);
        return (at + 1 == parts.size() ? fs::exists(next) : fs::is_directory(next)) &&
               GlobFinds(next, parts, at + 1, folderLast);
    }
    std::error_code ignored;
    for (const auto& entry : fs::directory_iterator(folder, ignored)) {
        if (NameMatches(parts[at], Utf8(entry.path().filename())) && (at + 1 == parts.size() || entry.is_directory()) &&
            GlobFinds(entry.path(), parts, at + 1, folderLast)) {
            return true;
        }
    }
    return false;
}

bool Exists(const std::string& path)
{
    // Made by a build or a run, so never in a clone; and the layout of an input the user supplies (the 0.0.28
    // archive's folders), named so they can lay it out.
    constexpr std::array<std::string_view, 5> kGenerated = {"build/", "out/", "assets/", "assets-0.3.29k/",
                                                            "node_modules/"};
    if (std::any_of(kGenerated.begin(), kGenerated.end(), [&](std::string_view g) { return StartsWith(path, g); }) ||
        path == "GameClient/src" || path == "GameServer/src") {
        return true;
    }
    if (Contains(path, "*")) {
        Strings parts;
        for (std::size_t from = 0; from <= path.size();) {
            const std::size_t slash = std::min(path.find('/', from), path.size());
            if (slash > from) {
                parts.push_back(path.substr(from, slash - from));
            }
            from = slash + 1;
        }
        return GlobFinds(Repo(), parts, 0, EndsWith(path, "/"));
    }
    const fs::path full = Repo() / PathOf(path);
    const std::string trimmed = path.substr(0, path.find_last_not_of('/') + 1);
    if (!Contains(trimmed, "/")) {
        return fs::exists(full) || RepoFilesNamed(path);
    }
    return fs::exists(full);
}

// The first match of `pattern` in `text` at or after `from` whose start is not right after a byte `before` refuses.
template <class Before>
std::optional<std::size_t> FindNotAfter(std::string_view text, std::string_view pattern, Before before,
                                        bool ignoreCase = false)
{
    const std::string haystack = ignoreCase ? Lower(text) : std::string(text);
    const std::string needle = ignoreCase ? Lower(pattern) : std::string(pattern);
    for (std::size_t at = haystack.find(needle); at != std::string::npos; at = haystack.find(needle, at + 1)) {
        if (at == 0 || !before(text[at - 1])) {
            return at;
        }
    }
    return std::nullopt;
}

bool IsAsciiLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// A drive's root, "C:/" or "C:\": its letter not after another letter when `lone`.
bool HasDrive(std::string_view line, bool lone)
{
    for (std::size_t at = 1; at + 1 < line.size(); ++at) {
        if (line[at] == ':' && (line[at + 1] == '/' || line[at + 1] == '\\') && IsAsciiLetter(line[at - 1]) &&
            !(lone && at >= 2 && IsAsciiLetter(line[at - 2]))) {
            return true;
        }
    }
    return false;
}

// "/home/", "/Users/", "/tmp/" or "/mnt/", not after a word character or '.'.
bool HasUnixHome(std::string_view line, bool ignoreCase)
{
    constexpr std::array<std::string_view, 4> kFolders = {"/home/", "/Users/", "/tmp/", "/mnt/"};
    const auto before = [](char c) { return IsWord(c) || c == '.'; };
    return std::any_of(kFolders.begin(), kFolders.end(), [&](std::string_view folder) {
        return FindNotAfter(line, folder, before, ignoreCase).has_value();
    });
}

// `word` in `line` with no word character on either side.
bool HasWholeWord(std::string_view line, std::string_view word)
{
    for (std::size_t at = line.find(word); at != std::string_view::npos; at = line.find(word, at + 1)) {
        const std::size_t end = at + word.size();
        if ((at == 0 || !IsWord(line[at - 1])) && (end == line.size() || !IsWord(line[end]))) {
            return true;
        }
    }
    return false;
}

// What a file a clone can read must never send an agent to: a machine's own folders, private places, other hosts
// (letters in any case).
bool Forbidden(std::string_view line)
{
    constexpr std::array<std::string_view, 5> kParts = {"downloads", "desktop", "scratchpad", "http://", "https://"};
    const std::string lower = Lower(line);
    return HasDrive(line, false) || HasUnixHome(line, true) ||
           std::any_of(kParts.begin(), kParts.end(), [&](std::string_view part) { return Contains(lower, part); });
}

// A machine's own folders or a private place (example URLs, such as an nginx setup's, are fine here).
bool MachinePath(std::string_view line)
{
    return HasDrive(line, true) || HasUnixHome(line, false) || HasWholeWord(line, "Downloads") ||
           HasWholeWord(line, "Desktop") || Contains(line, "scratchpad");
}

// A heading line's text ("## Text": one to six '#', spaces, the text without its trailing spaces), or none.
std::optional<std::string> Heading(std::string_view line)
{
    std::size_t hashes = 0;
    while (hashes < line.size() && line[hashes] == '#') {
        ++hashes;
    }
    if (hashes == 0 || hashes > 6 || hashes == line.size() || line[hashes] != ' ') {
        return std::nullopt;
    }
    const std::size_t start = line.find_first_not_of(' ', hashes);
    if (start == std::string_view::npos) {
        return std::nullopt;
    }
    return std::string(line.substr(start, line.find_last_not_of(' ') - start + 1));
}

// The anchor GitHub gives a heading: lower case, punctuation dropped, spaces as hyphens.
std::string GithubAnchor(std::string_view heading)
{
    std::string out;
    for (const char c : Lower(verity::tools::StripBlanks(heading))) {
        if (c == ' ') {
            out += '-';
        } else if (IsWord(c) || c == '-') {
            out += c;
        }
    }
    return out;
}

std::set<std::string> Anchors(const std::string& doc)
{
    std::set<std::string> out;
    for (const std::string& line : verity::tools::SplitLines(SplitFences(doc).prose)) {
        if (const auto heading = Heading(line)) {
            out.insert(GithubAnchor(*heading));
        }
    }
    return out;
}

// Each relative Markdown link's (path, anchor); a link within the page has an empty path.
std::vector<std::pair<std::string, std::string>> Links(const std::string& doc)
{
    std::vector<std::pair<std::string, std::string>> out;
    for (const std::string& target : LinkTargets(SplitFences(doc).prose, true)) {
        std::size_t letters = 0;
        while (letters < target.size() && target[letters] >= 'a' && target[letters] <= 'z') {
            ++letters;
        }
        if (letters > 0 && letters < target.size() && target[letters] == ':') {
            continue; // a URL
        }
        const std::size_t hash = target.find('#');
        out.emplace_back(target.substr(0, hash), hash == std::string::npos ? "" : target.substr(hash + 1));
    }
    return out;
}

std::string Without(std::string text, char drop)
{
    text.erase(std::remove(text.begin(), text.end(), drop), text.end());
    return text;
}

// A document names a section as a heading, a bold label (`**Name.**`) or a table row's first cell.
bool NamesSection(const std::string& doc, const std::string& section)
{
    for (const std::string& line : verity::tools::SplitLines(doc)) {
        const auto heading = Heading(line);
        if (heading && Without(*heading, '`') == section) {
            return true;
        }
        const std::size_t text = line.find_first_not_of("- ");
        if ((text != std::string::npos && StartsWith(std::string_view(line).substr(text), "**" + section)) ||
            StartsWith(line, "| " + section)) {
            return true;
        }
    }
    return false;
}

std::string ReplaceAll(std::string text, std::string_view from, std::string_view to)
{
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

// Each `FILE.md, "Section"` (or `FILE.md "Section"`) a text names: the file as a path of word characters and '-'
// between '/', not right after a word character, '/', '.' or '-'.
std::vector<std::pair<std::string, std::string>> SectionReferences(std::string_view body)
{
    const auto pathByte = [](char c) { return IsWord(c) || c == '-' || c == '/'; };
    std::vector<std::pair<std::string, std::string>> out;
    for (std::size_t at = body.find(".md"); at != std::string_view::npos; at = body.find(".md", at + 1)) {
        std::size_t quote = at + 3;
        if (quote < body.size() && body[quote] == ',') {
            ++quote;
        }
        if (body.substr(quote, 2) != " \"") {
            continue;
        }
        const std::size_t sectionAt = quote + 2;
        const std::size_t end = body.find_first_of("\"\n", sectionAt);
        if (end == std::string_view::npos || body[end] != '"' || end == sectionAt) {
            continue;
        }
        std::size_t start = at;
        while (start > 0 && pathByte(body[start - 1])) {
            --start;
        }
        const std::string_view path = body.substr(start, at - start);
        if (path.empty() || (start > 0 && body[start - 1] == '.') || path.front() == '/' || path.back() == '/' ||
            Contains(path, "//")) {
            continue;
        }
        out.emplace_back(std::string(path) + ".md", std::string(body.substr(sectionAt, end - sectionAt)));
        at = end;
    }
    return out;
}

bool HasSuffix(const std::string& name, std::initializer_list<std::string_view> suffixes)
{
    return std::any_of(suffixes.begin(), suffixes.end(), [&](std::string_view s) { return EndsWith(name, s); });
}

std::string FileName(const std::string& path)
{
    return path.substr(path.rfind('/') + 1);
}

const Strings& TrackedTextFiles()
{
    static const Strings files = [] {
        Strings out;
        for (const std::string& file : RepoFiles(true)) {
            if (HasSuffix(file, {".md", ".py", ".mjs", ".js", ".cpp", ".h"})) {
                out.push_back(file);
            }
        }
        return out;
    }();
    return files;
}

// How the work was once split is not part of the project: no file names a lane, a lane's branch or a coordinator.
// (Argon2id's "lanes" are its own term and stay.) Letters in any case.
bool NamesCoordination(std::string_view line)
{
    const std::string lower = Lower(line);
    if (!Contains(lower, "lane") && !Contains(lower, "coordinator")) {
        return false;
    }
    if (Contains(lower, "lane/")) {
        return true;
    }
    const auto startsWord = [&](std::size_t at) { return at == 0 || !IsWord(lower[at - 1]); };
    for (std::size_t at = lower.find("coordinator"); at != std::string::npos; at = lower.find("coordinator", at + 1)) {
        if (startsWord(at)) {
            return true;
        }
    }
    for (std::size_t at = lower.find("lane"); at != std::string::npos; at = lower.find("lane", at + 1)) {
        std::size_t end = at + 4;
        if (end < lower.size() && lower[end] == 's') {
            ++end;
        }
        // "lane 2", "lanes 3"
        if (startsWord(at) && end + 1 < lower.size() && lower[end] == ' ' &&
            verity::tools::IsDigit(static_cast<unsigned char>(lower[end + 1]))) {
            return true;
        }
        // "client lane", "server lanes", "oracle lane", a whole word
        const bool wordEnds = end == lower.size() || !IsWord(lower[end]);
        for (std::string_view owner : {"client ", "server ", "oracle "}) {
            if (at >= owner.size() && lower.compare(at - owner.size(), owner.size(), owner) == 0 &&
                startsWord(at - owner.size()) && wordEnds) {
                return true;
            }
        }
    }
    return false;
}

TEST(AgentsDoc, EveryCitedPathExists)
{
    for (const std::string name : {"AGENTS.md", "CLAUDE.md"}) {
        Strings missing;
        for (const std::string& path : CitedPaths(Text(name))) {
            if (!Exists(path)) {
                missing.push_back(path);
            }
        }
        EXPECT_EQ(missing, Strings{}) << name << " cites what this checkout does not have";
    }
}

TEST(AgentsDoc, ItCitesEnoughToBeChecked)
{
    EXPECT_GT(CitedPaths(Text("AGENTS.md")).size(), 50U);
}

TEST(AgentsDoc, NothingPointsOutsideTheRepository)
{
    for (const std::string name : {"AGENTS.md", "CLAUDE.md"}) {
        const Strings lines = verity::tools::SplitLines(Text(name));
        for (std::size_t n = 0; n < lines.size(); ++n) {
            EXPECT_FALSE(Forbidden(lines[n])) << name << ":" << n + 1 << ": " << lines[n];
        }
    }
}

TEST(AgentsDoc, ClaudeMdPointsAtAgentsMd)
{
    EXPECT_TRUE(Contains(Text("CLAUDE.md"), "@AGENTS.md"));
}

TEST(AgentsDoc, TheCheckerFindsAMissingPath)
{
    EXPECT_EQ(CitedPaths("`tools/x.py` and `docs/{a,b}.md` and `--flag` and `A=<file>`"),
              (std::set<std::string>{"tools/x.py", "docs/a.md", "docs/b.md"}));
    EXPECT_FALSE(Exists("tools/no-such-tool.py"));
    EXPECT_TRUE(Exists("build/anything"));
}

TEST(AgentsDoc, TheReadingsRules)
{
    // a fence's own words are cited, and what follows its close is prose again
    EXPECT_EQ(CitedPaths("```\ntools/a.cpp\n```\n`docs/b.md`\n"), (std::set<std::string>{"docs/b.md", "tools/a.cpp"}));
    // the first group with no brace in it, then the others
    EXPECT_EQ(Expand("a/{b,c{d,e}}.h"), (Strings{"a/b.h", "a/cd.h", "a/b.h", "a/ce.h"}));
    EXPECT_TRUE(Exists("tools/*/CMakeLists.txt"));
    EXPECT_FALSE(Exists("tools/*/no-such-file.txt"));
    EXPECT_TRUE(Forbidden("see D:\\x"));
    EXPECT_TRUE(Forbidden("HTTPS://example.org"));
    EXPECT_TRUE(Forbidden("in /TMP/x"));
    EXPECT_FALSE(Forbidden("a.b/tmp/x and src/home/x"));
}

constexpr std::array<const char*, 3> kPublicDocs = {"README.md", "docs/OPERATING.md", "docs/MIGRATING_FROM_EOSERV.md"};

TEST(PublicDocs, EveryLinkAndAnchorResolves)
{
    for (const char* doc : kPublicDocs) {
        const std::string name = doc;
        const fs::path base = (Repo() / PathOf(name)).parent_path();
        for (const auto& [path, anchor] : Links(Text(name))) {
            if (name == "README.md" && path == "../../releases") {
                continue; // GitHub's own page of this repository, linked from the front page as GitHub resolves it
            }
            const fs::path target = path.empty() ? Repo() / PathOf(name) : (base / PathOf(path)).lexically_normal();
            ASSERT_TRUE(fs::exists(target)) << name << ": link to " << path << " goes nowhere";
            if (!anchor.empty()) {
                EXPECT_EQ(Anchors(verity::tools::ReadTextFile(target)).count(anchor), 1U)
                    << name << ": " << path << "#" << anchor << " has no such heading";
            }
        }
    }
}

TEST(PublicDocs, EveryRepositoryPathExists)
{
    constexpr std::array<std::string_view, 9> kTopFolders = {"client/", "server/", "platform/", "compat/", "presets/",
                                                             "tests/",  "tools/",  "docs/",     "cmake/"};
    for (const char* doc : kPublicDocs) {
        const std::string name = doc;
        // Links resolve from the page's own folder (EveryLinkAndAnchorResolves); the rest from the root.
        Strings missing;
        for (const std::string& path : CitedPaths(Unlinked(Text(name)))) {
            const bool inRepo = std::any_of(kTopFolders.begin(), kTopFolders.end(),
                                            [&](std::string_view top) { return StartsWith(path, top); });
            if (inRepo && !Exists(path)) {
                missing.push_back(path);
            }
        }
        EXPECT_EQ(missing, Strings{}) << name << " cites what this checkout lacks";
    }
}

TEST(PublicDocs, NoMachinePaths)
{
    for (const char* doc : kPublicDocs) {
        const std::string name = doc;
        const Strings lines = verity::tools::SplitLines(Text(name));
        for (std::size_t n = 0; n < lines.size(); ++n) {
            EXPECT_FALSE(MachinePath(lines[n])) << name << ":" << n + 1 << ": " << lines[n];
        }
    }
}

TEST(PublicDocs, EveryNamedSectionExists)
{
    // `docs/OPERATING.md, "Run"` in any file: that file exists and has that heading or label.
    Strings wrong;
    for (const std::string& name : TrackedTextFiles()) {
        const std::string body = ReplaceAll(ReplaceAll(Text(name), "\n// ", " "), "\n#", " ");
        for (const auto& [cited, section] : SectionReferences(body)) {
            std::optional<fs::path> found;
            for (const fs::path& candidate :
                 {Repo() / PathOf(cited), (Repo() / PathOf(name)).parent_path() / PathOf(cited)}) {
                if (fs::is_regular_file(candidate)) {
                    found = candidate;
                    break;
                }
            }
            if (!found) {
                if (Contains(cited, "/")) {
                    std::string problem = name;
                    problem.append(": ").append(cited).append(" does not exist");
                    wrong.push_back(problem);
                }
                continue;
            }
            if (!NamesSection(verity::tools::ReadTextFile(*found), section)) {
                std::string problem = name;
                problem.append(": ").append(cited).append(" has no \"").append(section).append("\"");
                wrong.push_back(problem);
            }
        }
    }
    EXPECT_EQ(wrong, Strings{});
}

TEST(PublicDocs, ASectionIsAHeadingALabelOrARow)
{
    const std::string doc =
        "# Top\n## `[game] clients`\n**Behind a proxy.** text\n| The operator build | x |\nRun it.\n";
    for (const std::string section : {"Top", "[game] clients", "Behind a proxy", "The operator build"}) {
        EXPECT_TRUE(NamesSection(doc, section)) << section;
    }
    EXPECT_FALSE(NamesSection(doc, "Run"));
}

TEST(PublicDocs, TheAnchorRule)
{
    EXPECT_EQ(GithubAnchor("`[game] clients`"), "game-clients");
    EXPECT_EQ(GithubAnchor("0.3.29K: the steps"), "0329k-the-steps");
    EXPECT_EQ(Links("[a](docs/X.md#run) [b](#top) [c](https://example.org)"),
              (std::vector<std::pair<std::string, std::string>>{{"docs/X.md", "run"}, {"", "top"}}));
}

TEST(PublicDocs, TheReferenceRule)
{
    EXPECT_EQ(SectionReferences("see docs/OPERATING.md, \"Run\" and a.b.md \"X\" and /c.md \"Y\" and d.md \"\""),
              (std::vector<std::pair<std::string, std::string>>{{"docs/OPERATING.md", "Run"}}));
}

TEST(NoCoordinationNames, NoFileNamesHowTheWorkWasSplit)
{
    constexpr std::array<std::string_view, 22> kSuffixes = {
        ".md",  ".py",    ".mjs", ".js",  ".cpp", ".h",    ".json", ".ini", ".ledger", ".steps", ".txt",
        ".sql", ".cmake", ".hpp", ".tsx", ".ts",  ".html", ".css",  ".yml", ".yaml",   ".sh",    ".toml"};
    const std::set<std::string> names = {"CMakeLists.txt", "Dockerfile", "VERSION", "LICENSE"};
    Strings found;
    for (const std::string& file : RepoFiles(true)) {
        const std::string name = FileName(file);
        const bool text = names.count(name) > 0 ||
                          std::any_of(kSuffixes.begin(), kSuffixes.end(), [&](auto s) { return EndsWith(name, s); });
        if (!text || name == "agents_md_test.cpp") {
            continue;
        }
        const Strings lines = verity::tools::SplitLines(verity::tools::ReadFile(Repo() / PathOf(file)));
        for (std::size_t n = 0; n < lines.size(); ++n) {
            if (NamesCoordination(lines[n])) {
                found.push_back(file + ":" + std::to_string(n + 1) + ": " +
                                verity::tools::StripBlanks(lines[n]).substr(0, 100));
            }
        }
    }
    EXPECT_EQ(found, Strings{});
}

TEST(NoCoordinationNames, ThePatternSparesArgon2Lanes)
{
    EXPECT_FALSE(NamesCoordination("libsodium's Argon2id uses one lane; lanes (must be 1)"));
    for (const std::string text : {"lane/client", "the server lane's", "lane 2's file", "the coordinator's decision",
                                   "The Client Lanes", "a COORDINATOR"}) {
        EXPECT_TRUE(NamesCoordination(text)) << text;
    }
    EXPECT_FALSE(NamesCoordination("the server lanes2"));
    EXPECT_FALSE(NamesCoordination("subcoordinator"));
}

} // namespace
