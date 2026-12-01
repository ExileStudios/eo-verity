#include "Inventory.h"

#include "verity/tools/Text.h"
#include "verity/tools/TextLines.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace verity::inventory {

namespace fs = std::filesystem;
using tools::IsBlank;
using tools::IsIdentifierChar;
using tools::StripBlanks;

namespace {

// ---- text ----

bool At(std::string_view text, std::size_t pos, std::string_view literal)
{
    return text.substr(pos, literal.size()) == literal;
}

bool StartsWith(std::string_view text, std::string_view prefix)
{
    return At(text, 0, prefix);
}

bool IsWordAt(std::string_view text, std::size_t pos)
{
    return pos < text.size() && IsIdentifierChar(static_cast<unsigned char>(text[pos]));
}

std::size_t WordEnd(std::string_view text, std::size_t pos)
{
    while (IsWordAt(text, pos)) {
        ++pos;
    }
    return pos;
}

// A lower-case ASCII letter, a digit or '_': the column names' characters.
bool IsColumnChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

std::size_t ColumnCharsEnd(std::string_view text, std::size_t pos)
{
    while (pos < text.size() && IsColumnChar(text[pos])) {
        ++pos;
    }
    return pos;
}

bool AtIgnoringCase(std::string_view text, std::size_t pos, std::string_view literal)
{
    if (pos + literal.size() > text.size()) {
        return false;
    }
    for (std::size_t i = 0; i < literal.size(); ++i) {
        auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(text[pos + i]) != lower(literal[i])) {
            return false;
        }
    }
    return true;
}

std::string LowerAscii(std::string s)
{
    return tools::Lower(std::move(s));
}

std::string Join(const std::vector<std::string>& parts, std::string_view separator)
{
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += separator;
        }
        out += parts[i];
    }
    return out;
}

std::vector<std::string> Split(std::string_view text, std::string_view separator)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (std::size_t at = text.find(separator); at != std::string_view::npos; at = text.find(separator, start)) {
        parts.emplace_back(text.substr(start, at - start));
        start = at + separator.size();
    }
    parts.emplace_back(text.substr(start));
    return parts;
}

std::string ReplaceAll(std::string text, std::string_view from, std::string_view to)
{
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

std::string LstripDots(std::string_view text)
{
    const std::size_t first = text.find_first_not_of('.');
    return first == std::string_view::npos ? std::string() : std::string(text.substr(first));
}

// `text` from character `from` on (empty when it is shorter).
std::string_view From(std::string_view text, std::size_t from)
{
    return from < text.size() ? text.substr(from) : std::string_view();
}

// Every match of `at` in `text`, left to right and never overlapping: `at(text, pos)` gives the end of a match
// starting at `pos`, and a match is looked for again after its end, or at the next character when there is none.
void Scan(std::string_view text, const std::function<std::optional<std::size_t>(std::size_t)>& at)
{
    std::size_t pos = 0;
    while (pos <= text.size()) {
        if (const auto end = at(pos)) {
            pos = *end > pos ? *end : pos + 1;
        } else {
            ++pos;
        }
    }
}

// The names `prefix` + word characters in `text`, left to right (a prefix then at least one word character).
std::vector<std::string> PrefixedWords(std::string_view text, std::string_view prefix, std::string_view open = {},
                                       std::string_view close = {})
{
    std::vector<std::string> found;
    Scan(text, [&](std::size_t pos) -> std::optional<std::size_t> {
        if (!At(text, pos, open) || !At(text, pos + open.size(), prefix)) {
            return std::nullopt;
        }
        const std::size_t start = pos + open.size();
        const std::size_t end = WordEnd(text, start + prefix.size());
        if (end == start + prefix.size() || !At(text, end, close)) {
            return std::nullopt;
        }
        found.emplace_back(text.substr(start, end - start));
        return end + close.size();
    });
    return found;
}

// ---- files ----

std::string Read(const fs::path& path)
{
    return tools::ReadTextFile(path);
}

std::string NameOf(const fs::path& path)
{
    const std::u8string utf8 = path.filename().u8string();
    bool unmappable = false;
    return tools::Utf8ToLatin1(std::string(utf8.begin(), utf8.end()), unmappable);
}

std::string StemOf(const fs::path& path)
{
    const std::u8string utf8 = path.stem().u8string();
    bool unmappable = false;
    return tools::Utf8ToLatin1(std::string(utf8.begin(), utf8.end()), unmappable);
}

// The entries of `dir` named *<suffix>, in the folder's own order; the name's case counts except on Windows, whose
// file names have none. A folder that is not there has none (a section that reads a named file fails instead).
std::vector<fs::path> Glob(const fs::path& dir, std::string_view suffix)
{
    std::vector<fs::path> found;
    if (!fs::is_directory(dir)) {
        return found;
    }
    for (const auto& entry : fs::directory_iterator(dir)) {
        std::string name = NameOf(entry.path());
#ifdef _WIN32
        const bool match = name.size() >= suffix.size() &&
                           LowerAscii(name.substr(name.size() - suffix.size())) == LowerAscii(std::string(suffix));
#else
        const bool match =
            name.size() >= suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
#endif
        if (match) {
            found.push_back(entry.path());
        }
    }
    return found;
}

// By file name, ignoring case; files whose names tie keep their order.
std::vector<fs::path> SortedByName(std::vector<fs::path> files)
{
    std::stable_sort(files.begin(), files.end(), [](const fs::path& a, const fs::path& b) {
        return LowerAscii(NameOf(a)) < LowerAscii(NameOf(b));
    });
    return files;
}

std::vector<std::string> Lines(const fs::path& path)
{
    return tools::SplitLines(Read(path));
}

// ---- Borland constructs ----

// One alternative of a construct's pattern: a literal, with a word boundary before and/or after it.
struct Token {
    bool boundaryBefore;
    std::string_view text;
    bool boundaryAfter;
};

struct Construct {
    std::string_view name;
    std::vector<Token> tokens; // tried in order at each position
};

Token Word(std::string_view text)
{
    return {true, text, true};
}

Token Call(std::string_view text) // a boundary before only: "Suspend(", "Application->"
{
    return {true, text, false};
}

Token Plain(std::string_view text)
{
    return {false, text, false};
}

const std::vector<Construct>& Constructs()
{
    static const std::vector<Construct> constructs = {
        {"VCL form/app",
         {Word("TForm"), Call("Application->"), Word("TPanel"), Word("TTimer"), Word("TApplicationEvents"),
          Word("MessageDlg")}},
        {"ScktComp sockets",
         {Word("TCustomWinSocket"), Word("TServerSocket"), Word("SendText"), Word("ReceiveText"), Word("SocketHandle"),
          Word("RemoteAddress"), Word("ActiveConnections")}},
        {"BDE database",
         {Word("TQuery"), Word("TDatabase"), Word("TSession"), Word("myquery"), Word("FieldByName"), Word("ExecSQL")}},
        {"TThread/sync",
         {Word("TThread"), Word("Synchronize"), Word("TCriticalSection"), Call("Suspend("), Call("Resume(")}},
        {"AnsiString (String)", {Word("String")}},
        {"TStringList", {Word("TStringList")}},
        {"TDateTime/TTimeStamp",
         {Word("TDateTime"), Word("TTimeStamp"), Call("Now()"), Word("DateTimeToTimeStamp"), Word("DateToStr"),
          Word("TimeToStr"), Word("DecodeDate"), Word("DayOfWeek")}},
        {"SysUtils conv",
         {Word("IntToStr"), Word("StrToInt"), Word("StrToIntDef"), Word("IntToHex"), Word("LowerCase"),
          Word("UpperCase"), Word("Trim"), Word("FileExists")}},
        {"Borland RTL random", {Call("random("), Call("randomize(")}},
        {"__fastcall", {Plain("__fastcall")}},
        {"Borland STL headers",
         {Plain("#include <vector.h>"), Plain("#include <deque.h>"), Plain("#include <list.h>"),
          Plain("#include <stack.h>"), Plain("#include <queue.h>")}},
        {"io.h/dirent/fstream.h",
         {Plain("#include <io.h>"), Plain("#include <dirent.h>"), Plain("#include <fstream.h>")}},
        {"Windows API", {Word("DWORD"), Call("Sleep("), Word("GetTickCount"), Word("WINAPI")}},
    };
    return constructs;
}

// A word boundary at `pos`: a word character on one side and none (or the text's end) on the other.
bool BoundaryAt(std::string_view text, std::size_t pos)
{
    return (pos > 0 && IsWordAt(text, pos - 1)) != IsWordAt(text, pos);
}

std::size_t CountOf(std::string_view text, const Construct& construct)
{
    std::size_t count = 0;
    Scan(text, [&](std::size_t pos) -> std::optional<std::size_t> {
        for (const Token& t : construct.tokens) {
            const std::size_t end = pos + t.text.size();
            if (At(text, pos, t.text) && (!t.boundaryBefore || BoundaryAt(text, pos)) &&
                (!t.boundaryAfter || BoundaryAt(text, end))) {
                ++count;
                return end;
            }
        }
        return std::nullopt;
    });
    return count;
}

// ---- the handler and command branches ----

// "    if (family == OP_X)" or "    if (family == OP_X && action == AC_Y)": the family and the action.
std::optional<std::pair<std::string, std::string>> FamilyBranch(std::string_view line)
{
    constexpr std::string_view kStart = "    if (family == ";
    if (!StartsWith(line, kStart) || !At(line, kStart.size(), "OP_")) {
        return std::nullopt;
    }
    const std::size_t familyEnd = WordEnd(line, kStart.size() + 3);
    if (familyEnd == kStart.size() + 3) {
        return std::nullopt;
    }
    std::pair<std::string, std::string> branch{std::string(line.substr(kStart.size(), familyEnd - kStart.size())), ""};
    constexpr std::string_view kAction = " && action == AC_";
    if (At(line, familyEnd, kAction)) {
        const std::size_t actionStart = familyEnd + kAction.size() - 3;
        const std::size_t actionEnd = WordEnd(line, familyEnd + kAction.size());
        if (actionEnd > familyEnd + kAction.size() && At(line, actionEnd, ")")) {
            branch.second = std::string(line.substr(actionStart, actionEnd - actionStart));
            return branch;
        }
    }
    if (At(line, familyEnd, ")")) {
        return branch;
    }
    return std::nullopt;
}

// "        if (action == AC_X || action == AC_Y)": the condition.
std::optional<std::string> ActionBranch(std::string_view line)
{
    constexpr std::string_view kStart = "        if (";
    constexpr std::string_view kAction = "action == AC_";
    if (!StartsWith(line, kStart)) {
        return std::nullopt;
    }
    auto actionEnd = [&](std::size_t pos) -> std::optional<std::size_t> {
        if (!At(line, pos, kAction)) {
            return std::nullopt;
        }
        const std::size_t end = WordEnd(line, pos + kAction.size());
        return end > pos + kAction.size() ? std::optional(end) : std::nullopt;
    };
    auto end = actionEnd(kStart.size());
    if (!end) {
        return std::nullopt;
    }
    while (At(line, *end, " || ")) {
        const auto next = actionEnd(*end + 4);
        if (!next) {
            break;
        }
        end = next;
    }
    if (!At(line, *end, ")")) {
        return std::nullopt;
    }
    return std::string(line.substr(kStart.size(), *end - kStart.size()));
}

// "<blanks>if (data[2] == 'x' || data[2] == 'y'[ && ...])": the letters' condition.
std::optional<std::string> LetterCommand(std::string_view line)
{
    std::size_t pos = 0;
    while (pos < line.size() && IsBlank(static_cast<unsigned char>(line[pos]))) {
        ++pos;
    }
    if (pos == 0 || !At(line, pos, "if (")) {
        return std::nullopt;
    }
    const std::size_t start = pos + 4;
    constexpr std::string_view kLetter = "data[2] == '";
    auto letterEnd = [&](std::size_t at) -> std::optional<std::size_t> {
        if (!At(line, at, kLetter) || !IsWordAt(line, at + kLetter.size()) || !At(line, at + kLetter.size() + 1, "'")) {
            return std::nullopt;
        }
        return at + kLetter.size() + 2;
    };
    auto end = letterEnd(start);
    if (!end) {
        return std::nullopt;
    }
    while (At(line, *end, " || ")) {
        const auto next = letterEnd(*end + 4);
        if (!next) {
            break;
        }
        end = next;
    }
    const std::string_view rest = line.substr(*end);
    const bool more = rest.size() >= 5 && StartsWith(rest, " && ") && rest.back() == ')';
    if (!more && rest != ")") {
        return std::nullopt;
    }
    return std::string(line.substr(start, *end - start));
}

// The quoted single word characters of `text`: 'x'.
std::vector<std::string> QuotedLetters(std::string_view text)
{
    std::vector<std::string> letters;
    Scan(text, [&](std::size_t pos) -> std::optional<std::size_t> {
        if (At(text, pos, "'") && IsWordAt(text, pos + 1) && At(text, pos + 2, "'")) {
            letters.emplace_back(1, text[pos + 1]);
            return pos + 3;
        }
        return std::nullopt;
    });
    return letters;
}

// "    if (query_result->query_type == DbQueryType_X)": the query type.
std::optional<std::string> CallbackBranch(std::string_view line)
{
    constexpr std::string_view kStart = "    if (query_result->query_type == ";
    constexpr std::string_view kType = "DbQueryType_";
    if (!StartsWith(line, kStart) || !At(line, kStart.size(), kType)) {
        return std::nullopt;
    }
    const std::size_t end = WordEnd(line, kStart.size() + kType.size());
    if (end == kStart.size() + kType.size() || !At(line, end, ")")) {
        return std::nullopt;
    }
    return std::string(line.substr(kStart.size(), end - kStart.size()));
}

std::size_t FindLine(const std::vector<std::string>& lines, std::size_t from,
                     const std::function<bool(const std::string&)>& is, const char* what)
{
    for (std::size_t i = from; i < lines.size(); ++i) {
        if (is(lines[i])) {
            return i;
        }
    }
    throw std::runtime_error(std::string("Packets.cpp: ") + what);
}

// The line before `i` (none before the first).
std::string LineBefore(const std::vector<std::string>& lines, std::size_t i)
{
    return i == 0 ? std::string() : lines[i - 1];
}

// ---- the SQL ----

// A statement's start: a quote, then SELECT, UPDATE, INSERT INTO, DELETE FROM, SHOW or REPLACE and a space.
bool HasStatement(std::string_view line)
{
    for (std::size_t q = line.find('"'); q != std::string_view::npos; q = line.find('"', q + 1)) {
        for (const std::string_view word : {"SELECT", "UPDATE", "INSERT INTO", "DELETE FROM", "SHOW", "REPLACE"}) {
            if (At(line, q + 1, word) && At(line, q + 1 + word.size(), " ")) {
                return true;
            }
        }
    }
    return false;
}

// The source with each string literal that continues on the next line (a quote, blanks holding a line break, a quote)
// joined into one.
std::string JoinContinuedLiterals(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    std::size_t pos = 0;
    while (pos < text.size()) {
        if (text[pos] == '"') {
            std::size_t end = pos + 1;
            bool lineBreak = false;
            while (end < text.size() && IsBlank(static_cast<unsigned char>(text[end]))) {
                lineBreak = lineBreak || text[end] == '\n';
                ++end;
            }
            if (lineBreak && end < text.size() && text[end] == '"') {
                pos = end + 1;
                continue;
            }
        }
        out += text[pos];
        ++pos;
    }
    return out;
}

// A character of a SELECT's column list: letters, digits, '_', ',', ' ', '(', ')' and '*'.
bool IsSelectListChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == ',' ||
           c == ' ' || c == '(' || c == ')' || c == '*';
}

// ---- the runtime files ----

// A path literal's start: [.][up to two / or \][.\\ or ./] then a runtime folder's name.
bool IsRuntimePath(std::string_view content)
{
    constexpr std::string_view kFolders[] = {"config", "logs", "cache", "pub", "maps", "quests"};
    auto folderAt = [&](std::size_t pos) {
        return std::any_of(std::begin(kFolders), std::end(kFolders),
                           [&](std::string_view f) { return At(content, pos, f); });
    };
    for (const std::size_t dot : {std::size_t{1}, std::size_t{0}}) {
        if (dot == 1 && !At(content, 0, ".")) {
            continue;
        }
        std::size_t slashes = 0;
        while (slashes < 2 && dot + slashes < content.size() &&
               (content[dot + slashes] == '/' || content[dot + slashes] == '\\')) {
            ++slashes;
        }
        for (std::size_t s = slashes + 1; s-- > 0;) {
            const std::size_t at = dot + s;
            for (const std::string_view relative :
                 {std::string_view(".\\\\"), std::string_view("./"), std::string_view()}) {
                if (At(content, at, relative) && folderAt(at + relative.size())) {
                    return true;
                }
            }
        }
    }
    return false;
}

} // namespace

Source::Source(fs::path gameServer) : gameServer_(std::move(gameServer)), src_(gameServer_ / "src") {}

std::vector<std::string> Source::units() const
{
    std::vector<std::string> rows{"| unit | .cpp lines | .h lines | first comment |", "|---|---:|---:|---|"};
    for (const fs::path& cpp : SortedByName(Glob(src_, ".cpp"))) {
        fs::path h = fs::path(cpp).replace_extension(".h");
        if (!fs::exists(h)) {
            for (const fs::path& other : Glob(src_, ".h")) {
                if (LowerAscii(StemOf(other)) == LowerAscii(StemOf(cpp))) {
                    h = other;
                    break;
                }
            }
        }
        std::size_t headerLines = 0;
        std::string comment;
        if (fs::exists(h)) {
            const std::string text = Read(h);
            headerLines = tools::SplitLines(text).size();
            for (const std::string& line : Split(text, "\n")) {
                if (line.size() > 3 && StartsWith(line, "// ")) {
                    comment = line.substr(3);
                    break;
                }
            }
        }
        rows.push_back("| " + StemOf(cpp) + " | " + std::to_string(Lines(cpp).size()) + " | " +
                       std::to_string(headerLines) + " | " + comment + " |");
    }
    return rows;
}

std::vector<std::string> Source::borland() const
{
    std::vector<fs::path> all = Glob(src_, ".cpp");
    const std::vector<fs::path> headers = Glob(src_, ".h");
    all.insert(all.end(), headers.begin(), headers.end());
    const std::vector<fs::path> files = SortedByName(std::move(all));
    std::vector<std::string> texts;
    texts.reserve(files.size());
    for (const fs::path& f : files) {
        texts.push_back(Read(f));
    }
    std::vector<std::string> rows{"| construct | files | hits | files (when few) |", "|---|---:|---:|---|"};
    for (const Construct& construct : Constructs()) {
        std::vector<std::string> hitFiles;
        std::size_t total = 0;
        for (std::size_t i = 0; i < files.size(); ++i) {
            const std::size_t n = CountOf(texts[i], construct);
            if (n > 0) {
                hitFiles.push_back(NameOf(files[i]));
                total += n;
            }
        }
        const std::string few = hitFiles.size() <= 8 ? Join(hitFiles, ", ") : std::string();
        rows.push_back("| " + std::string(construct.name) + " | " + std::to_string(hitFiles.size()) + " | " +
                       std::to_string(total) + " | " + few + " |");
    }
    return rows;
}

std::vector<Handler> Source::handlers() const
{
    const std::vector<std::string> lines = Lines(src_ / "Packets.cpp");
    const std::size_t start = FindLine(
        lines, 0, [](const std::string& l) { return StartsWith(l, "bool Packets::Player_HandlePacket"); },
        "no Packets::Player_HandlePacket");
    const std::size_t end =
        FindLine(lines, start + 1, [](const std::string& l) { return l == "}"; }, "Player_HandlePacket has no end");

    auto commentBefore = [&](std::size_t i) {
        std::size_t j = i - 1;
        while (j > start && StartsWith(StripBlanks(lines[j]), "//")) {
            --j;
        }
        std::vector<std::string> block;
        for (std::size_t k = j + 1; k < i; ++k) {
            block.push_back(StripBlanks(LstripDots(StripBlanks(From(StripBlanks(lines[k]), 2)))));
        }
        return Join(block, " ");
    };

    std::vector<Handler> out;
    std::optional<std::string> family;
    std::string familyDescription;
    std::size_t familyActions = 0;
    std::size_t familyLine = 0;
    auto closeFamily = [&] {
        if (family && familyActions == 0) {
            out.push_back({*family, "(any)", familyLine, familyDescription});
        }
    };
    for (std::size_t i = start; i < end; ++i) {
        if (const auto branch = FamilyBranch(lines[i])) {
            closeFamily();
            family = branch->first;
            familyLine = i + 1;
            familyDescription = commentBefore(i);
            familyActions = 0;
            if (!branch->second.empty()) {
                out.push_back({*family, branch->second, i + 1, familyDescription});
                familyActions = 1;
            }
            continue;
        }
        const auto condition = ActionBranch(lines[i]);
        if (condition && family) {
            std::string description = commentBefore(i);
            out.push_back({*family, Join(PrefixedWords(*condition, "AC_"), " / "), i + 1,
                           description.empty() ? familyDescription : description});
            ++familyActions;
        }
    }
    closeFamily();
    return out;
}

std::vector<Command> Source::commands() const
{
    const std::vector<std::string> lines = Lines(src_ / "Packets.cpp");
    std::vector<Command> out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        if (const auto condition = LetterCommand(line)) {
            const std::string before = StripBlanks(LineBefore(lines, i));
            if (StartsWith(before, "// ..")) {
                std::vector<std::string> letters;
                for (const std::string& letter : QuotedLetters(*condition)) {
                    letters.push_back("$" + letter);
                }
                out.push_back({Join(letters, "/"), i + 1, StripBlanks(From(before, 5))});
            }
        }
        if (!PrefixedWords(line, "#", "data == \"", "\"").empty()) {
            out.push_back({Join(PrefixedWords(line, "#", "\"", "\""), "/"), i + 1, "player command"});
        }
    }
    return out;
}

std::vector<Callback> Source::callbacks() const
{
    const std::vector<std::string> lines = Lines(src_ / "Packets.cpp");
    std::vector<Callback> out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (const auto type = CallbackBranch(lines[i])) {
            const std::string before = StripBlanks(LineBefore(lines, i));
            const std::string description =
                StartsWith(before, "//") ? StripBlanks(LstripDots(StripBlanks(From(before, 2)))) : std::string();
            out.push_back({*type, i + 1, description});
        }
    }
    return out;
}

std::vector<std::string> Source::sql() const
{
    std::vector<std::string> rows{"| where | statement (first lines) |", "|---|---|"};
    for (const fs::path& f : SortedByName(Glob(src_, ".cpp"))) {
        const std::vector<std::string> lines = Lines(f);
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (!HasStatement(lines[i])) {
                continue;
            }
            std::vector<std::string> parts;
            for (std::size_t k = i; k < std::min(i + 4, lines.size()); ++k) {
                parts.push_back(StripBlanks(lines[k]));
            }
            std::string statement = tools::CollapseBlanks(Join(parts, " ")).substr(0, 230);
            rows.push_back("| " + NameOf(f) + ":" + std::to_string(i + 1) + " | `" +
                           ReplaceAll(std::move(statement), "|", "/") + "` |");
        }
    }
    return rows;
}

std::map<std::string, std::set<std::string>> Source::columns() const
{
    std::map<std::string, std::set<std::string>> tables;
    std::vector<std::string> texts;
    for (const fs::path& f : Glob(src_, ".cpp")) {
        texts.push_back(Read(f));
    }
    const std::string all = Join(texts, "\n");
    const std::string joined = JoinContinuedLiterals(all);
    const std::string_view text = joined;

    // INSERT INTO endl_x (a, b, ...)
    Scan(text, [&](std::size_t pos) -> std::optional<std::size_t> {
        constexpr std::string_view kInsert = "INSERT INTO endl_";
        if (!At(text, pos, kInsert)) {
            return std::nullopt;
        }
        const std::size_t tableStart = pos + 12;
        const std::size_t tableEnd = WordEnd(text, pos + kInsert.size());
        if (tableEnd == pos + kInsert.size() || !At(text, tableEnd, " (")) {
            return std::nullopt;
        }
        const std::size_t close = text.find(')', tableEnd + 2);
        if (close == std::string_view::npos) {
            return std::nullopt;
        }
        auto& columns = tables[std::string(text.substr(tableStart, tableEnd - tableStart))];
        for (const std::string& c : Split(text.substr(tableEnd + 2, close - tableEnd - 2), ",")) {
            columns.insert(StripBlanks(c));
        }
        return close + 1;
    });

    // SELECT a, b, ... FROM endl_x (in any case)
    Scan(text, [&](std::size_t pos) -> std::optional<std::size_t> {
        if (!AtIgnoringCase(text, pos, "SELECT ")) {
            return std::nullopt;
        }
        const std::size_t listStart = pos + 7;
        for (std::size_t listEnd = listStart; listEnd < text.size() && IsSelectListChar(text[listEnd]);) {
            ++listEnd;
            const std::size_t tableStart = listEnd + 6;
            if (AtIgnoringCase(text, listEnd, " FROM endl_")) {
                const std::size_t tableEnd = WordEnd(text, listEnd + 11);
                if (tableEnd > listEnd + 11) {
                    // a table is listed once a plain column of it is found ("SELECT * FROM" names none)
                    const std::string table(text.substr(tableStart, tableEnd - tableStart));
                    for (const std::string& part : Split(text.substr(listStart, listEnd - listStart), ",")) {
                        const std::string c = Split(StripBlanks(part), " as ")[0];
                        if (!c.empty() && ColumnCharsEnd(c, 0) == c.size()) {
                            tables[table].insert(c);
                        }
                    }
                    return tableEnd;
                }
            }
        }
        return std::nullopt;
    });

    // UPDATE endl_x SET a = ..., b = ...
    Scan(text, [&](std::size_t pos) -> std::optional<std::size_t> {
        constexpr std::string_view kUpdate = "UPDATE endl_";
        if (!At(text, pos, kUpdate)) {
            return std::nullopt;
        }
        const std::size_t tableStart = pos + 7;
        const std::size_t tableEnd = WordEnd(text, pos + kUpdate.size());
        if (tableEnd == pos + kUpdate.size() || !At(text, tableEnd, " SET ")) {
            return std::nullopt;
        }
        // assignments: name = value up to a comma or a quote, the comma, blanks; as many as follow
        const std::size_t setStart = tableEnd + 5;
        std::size_t setEnd = setStart;
        while (true) {
            const std::size_t nameEnd = ColumnCharsEnd(text, setEnd);
            if (nameEnd == setEnd || !At(text, nameEnd, " = ")) {
                break;
            }
            std::size_t next = nameEnd + 3;
            while (next < text.size() && text[next] != ',' && text[next] != '"') {
                ++next;
            }
            if (next < text.size() && text[next] == ',') {
                ++next;
            }
            while (next < text.size() && IsBlank(static_cast<unsigned char>(text[next]))) {
                ++next;
            }
            setEnd = next;
        }
        if (setEnd == setStart) {
            return std::nullopt;
        }
        const std::string_view set = text.substr(setStart, setEnd - setStart);
        auto& columns = tables[std::string(text.substr(tableStart, tableEnd - tableStart))];
        Scan(set, [&](std::size_t at) -> std::optional<std::size_t> {
            const std::size_t nameEnd = ColumnCharsEnd(set, at);
            if (nameEnd == at || !At(set, nameEnd, " = ")) {
                return std::nullopt;
            }
            columns.insert(std::string(set.substr(at, nameEnd - at)));
            return nameEnd + 3;
        });
        return setEnd;
    });

    // the UPDATE builders: query... = x + ", name = "
    Scan(text, [&](std::size_t pos) -> std::optional<std::size_t> {
        std::size_t at = pos;
        if (At(text, pos, "query")) {
            at += 5;
        } else if (At(text, pos, "save_query")) {
            at += 10;
        } else if (At(text, pos, "sql")) {
            at += 3;
        } else {
            return std::nullopt;
        }
        at = WordEnd(text, at);
        if (!At(text, at, " = ")) {
            return std::nullopt;
        }
        const std::size_t valueEnd = WordEnd(text, at + 3);
        if (valueEnd == at + 3 || !At(text, valueEnd, " + \"")) {
            return std::nullopt;
        }
        at = valueEnd + 4;
        while (at < text.size() && IsBlank(static_cast<unsigned char>(text[at]))) {
            ++at;
        }
        if (At(text, at, ",")) {
            ++at;
        }
        while (at < text.size() && IsBlank(static_cast<unsigned char>(text[at]))) {
            ++at;
        }
        const std::size_t nameEnd = ColumnCharsEnd(text, at);
        if (nameEnd == at || !At(text, nameEnd, " = ")) {
            return std::nullopt;
        }
        tables["(UPDATE builders)"].insert(std::string(text.substr(at, nameEnd - at)));
        return nameEnd + 3;
    });

    std::set<std::string> labels;
    for (const std::string_view call : {"Db_GetString(\"", "Db_GetInt(\"", "FieldByName(\""}) {
        Scan(all, [&](std::size_t pos) -> std::optional<std::size_t> {
            if (!At(all, pos, call)) {
                return std::nullopt;
            }
            const std::size_t end = WordEnd(all, pos + call.size());
            if (end == pos + call.size() || !At(all, end, "\")")) {
                return std::nullopt;
            }
            labels.insert(all.substr(pos + call.size(), end - pos - call.size()));
            return end + 2;
        });
    }
    tables["(Db_Get*/FieldByName labels)"] = std::move(labels);
    return tables;
}

std::vector<std::string> Source::config() const
{
    const std::string text = Read(src_ / "Settings.cpp");
    std::vector<std::string> rows{"| key (lower case) | type | field |", "|---|---|---|"};
    Scan(text, [&](std::size_t pos) -> std::optional<std::size_t> {
        if (!At(text, pos, "ReadIni")) {
            return std::nullopt;
        }
        for (const std::string_view type : {"Int", "String", "Bool"}) {
            const std::size_t keyStart = pos + 7 + type.size() + 2;
            if (!At(text, pos + 7, type) || !At(text, pos + 7 + type.size(), "(\"")) {
                continue;
            }
            const std::size_t keyEnd = WordEnd(text, keyStart);
            if (keyEnd == keyStart || !At(text, keyEnd, "\", ")) {
                continue;
            }
            const std::size_t fieldEnd = WordEnd(text, keyEnd + 3);
            if (fieldEnd == keyEnd + 3 || !At(text, fieldEnd, ")")) {
                continue;
            }
            rows.push_back("| " + text.substr(keyStart, keyEnd - keyStart) + " | " + std::string(type) + " | " +
                           text.substr(keyEnd + 3, fieldEnd - keyEnd - 3) + " |");
            return fieldEnd + 1;
        }
        return std::nullopt;
    });
    return rows;
}

std::vector<std::string> Source::files() const
{
    std::set<std::string> found;
    for (const fs::path& f : Glob(src_, ".cpp")) {
        const std::string text = Read(f);
        const std::string name = NameOf(f);
        Scan(text, [&](std::size_t pos) -> std::optional<std::size_t> {
            if (!At(text, pos, "\"")) {
                return std::nullopt;
            }
            const std::size_t close = text.find('"', pos + 1);
            if (close == std::string::npos) {
                return std::nullopt;
            }
            const std::string_view content = std::string_view(text).substr(pos + 1, close - pos - 1);
            if (!IsRuntimePath(content)) {
                return std::nullopt;
            }
            found.insert("| " + std::string(content) + " | " + name + " |");
            return close + 1;
        });
    }
    std::vector<std::string> rows{"| path literal | unit |", "|---|---|"};
    rows.insert(rows.end(), found.begin(), found.end());
    return rows;
}

std::vector<std::string> Source::quirks() const
{
    std::vector<std::string> headings;
    for (const std::string& line : Lines(gameServer_ / "QUIRKS.md")) {
        if (StartsWith(line, "## ")) {
            headings.push_back(line.substr(3));
        }
    }
    return headings;
}

const std::vector<std::string>& Source::SectionNames()
{
    static const std::vector<std::string> names = {"units", "borland", "handlers", "commands", "callbacks",
                                                   "sql",   "columns", "config",   "files",    "quirks"};
    return names;
}

std::vector<std::string> Source::section(const std::string& name) const
{
    std::vector<std::string> rows;
    if (name == "units") {
        return units();
    }
    if (name == "borland") {
        return borland();
    }
    if (name == "handlers") {
        for (const Handler& h : handlers()) {
            rows.push_back("| " + h.family + " | " + h.action + " | Packets.cpp:" + std::to_string(h.line) + " | " +
                           h.description + " |");
        }
        return rows;
    }
    if (name == "commands") {
        for (const Command& c : commands()) {
            rows.push_back("| " + c.command + " | Packets.cpp:" + std::to_string(c.line) + " | " + c.description +
                           " |");
        }
        return rows;
    }
    if (name == "callbacks") {
        for (const Callback& c : callbacks()) {
            rows.push_back("| " + c.queryType + " | Packets.cpp:" + std::to_string(c.line) + " | " + c.description +
                           " |");
        }
        return rows;
    }
    if (name == "sql") {
        return sql();
    }
    if (name == "columns") {
        for (const auto& [table, columns] : this->columns()) {
            rows.push_back("- **" + table +
                           "**: " + Join(std::vector<std::string>(columns.begin(), columns.end()), ", "));
        }
        return rows;
    }
    if (name == "config") {
        return config();
    }
    if (name == "files") {
        return files();
    }
    if (name == "quirks") {
        for (const std::string& q : quirks()) {
            rows.push_back("- " + q);
        }
        return rows;
    }
    throw std::runtime_error("unknown section " + name + " (" + Join(SectionNames(), ", ") + ", all)");
}

namespace {

std::string ReadUtf8Text(const fs::path& path)
{
    std::string text = tools::ReadTextFile(path);
    if (!tools::IsUtf8(text)) {
        throw std::runtime_error(path.string() + " is not UTF-8");
    }
    return text;
}

std::string Utf8(const std::string& latin1)
{
    return tools::Latin1ToUtf8(latin1);
}

} // namespace

std::string WriteDocs(const Source& source, const fs::path& docs)
{
    std::vector<std::string> parts{ReadUtf8Text(docs / "INVENTORY.head.md")};
    for (const std::string name : {"units", "borland", "sql", "columns", "config", "files", "quirks"}) {
        parts.push_back("## Generated: " + name + "\n\n" + Utf8(Join(source.section(name), "\n")) + "\n");
    }
    tools::WriteFile(docs / "INVENTORY.md", Join(parts, "\n"));

    std::map<std::string, std::string> status;
    const fs::path statusFile = docs / "features_status.tsv";
    if (fs::exists(statusFile)) {
        for (const std::string& line : tools::SplitLines(ReadUtf8Text(statusFile))) {
            if (!line.empty() && line[0] != '#') {
                const std::size_t tab = line.find('\t');
                status[line.substr(0, tab)] = tab == std::string::npos ? std::string() : line.substr(tab + 1);
            }
        }
    }
    std::vector<std::string> rows = {
        "# Feature ledger",
        "",
        "Every behaviour of the original server, with how it is tested. Generated by",
        "`verity-inventory --docs` (tools/inventory) from the archive; test status lives in `features_status.tsv`",
        "(key, tab, status). A feature counts as accounted for only with a passing test named in its row.",
        "",
        "Status values: `untested`, `unit:<test>`, `tcp:<test>`, `ws:<test>`, `tcp+ws:<test>`,",
        "`replay:<run>` (a lockstep replay of that oracle run matched every byte; verity-replay-coverage),",
        "`needs-trace` (needs a capture from the original server),",
        "`no-client-path:<reason>` (no client can reach it in the original; not counted as tested).",
        ""};
    std::size_t total = 0;
    std::size_t tested = 0;
    std::size_t unreachable = 0;
    auto row = [&](const std::string& key, const std::string& cells) {
        ++total;
        const auto found = status.find(key);
        const std::string st = found == status.end() ? "untested" : found->second;
        if (StartsWith(st, "no-client-path:")) {
            ++unreachable;
        } else if (st != "untested" && st != "needs-trace") {
            ++tested;
        }
        return "| " + key + " | " + cells + " | " + st + " |";
    };

    rows.insert(rows.end(), {"## Packet handlers (`Packets::Player_HandlePacket`)", "",
                             "| key | family | action | where | what | status |", "|---|---|---|---|---|---|"});
    for (const Handler& h : source.handlers()) {
        const std::string key = Utf8("H:" + h.family + ":" + ReplaceAll(h.action, " / ", "+"));
        rows.push_back(row(key, Utf8(h.family + " | " + h.action + " | Packets.cpp:" + std::to_string(h.line) + " | " +
                                     h.description)));
    }
    rows.insert(rows.end(),
                {"", "## Chat commands", "", "| key | command | where | what | status |", "|---|---|---|---|---|"});
    for (const Command& c : source.commands()) {
        rows.push_back(row(Utf8("C:" + c.command), Utf8("`" + c.command + "` | Packets.cpp:" + std::to_string(c.line) +
                                                        " | " + c.description)));
    }
    rows.insert(rows.end(), {"", "## Database result callbacks (`Packets::MysqlCallback_Dispatch`)", "",
                             "| key | query type | where | what | status |", "|---|---|---|---|---|"});
    for (const Callback& c : source.callbacks()) {
        rows.push_back(row(Utf8("D:" + c.queryType),
                           Utf8(c.queryType + " | Packets.cpp:" + std::to_string(c.line) + " | " + c.description)));
    }
    rows.insert(rows.end(), {"", "## Timed systems and server lifecycle", "", "| key | system | where | status |",
                             "|---|---|---|---|"});
    static const std::vector<std::array<std::string_view, 3>> kTimed = {
        {"T:Game_Tick", "game tick: pings, timers, regen, removal, shutdown, kill-counter clear", "Packets.cpp"},
        {"T:Players_Tick", "players tick: queued actions", "Players.cpp"},
        {"T:Npc_Tick", "NPC movement, attacks, spawns", "Npccontrol.cpp"},
        {"T:Logins_Tick", "login throttling", "Logins.cpp"},
        {"T:Door_Tick", "doors close again", "Doorcontrol.cpp"},
        {"T:Effect_Tick", "quakes, hp/tp drain, spikes", "Effectcontrol.cpp"},
        {"T:Event_Tick", "evacuations and arenas", "Eventcontrol.cpp"},
        {"T:Wedding_Tick", "wedding ceremonies", "Weddings.cpp"},
        {"T:Chest_Tick", "chest refills", "Chestcontrol.cpp"},
        {"T:Status_Tick", "endl_server status row, window panels", "MainForm.cpp, Mysqlcontrols.cpp"},
        {"T:Licence_Tick", "licence and registered-name checks", "MainForm.cpp, Serial.cpp"},
        {"L:Startup", "boot log, DB init, caches, pub files, maps, quests, arenas, listener", "MainForm.cpp"},
        {"L:Init", "connection init handshake, version/ban replies", "Packets.cpp Server_HandleInit"},
        {"L:Disconnect", "socket close/error removes the player and saves", "MainForm.cpp, Players.cpp"},
        {"L:Shutdown", "shutdown: notify, remove all, flush caches, quit", "Packets.cpp Server_Shutdown"},
        {"L:ErrorLog", "unhandled exceptions to logs/error.log", "MainForm.cpp"},
        {"L:ChatLog", "chat log files", "Packets.cpp Server_AppendChatLog"},
    };
    for (const auto& [key, what, where] : kTimed) {
        rows.push_back(row(std::string(key), std::string(what) + " | " + std::string(where)));
    }
    rows.insert(rows.end(),
                {"",
                 "**" + std::to_string(tested) + " of " + std::to_string(total) + " features have a passing test; " +
                     std::to_string(unreachable) + " have no client path in the original.**",
                 ""});
    tools::WriteFile(docs / "FEATURES.md", Join(rows, "\n"));
    return "features: " + std::to_string(total) + " total, " + std::to_string(tested) + " tested, " +
           std::to_string(unreachable) + " no client path";
}

} // namespace verity::inventory
