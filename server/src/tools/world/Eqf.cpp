#include "tools/world/Eqf.h"

#include "verity/tools/Text.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <string_view>

namespace verity::tools::world {

namespace {

constexpr std::int64_t kIntMax = 2147483647;

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

// The C locale's isalpha: ASCII letters only.
bool isLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isOperatorOrSymbol(char c)
{
    return std::string_view("()&|=!<>+-*/%;{}.,").find(c) != std::string_view::npos;
}

struct Token {
    enum class Kind : std::uint8_t { Ident, Bool, Number, String, Sym, End };
    Kind kind = Kind::End;
    std::string text; // ident (lower case), string, sym
    std::int64_t number = 0;
    bool boolean = false;
    int line = 1;

    // The token as a message shows it: a text quoted, a number as its digits.
    std::string Shown() const
    {
        switch (kind) {
        case Kind::Number:
            return std::to_string(number);
        case Kind::Bool:
            return boolean ? "true" : "false";
        case Kind::End:
            return "the end of the file";
        default:
            return Quoted(text);
        }
    }
};

std::string lineText(int line)
{
    return "line " + std::to_string(line);
}

std::vector<Token> tokens(const std::string& text)
{
    std::vector<Token> out;
    std::size_t i = 0;
    const std::size_t n = text.size();
    int line = 1;
    while (i < n) {
        const char ch = text[i];
        if (ch == '\n') {
            ++line;
            ++i;
        } else if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\v' || ch == '\f') {
            ++i;
        } else if (text.compare(i, 2, "//") == 0) {
            while (i < n && text[i] != '\n') {
                ++i;
            }
        } else if (ch == '"') {
            ++i;
            std::string value;
            for (;;) {
                if (i >= n || text[i] == '\n') {
                    throw EqfError(lineText(line) + ": a string runs past the end of its line");
                }
                if (text[i] == '\\' && i + 1 < n) { // any character, a line end too, as it is
                    line += text[i + 1] == '\n' ? 1 : 0;
                    value += text[i + 1];
                    i += 2;
                    continue;
                }
                if (text[i] == '"') {
                    ++i;
                    break;
                }
                value += text[i];
                ++i;
            }
            Token token;
            token.kind = Token::Kind::String;
            token.text = std::move(value);
            token.line = line;
            out.push_back(std::move(token));
        } else if (isDigit(ch)) {
            std::int64_t value = 0;
            while (i < n && isDigit(text[i])) {
                value = std::min<std::int64_t>(value * 10 + (text[i] - '0'), kIntMax + 1);
                ++i;
            }
            Token token;
            token.kind = Token::Kind::Number;
            token.number = std::min(value, kIntMax);
            token.line = line;
            out.push_back(std::move(token));
        } else if (isLetter(ch) || ch == '_' || ch == '$') {
            const std::size_t start = i;
            while (i < n && (isLetter(text[i]) || isDigit(text[i]) || text[i] == '_')) {
                ++i;
            }
            Token token;
            // eoplus lowers a word with std::tolower in the C locale: A to Z only.
            token.text = Lower(text.substr(start, i - start));
            token.line = line;
            if (token.text == "true" || token.text == "false") {
                token.kind = Token::Kind::Bool;
                token.boolean = token.text == "true";
            } else {
                token.kind = Token::Kind::Ident;
            }
            out.push_back(std::move(token));
        } else if (isOperatorOrSymbol(ch)) {
            Token token;
            token.kind = Token::Kind::Sym;
            token.text = std::string(1, ch);
            token.line = line;
            out.push_back(std::move(token));
            ++i;
        } else {
            throw EqfError(lineText(line) + ": unknown token " + Quoted(std::string(1, ch)));
        }
    }
    return out;
}

class Parser {
public:
    explicit Parser(const std::string& text) : toks_(tokens(text)) {}

    EqfQuest Parse()
    {
        EqfQuest quest;
        bool hasMain = false;
        while (peek().kind != Token::Kind::End) {
            const std::string word = take(Token::Kind::Ident).text;
            if (word == "main") {
                if (hasMain) {
                    throw EqfError("a second main block");
                }
                hasMain = true;
                main(quest);
            } else if (word == "state") {
                const std::string name = take(Token::Kind::Ident).text;
                if (quest.State(name) != nullptr) {
                    throw EqfError("state " + name + " is defined twice");
                }
                quest.states.push_back(state(name));
            } else {
                throw EqfError("expected main or state, found " + Quoted(word));
            }
        }
        if (!hasMain) {
            throw EqfError("no main block");
        }
        return quest;
    }

private:
    Token peek(std::size_t offset = 0) const
    {
        const std::size_t index = at_ + offset;
        if (index < toks_.size()) {
            return toks_[index];
        }
        Token end;
        end.line = toks_.empty() ? 1 : toks_.back().line;
        return end;
    }

    Token take(Token::Kind kind, const char* value = nullptr)
    {
        const Token tok = peek();
        if (tok.kind != kind || (value != nullptr && tok.text != value)) {
            const std::string want = value != nullptr              ? value
                                     : kind == Token::Kind::Ident  ? "a word"
                                     : kind == Token::Kind::String ? "string"
                                     : kind == Token::Kind::Number ? "number"
                                     : kind == Token::Kind::Sym    ? "sym"
                                                                   : "end";
            throw EqfError(lineText(tok.line) + ": expected " + want + ", found " + tok.Shown());
        }
        ++at_;
        return tok;
    }

    bool isSym(const char* value) const
    {
        const Token tok = peek();
        return tok.kind == Token::Kind::Sym && tok.text == value;
    }

    EqfCall expr()
    {
        EqfCall call;
        call.name = take(Token::Kind::Ident).text;
        if (call.name == "goto") {
            call.name = "setstate";
            call.args.emplace_back(take(Token::Kind::Ident).text);
            return call;
        }
        take(Token::Kind::Sym, "(");
        if (!isSym(")")) {
            for (;;) {
                const Token tok = peek();
                if (tok.kind == Token::Kind::String) {
                    call.args.emplace_back(tok.text);
                } else if (tok.kind == Token::Kind::Number) {
                    call.args.emplace_back(tok.number);
                } else {
                    throw EqfError(lineText(tok.line) + ": an argument must be a string or a number, found " +
                                   tok.Shown());
                }
                ++at_;
                if (isSym(",")) {
                    ++at_;
                    continue;
                }
                break;
            }
        }
        take(Token::Kind::Sym, ")");
        return call;
    }

    void main(EqfQuest& quest)
    {
        take(Token::Kind::Sym, "{");
        std::set<std::string> seen;
        while (!isSym("}")) {
            if (isSym(";")) {
                ++at_;
                continue;
            }
            const std::string key = take(Token::Kind::Ident).text;
            if (!seen.insert(key).second) {
                throw EqfError(key + " is given twice");
            }
            if (key == "questname") {
                quest.name = take(Token::Kind::String).text;
            } else if (key == "version") {
                const std::int64_t major = take(Token::Kind::Number).number;
                std::int64_t minor = 0;
                if (isSym(".")) {
                    ++at_;
                    minor = take(Token::Kind::Number).number;
                }
                quest.version = std::pair{major, minor};
            } else if (key == "hidden") {
                quest.hidden = true;
            } else if (key == "hidden_end") {
                quest.hiddenEnd = true;
            } else if (key == "disabled") {
                quest.disabled = true;
            } else {
                throw EqfError("unknown main key " + key);
            }
        }
        if (quest.hidden && quest.hiddenEnd) {
            throw EqfError("hidden and hidden_end together");
        }
        take(Token::Kind::Sym, "}");
    }

    EqfState state(const std::string& name)
    {
        EqfState state;
        state.name = name;
        take(Token::Kind::Sym, "{");
        while (!isSym("}")) {
            if (isSym(";")) {
                ++at_;
                continue;
            }
            const std::string word = take(Token::Kind::Ident).text;
            if (word == "desc") {
                if (state.desc) {
                    throw EqfError("state " + name + ": desc is given twice");
                }
                state.desc = take(Token::Kind::String).text;
            } else if (word == "action" || word == "else") {
                state.entries.push_back(EqfEntry{word, expr(), std::nullopt});
            } else if (word == "rule" || word == "goal" || word == "if" || word == "elseif" || word == "elif") {
                EqfCall condition = expr();
                EqfCall action = expr();
                state.entries.push_back(EqfEntry{word == "elif" ? "elseif" : word, std::move(condition), action});
            } else {
                throw EqfError("state " + name + ": unknown word " + Quoted(word));
            }
        }
        take(Token::Kind::Sym, "}");
        return state;
    }

    std::vector<Token> toks_;
    std::size_t at_ = 0;
};

} // namespace

const EqfState* EqfQuest::State(const std::string& wanted) const
{
    for (const EqfState& state : states) {
        if (state.name == wanted) {
            return &state;
        }
    }
    return nullptr;
}

EqfQuest ParseEqf(const std::string& text)
{
    return Parser(text).Parse();
}

std::string Quoted(const std::string& text)
{
    std::string out = "\"";
    for (const char c : text) {
        const auto b = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (b < 0x20 || (b >= 0x7f && b < 0xa0)) {
            char hex[8];
            std::snprintf(hex, sizeof hex, "\\x%02X", static_cast<unsigned>(b));
            out += hex;
        } else {
            out += c;
        }
    }
    return out + "\"";
}

} // namespace verity::tools::world
