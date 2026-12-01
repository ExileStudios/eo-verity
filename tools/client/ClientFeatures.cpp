#include "ClientFeatures.h"

#include "Arguments.h"
#include "Latin1.h"

#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>

namespace verity::clientdev::features {

namespace fs = std::filesystem;

namespace {

struct Handler {
    std::string family;
    std::string action;
    std::size_t line;
    std::string guard;
};

std::string Read(const fs::path& src, const std::string& name)
{
    return NewlinesAsLf(tools::ReadFile(src / name));
}

bool StartsWith(std::string_view text, std::size_t at, std::string_view head)
{
    return text.substr(at, head.size()) == head;
}

// Just past the bracket that closes the one at text[start].
std::size_t MatchParen(std::string_view text, std::size_t start, char open = '(', char close = ')')
{
    int depth = 0;
    for (std::size_t i = start; i < text.size(); ++i) {
        if (text[i] == open) {
            ++depth;
        } else if (text[i] == close && --depth == 0) {
            return i + 1;
        }
    }
    throw std::runtime_error(std::string("unbalanced ") + open + " at " + std::to_string(start));
}

// Comments as spaces, newlines kept, so offsets and line numbers stand.
std::string BlankComments(std::string_view text)
{
    std::string out(text);
    for (std::size_t i = 0; i < out.size();) {
        std::size_t end = 0;
        if (StartsWith(out, i, "//")) {
            end = std::min(out.find('\n', i), out.size());
        } else if (StartsWith(out, i, "/*")) {
            const std::size_t close = out.find("*/", i + 2);
            end = close == std::string::npos ? 0 : close + 2;
        }
        if (end == 0) {
            ++i;
            continue;
        }
        for (; i < end; ++i) {
            if (out[i] != '\n') {
                out[i] = ' ';
            }
        }
    }
    return out;
}

// Each "<keyword> == <prefix><word>" in `text`: the "<prefix><word>".
std::vector<std::string> Compared(std::string_view text, std::string_view keyword, std::string_view prefix)
{
    std::vector<std::string> found;
    for (std::size_t at = text.find(keyword); at != std::string_view::npos; at = text.find(keyword, at + 1)) {
        std::size_t i = BlankEnd(text, at + keyword.size());
        if (!StartsWith(text, i, "==")) {
            continue;
        }
        i = BlankEnd(text, i + 2);
        const std::size_t end = WordEnd(text, i + prefix.size());
        if (StartsWith(text, i, prefix) && end > i + prefix.size()) {
            found.emplace_back(text.substr(i, end - i));
            at = end - 1;
        }
    }
    return found;
}

// Each "<call>(AC_x, OP_y": the pair (OP_y, AC_x) and where it starts.
std::vector<std::tuple<std::string, std::string, std::size_t>> Calls(std::string_view text, std::string_view call)
{
    std::vector<std::tuple<std::string, std::string, std::size_t>> found;
    const std::string head = std::string(call) + "(";
    for (std::size_t at = text.find(head); at != std::string_view::npos; at = text.find(head, at + 1)) {
        const std::size_t action = at + head.size();
        const std::size_t actionEnd = WordEnd(text, action + 3);
        if (!StartsWith(text, action, "AC_") || actionEnd == action + 3 || actionEnd >= text.size() ||
            text[actionEnd] != ',') {
            continue;
        }
        const std::size_t family = BlankEnd(text, actionEnd + 1);
        const std::size_t familyEnd = WordEnd(text, family + 3);
        if (!StartsWith(text, family, "OP_") || familyEnd == family + 3) {
            continue;
        }
        found.emplace_back(std::string(text.substr(family, familyEnd - family)),
                           std::string(text.substr(action, actionEnd - action)), at);
        at = familyEnd - 1;
    }
    return found;
}

// The condition with its family and action comparisons taken out: what else guards the branch.
std::string Guard(std::string_view condition)
{
    std::string rest;
    for (std::size_t i = 0; i < condition.size();) {
        bool removed = false;
        for (const std::string_view keyword : {"family", "action"}) {
            if (!StartsWith(condition, i, keyword)) {
                continue;
            }
            std::size_t at = BlankEnd(condition, i + keyword.size());
            if (!StartsWith(condition, at, "==")) {
                continue;
            }
            at = BlankEnd(condition, at + 2);
            const std::size_t end = WordEnd(condition, at);
            if (end == at) {
                continue;
            }
            at = BlankEnd(condition, end);
            if (StartsWith(condition, at, "&&") || StartsWith(condition, at, "||")) {
                at += 2;
            }
            i = at;
            removed = true;
            break;
        }
        if (!removed) {
            rest += condition[i++];
        }
    }
    std::string collapsed;
    for (std::size_t i = 0; i < rest.size();) {
        if (IsBlankChar(rest[i])) {
            collapsed += ' ';
            i = BlankEnd(rest, i);
        } else {
            collapsed += rest[i++];
        }
    }
    const auto strip = [](char c) { return c == ' ' || c == '&' || c == '|' || c == '(' || c == ')'; };
    std::size_t from = 0;
    std::size_t to = collapsed.size();
    while (from < to && strip(collapsed[from])) {
        ++from;
    }
    while (to > from && strip(collapsed[to - 1])) {
        --to;
    }
    return collapsed.substr(from, to - from);
}

struct IfBlock {
    std::string condition;
    std::size_t bodyStart;
    std::size_t bodyEnd;
    std::size_t at; // where the `if` is
};

// Each `if (` in code[lo, hi): its condition and its body.
std::vector<IfBlock> IfBlocks(std::string_view code, std::size_t lo, std::size_t hi)
{
    std::vector<IfBlock> blocks;
    const std::string_view slice = code.substr(lo, hi - lo);
    for (std::size_t at = slice.find("if"); at != std::string_view::npos; at = slice.find("if", at + 1)) {
        const std::size_t open = BlankEnd(slice, at + 2);
        if (!IsBoundary(slice, at) || open >= slice.size() || slice[open] != '(') {
            continue;
        }
        const std::size_t conditionStart = lo + open;
        const std::size_t conditionEnd = MatchParen(code, conditionStart);
        const std::size_t bodyStart = BlankEnd(code, conditionEnd);
        std::size_t bodyEnd = 0;
        if (bodyStart < code.size() && code[bodyStart] == '{') {
            bodyEnd = MatchParen(code, bodyStart, '{', '}');
        } else {
            const std::size_t semicolon = code.find(';', bodyStart);
            if (semicolon == std::string_view::npos) {
                throw std::runtime_error("an if body without its ';'");
            }
            bodyEnd = semicolon + 1;
        }
        blocks.push_back({std::string(code.substr(conditionStart + 1, conditionEnd - conditionStart - 2)), bodyStart,
                          bodyEnd, lo + at});
        at = open;
    }
    return blocks;
}

std::vector<Handler> DispatchHandlers(const fs::path& src)
{
    const std::string code = BlankComments(Read(src, "Packetproces.cpp"));
    const std::size_t start = code.find("void PacketProcessor::DispatchPacket(");
    if (start == std::string::npos) {
        throw std::runtime_error("Packetproces.cpp: no PacketProcessor::DispatchPacket");
    }
    const std::size_t bodyStart = code.find('{', start);
    const std::size_t bodyEnd = MatchParen(code, bodyStart, '{', '}');
    const std::vector<IfBlock> blocks = IfBlocks(code, bodyStart, bodyEnd);
    struct FamilyBlock {
        std::vector<std::string> families;
        std::size_t from;
        std::size_t to;
    };
    std::vector<FamilyBlock> familyBlocks;
    for (const IfBlock& block : blocks) {
        if (block.condition.find("family") != std::string::npos) {
            familyBlocks.push_back({Compared(block.condition, "family", "OP_"), block.bodyStart, block.bodyEnd});
        }
    }
    std::vector<Handler> handlers;
    for (const IfBlock& block : blocks) {
        const std::vector<std::string> actions = Compared(block.condition, "action", "AC_");
        if (actions.empty()) {
            continue;
        }
        std::vector<std::string> families = Compared(block.condition, "family", "OP_");
        if (families.empty()) {
            const FamilyBlock* innermost = nullptr;
            for (const FamilyBlock& enclosing : familyBlocks) {
                if (enclosing.from < block.at && block.at < enclosing.to &&
                    (innermost == nullptr || enclosing.to - enclosing.from < innermost->to - innermost->from)) {
                    innermost = &enclosing;
                }
            }
            if (innermost == nullptr) {
                continue;
            }
            families = innermost->families;
        }
        const std::string guard = Guard(block.condition);
        const std::size_t line = CountLines(code, 0, block.at) + 1;
        for (const std::string& family : families) {
            for (const std::string& action : actions) {
                handlers.push_back({family, action, line, guard});
            }
        }
    }
    return handlers;
}

struct Operation {
    std::string name;
    std::vector<std::pair<std::string, std::string>> sends; // (family, action), sorted
    std::string comment;
    std::size_t line;
};

bool InOperationHead(char c)
{
    return IsWordChar(c) || IsBlankChar(c) || c == '*' || c == '&';
}

// The // lines just above text[at] (blank lines between them and it skipped), their texts joined with spaces.
std::string CommentAbove(std::string_view text, std::size_t at)
{
    std::string_view before = text.substr(0, at);
    while (!before.empty() && before.back() == '\n') {
        before.remove_suffix(1);
    }
    std::vector<std::string_view> lines;
    for (std::size_t from = 0;;) {
        const std::size_t newline = before.find('\n', from);
        lines.push_back(before.substr(from, newline == std::string_view::npos ? before.npos : newline - from));
        if (newline == std::string_view::npos) {
            break;
        }
        from = newline + 1;
    }
    std::vector<std::string_view> comment;
    while (!lines.empty()) {
        std::string_view line = lines.back();
        while (!line.empty() && IsBlankChar(line.front())) {
            line.remove_prefix(1);
        }
        if (!line.starts_with("//")) {
            break;
        }
        comment.insert(comment.begin(), StripBlank(line.substr(2)));
        lines.pop_back();
    }
    std::string joined;
    for (std::size_t i = 0; i < comment.size(); ++i) {
        joined += (i > 0 ? " " : "") + std::string(comment[i]);
    }
    return joined;
}

// PacketOperator's methods: each definition "<words> PacketOperator::Name(" from a line start, the packets its body
// sends, and the // comment lines just above it.
std::vector<Operation> Operations(const fs::path& src)
{
    const std::string text = Read(src, "Packetoperations.cpp");
    const std::string code = BlankComments(text);
    constexpr std::string_view kClass = "PacketOperator::";
    std::vector<Operation> operations;
    const std::size_t n = code.size();
    for (std::size_t p = 0;;) {
        std::size_t end = 0;
        if (p < n && IsWordChar(code[p])) {
            for (std::size_t q = p + 1;; ++q) {
                if (StartsWith(code, q, kClass)) {
                    const std::size_t name = q + kClass.size();
                    const std::size_t nameEnd = WordEnd(code, name);
                    const std::size_t open = BlankEnd(code, nameEnd);
                    if (nameEnd > name && open < n && code[open] == '(') {
                        end = open + 1;
                        const std::string method = code.substr(name, nameEnd - name);
                        if (method != "PacketOperator" && method != "ByteToChar") {
                            const std::size_t bodyStart = code.find('{', MatchParen(code, open));
                            const std::size_t bodyEnd = MatchParen(code, bodyStart, '{', '}');
                            std::set<std::pair<std::string, std::string>> sends;
                            for (const auto& [family, action, at] :
                                 Calls(std::string_view(code).substr(bodyStart, bodyEnd - bodyStart), "SendPacket")) {
                                sends.emplace(family, action);
                            }
                            operations.push_back({method,
                                                  {sends.begin(), sends.end()},
                                                  CommentAbove(text, p),
                                                  CountLines(code, 0, p) + 1});
                        }
                        break;
                    }
                }
                if (q >= n || !InOperationHead(code[q])) {
                    break;
                }
            }
        }
        const std::size_t newline = code.find('\n', end > 0 ? end - 1 : p);
        if (newline == std::string::npos) {
            break;
        }
        p = newline + 1;
    }
    return operations;
}

struct Controller {
    std::string unit;
    std::string type;
    std::string comment;
};

// Each Ctrl_*.h: its struct and the run of // lines just above it.
std::vector<Controller> Controllers(const fs::path& src)
{
    std::vector<std::string> files;
    for (const auto& entry : fs::directory_iterator(src)) {
        const std::u8string name8 = entry.path().filename().u8string();
        const std::string name(name8.begin(), name8.end());
        if (name.starts_with("Ctrl_") && name.ends_with(".h")) {
            files.push_back(name);
        }
    }
    std::sort(files.begin(), files.end());
    std::vector<Controller> rows;
    const auto structAt = [](std::string_view text, std::size_t at) -> std::optional<std::string> {
        if (!StartsWith(text, at, "struct")) {
            return std::nullopt;
        }
        const std::size_t name = BlankEnd(text, at + 6);
        const std::size_t nameEnd = WordEnd(text, name);
        if (name == at + 6 || nameEnd == name) {
            return std::nullopt;
        }
        return std::string(text.substr(name, nameEnd - name));
    };
    for (const std::string& file : files) {
        const std::string text = Read(src, file);
        const std::string unit = file.substr(0, file.size() - 2);
        bool found = false;
        // the comment blocks: runs of whole lines starting "//", each ended by its newline
        for (std::size_t at = 0; at < text.size() && !found;) {
            std::size_t end = at;
            std::vector<std::string> lines;
            while (StartsWith(text, end, "//")) {
                const std::size_t newline = text.find('\n', end);
                if (newline == std::string::npos) {
                    break;
                }
                lines.push_back(text.substr(end + 2, newline - end - 2));
                end = newline + 1;
            }
            if (!lines.empty()) {
                if (const auto type = structAt(text, end)) {
                    std::string comment;
                    for (std::size_t i = 0; i < lines.size(); ++i) {
                        comment += (i > 0 ? " " : "") + std::string(StripBlank(lines[i]));
                    }
                    rows.push_back({unit, *type, comment});
                    found = true;
                    break;
                }
            }
            const std::size_t newline = text.find('\n', end > at ? end - 1 : at);
            if (newline == std::string::npos) {
                break;
            }
            at = newline + 1;
        }
        if (!found) {
            std::string type = "?";
            for (std::size_t at = text.find("struct"); at != std::string::npos; at = text.find("struct", at + 1)) {
                if (const auto name = structAt(text, at)) {
                    type = *name;
                    break;
                }
            }
            rows.push_back({unit, type, ""});
        }
    }
    return rows;
}

std::string Replaced(const std::string& text, char from, std::string_view to)
{
    std::string out;
    for (const char c : text) {
        if (c == from) {
            out += to;
        } else {
            out += c;
        }
    }
    return out;
}

} // namespace

std::string Render(const fs::path& src)
{
    std::vector<std::string> out = {"<!-- generated by verity-clientdev features; do not edit by hand -->", ""};
    std::vector<Handler> handlers = DispatchHandlers(src);
    const std::string controls = Read(src, "Packetcontrols.cpp");
    const auto routes = Calls(controls, "DispatchPacket");
    const std::vector<Operation> operations = Operations(src);
    const std::vector<Controller> controllers = Controllers(src);
    std::set<std::pair<std::string, std::string>> pairs;
    for (const Handler& handler : handlers) {
        pairs.emplace(handler.family, handler.action);
    }
    out.push_back(std::to_string(handlers.size()) + " handler branches over " + std::to_string(pairs.size()) +
                  " distinct family/action pairs in `PacketProcessor::DispatchPacket`; " +
                  std::to_string(routes.size()) + " raw-frame routes in `Client::HandleRawPacket`; " +
                  std::to_string(operations.size()) + " send operations in `PacketOperator`; " +
                  std::to_string(controllers.size()) + " UI controllers.");
    out.emplace_back();
    out.emplace_back("## Server packets handled (DispatchPacket)");
    out.emplace_back();
    out.emplace_back("| # | family | action | source line | extra guard |");
    out.emplace_back("|---:|---|---|---:|---|");
    std::stable_sort(handlers.begin(), handlers.end(),
                     [](const Handler& a, const Handler& b) { return a.line < b.line; });
    for (std::size_t i = 0; i < handlers.size(); ++i) {
        const Handler& h = handlers[i];
        const std::string guard = Replaced(h.guard, '|', "\\|");
        const std::string head = "| " + std::to_string(i + 1) + " | " + h.family + " | " + h.action +
                                 " | Packetproces.cpp:" + std::to_string(h.line) + " |";
        std::string row = head;
        if (!guard.empty()) {
            row.append(" `").append(guard).append("`");
        }
        row += " |";
        out.push_back(std::move(row));
    }
    out.emplace_back();
    out.emplace_back("## Raw frames routed into DispatchPacket (HandleRawPacket)");
    out.emplace_back();
    out.emplace_back("| family | action | source line |");
    out.emplace_back("|---|---|---:|");
    for (const auto& [family, action, at] : routes) {
        std::string row = "| ";
        row.append(family).append(" | ").append(action).append(" | Packetcontrols.cpp:");
        row.append(std::to_string(CountLines(controls, 0, at) + 1)).append(" |");
        out.push_back(std::move(row));
    }
    out.emplace_back();
    out.emplace_back("## Client packets sent (PacketOperator)");
    out.emplace_back();
    out.emplace_back("| # | operation | sends | purpose (source comment) | line |");
    out.emplace_back("|---:|---|---|---|---:|");
    for (std::size_t i = 0; i < operations.size(); ++i) {
        const Operation& op = operations[i];
        std::string sent;
        for (const auto& [family, action] : op.sends) {
            sent += sent.empty() ? "" : ", ";
            sent.append(family).append("/").append(action);
        }
        out.push_back("| " + std::to_string(i + 1) + " | `" + op.name + "` | " +
                      (sent.empty() ? "(none directly)" : sent) + " | " + Replaced(op.comment, '|', "/") + " | " +
                      std::to_string(op.line) + " |");
    }
    out.emplace_back();
    out.emplace_back("## UI controllers");
    out.emplace_back();
    out.emplace_back("| unit | class | what it is (source comment) |");
    out.emplace_back("|---|---|---|");
    for (const Controller& row : controllers) {
        out.push_back("| " + row.unit + " | `" + row.type + "` | " + Replaced(row.comment, '|', "/") + " |");
    }
    out.emplace_back();
    std::string text;
    for (std::size_t i = 0; i < out.size(); ++i) {
        text += (i > 0 ? "\n" : "") + Utf8(out[i]);
    }
    return text;
}

int Command(const std::vector<std::string>& args)
{
    const Arguments parsed(args, {{"--out", true}}, 1);
    if (parsed.positional().empty()) {
        throw UsageError("the archive's GameClient/src folder is required");
    }
    const std::string text = Render(fs::path(parsed.positional()[0])) + "\n";
    if (const auto out = parsed.value("--out")) {
        tools::WriteFile(*out, text);
    } else {
        std::fwrite(text.data(), 1, text.size(), stdout);
    }
    return 0;
}

} // namespace verity::clientdev::features
