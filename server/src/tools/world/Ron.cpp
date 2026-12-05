#include "tools/world/Ron.h"

#include "verity/tools/Text.h"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <set>
#include <string>
#include <system_error>

namespace verity::tools::world {

namespace {

bool identStart(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool identChar(char c)
{
    return identStart(c) || (c >= '0' && c <= '9');
}

bool digit(char c)
{
    return c >= '0' && c <= '9';
}

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    RonValue Document()
    {
        skip();
        if (peek() == '#') {
            fail("the #![enable(...)] extensions are not read");
        }
        RonValue value = Value();
        skip();
        if (at_ < text_.size()) {
            fail("something follows the value");
        }
        return value;
    }

private:
    [[noreturn]] void fail(const std::string& what) const { failAt(line_, column_, what); }

    [[noreturn]] static void failAt(int line, int column, const std::string& what)
    {
        throw RonError("line " + std::to_string(line) + ", column " + std::to_string(column) + ": " + what);
    }

    char peek(std::size_t ahead = 0) const { return at_ + ahead < text_.size() ? text_[at_ + ahead] : '\0'; }
    bool done() const { return at_ >= text_.size(); }

    void advance()
    {
        if (text_[at_] == '\n') {
            ++line_;
            column_ = 1;
        } else {
            ++column_;
        }
        ++at_;
    }

    // Spaces, line breaks and comments.
    void skip()
    {
        while (!done()) {
            const char c = peek();
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                advance();
            } else if (c == '/' && peek(1) == '/') {
                while (!done() && peek() != '\n') {
                    advance();
                }
            } else if (c == '/' && peek(1) == '*') {
                const int line = line_;
                const int column = column_;
                int depth = 0;
                do {
                    if (done()) {
                        failAt(line, column, "a /* comment is not closed");
                    }
                    if (peek() == '/' && peek(1) == '*') {
                        ++depth;
                        advance();
                    } else if (peek() == '*' && peek(1) == '/') {
                        --depth;
                        advance();
                    }
                    advance();
                } while (depth > 0);
            } else {
                return;
            }
        }
    }

    std::string identifier()
    {
        std::string name;
        while (!done() && identChar(peek())) {
            name += peek();
            advance();
        }
        return name;
    }

    RonValue Value()
    {
        RonValue value;
        value.line = line_;
        value.column = column_;
        if (done()) {
            fail("a value is missing: the file ends");
        }
        const char c = peek();
        if (c == '[') {
            list(value);
        } else if (c == '(') {
            structure(value);
        } else if (c == '"') {
            value.kind = RonValue::Kind::String;
            value.text = string();
        } else if (c == '{') {
            fail("a map is not read");
        } else if (c == '\'') {
            fail("a char is not read");
        } else if ((c == 'r' || c == 'b') && (peek(1) == '"' || peek(1) == '#' || (c == 'b' && peek(1) == '\''))) {
            fail("raw and byte strings are not read");
        } else if (identStart(c)) {
            const std::string name = identifier();
            if (name == "true" || name == "false") {
                value.kind = RonValue::Kind::Bool;
                value.boolean = name == "true";
            } else if (name == "Some" || name == "None") {
                failAt(value.line, value.column, "an Option (" + name + ") is not read");
            } else if (name == "inf" || name == "NaN") {
                failAt(value.line, value.column, name + " is not read");
            } else {
                skip();
                if (peek() != '(') {
                    failAt(value.line, value.column,
                           "\"" + name + "\" is not a value (a unit struct or an enum is not read)");
                }
                structure(value);
            }
        } else if (digit(c) || c == '+' || c == '-' || c == '.') {
            numberValue(value);
        } else {
            fail(std::string("'") + c + "' does not start a value");
        }
        return value;
    }

    void list(RonValue& value)
    {
        value.kind = RonValue::Kind::List;
        advance(); // [
        skip();
        while (peek() != ']') {
            value.items.push_back(Value());
            skip();
            if (peek() == ',') {
                advance();
                skip();
            } else if (peek() != ']') {
                fail(done() ? "a list is not closed: the file ends" : "a list's items must be separated by commas");
            }
        }
        advance(); // ]
    }

    void structure(RonValue& value)
    {
        value.kind = RonValue::Kind::Struct;
        advance(); // (
        skip();
        if (peek() == ')') {
            fail("a unit () is not read");
        }
        std::set<std::string> seen;
        while (peek() != ')') {
            const int line = line_;
            const int column = column_;
            if (!identStart(peek())) {
                fail(done() ? "a struct is not closed: the file ends"
                            : "a struct's field must start with its name (a tuple is not read)");
            }
            if (peek() == 'r' && peek(1) == '#') {
                fail("a raw identifier is not read");
            }
            std::string name = identifier();
            skip();
            if (peek() != ':') {
                failAt(line, column, "\"" + name + "\" must be followed by ':' (a tuple is not read)");
            }
            advance();
            skip();
            if (!seen.insert(name).second) {
                failAt(line, column, "the field \"" + name + "\" is given twice");
            }
            RonValue field = Value();
            value.fields.emplace_back(std::move(name), std::move(field));
            skip();
            if (peek() == ',') {
                advance();
                skip();
            } else if (peek() != ')') {
                fail(done() ? "a struct is not closed: the file ends"
                            : "a struct's fields must be separated by commas");
            }
        }
        advance(); // )
    }

    std::string string()
    {
        const int line = line_;
        const int column = column_;
        advance(); // "
        std::string out;
        while (true) {
            if (done()) {
                failAt(line, column, "a string is not closed");
            }
            const char c = peek();
            if (c == '"') {
                advance();
                return out;
            }
            if (c == '\\') {
                advance();
                const char e = peek();
                switch (e) {
                case '"':
                case '\\':
                case '/':
                    out += e;
                    break;
                case 'n':
                    out += '\n';
                    break;
                case 'r':
                    out += '\r';
                    break;
                case 't':
                    out += '\t';
                    break;
                case '0':
                    out += '\0';
                    break;
                default:
                    fail(std::string("the escape \\") + (e == '\0' ? std::string() : std::string(1, e)) +
                         " is not read");
                }
                advance();
                continue;
            }
            out += c;
            advance();
        }
    }

    void numberValue(RonValue& value)
    {
        const std::size_t start = at_;
        if (peek() == '+' || peek() == '-') {
            advance();
        }
        if (identStart(peek())) {
            fail("inf and NaN are not read");
        }
        if (peek() == '0' && (peek(1) == 'x' || peek(1) == 'o' || peek(1) == 'b')) {
            fail("hexadecimal, octal and binary numbers are not read");
        }
        bool isFloat = false;
        std::size_t digits = 0;
        while (digit(peek())) {
            advance();
            ++digits;
        }
        if (peek() == '.') {
            isFloat = true;
            advance();
            while (digit(peek())) {
                advance();
                ++digits;
            }
        }
        if (digits == 0) {
            failAt(value.line, value.column, "a number has no digits");
        }
        if (peek() == 'e' || peek() == 'E') {
            isFloat = true;
            advance();
            if (peek() == '+' || peek() == '-') {
                advance();
            }
            if (!digit(peek())) {
                fail("an exponent has no digits");
            }
            while (digit(peek())) {
                advance();
            }
        }
        if (peek() == '_' || identChar(peek())) {
            fail("digit separators and number suffixes are not read");
        }
        std::string_view token = text_.substr(start, at_ - start);
        if (token.front() == '+') {
            token.remove_prefix(1);
        }
        if (isFloat) {
            // strtod, not std::from_chars: libc++ has the floating-point from_chars only from macOS 26, and the macOS
            // packages run from 13.3. The token holds only a sign, digits, a point and an exponent (read above), and
            // no tool sets a locale, so strtod reads it as from_chars would; ERANGE is its out of range.
            const std::string owned(token);
            char* end = nullptr;
            errno = 0;
            const double parsed = std::strtod(owned.c_str(), &end);
            if (errno == ERANGE || end != owned.c_str() + owned.size() || !std::isfinite(parsed)) {
                failAt(value.line, value.column, "the float " + std::string(token) + " is out of range");
            }
            value.kind = RonValue::Kind::Float;
            value.number = parsed;
            return;
        }
        std::int64_t parsed = 0;
        const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), parsed);
        if (error != std::errc() || end != token.data() + token.size()) {
            failAt(value.line, value.column, "the integer " + std::string(token) + " does not fit in 64 bits");
        }
        value.kind = RonValue::Kind::Integer;
        value.integer = parsed;
    }

    std::string_view text_;
    std::size_t at_ = 0;
    int line_ = 1;
    int column_ = 1;
};

} // namespace

RonValue::RonValue() = default;

const RonValue* RonValue::Field(const std::string& name) const
{
    for (const auto& [key, value] : fields) {
        if (key == name) {
            return &value;
        }
    }
    return nullptr;
}

std::string RonValue::Where() const
{
    return "line " + std::to_string(line) + ", column " + std::to_string(column);
}

RonValue ParseRon(std::string_view text)
{
    if (!IsUtf8(std::string(text))) {
        throw RonError("line 1, column 1: the file is not UTF-8");
    }
    if (text.substr(0, 3) == "\xEF\xBB\xBF") {
        throw RonError("line 1, column 1: the file starts with a byte order mark");
    }
    return Reader(text).Document();
}

const char* RonKindName(RonValue::Kind kind)
{
    switch (kind) {
    case RonValue::Kind::Integer:
        return "an integer";
    case RonValue::Kind::Float:
        return "a float";
    case RonValue::Kind::String:
        return "a string";
    case RonValue::Kind::Bool:
        return "a bool";
    case RonValue::Kind::List:
        return "a list";
    case RonValue::Kind::Struct:
        return "a struct";
    }
    return "a value";
}

} // namespace verity::tools::world
