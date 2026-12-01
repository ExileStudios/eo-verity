#include "verity/tools/Json.h"

#include "verity/tools/Text.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <system_error>

namespace verity::tools {

std::string JsonString(const std::string& given)
{
    static const char* const hex = "0123456789abcdef";
    const std::string text = AsUtf8(given);
    std::string out = "\"";
    for (const char ch : text) {
        const auto u = static_cast<unsigned char>(ch);
        switch (ch) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (u < 0x20) {
                out += "\\u00";
                out += hex[u >> 4U];
                out += hex[u & 0x0FU];
            } else {
                out += ch;
            }
        }
    }
    out += '"';
    return out;
}

// ---- values ------------------------------------------------------------------------------------------------------

JsonValue::JsonValue() = default;

JsonValue JsonValue::Bool(bool b)
{
    JsonValue v;
    v.kind = Kind::Bool;
    v.boolean = b;
    return v;
}

JsonValue JsonValue::Integer(std::int64_t n)
{
    JsonValue v;
    v.kind = Kind::Number;
    v.number = n;
    v.real = static_cast<double>(n);
    v.numberText = std::to_string(n);
    return v;
}

JsonValue JsonValue::BigInteger(const std::string& digits)
{
    const std::size_t first = !digits.empty() && digits[0] == '-' ? 1 : 0;
    if (digits.size() == first || digits.find_first_not_of("0123456789", first) != std::string::npos) {
        throw std::invalid_argument("not a whole number: " + digits);
    }
    JsonValue v;
    v.kind = Kind::Number;
    // a whole number in its plain form: no leading zeros, and no minus on zero
    std::string text = digits.substr(first);
    text.erase(0, std::min(text.find_first_not_of('0'), text.size() - 1));
    v.numberText = (first == 1 && text != "0" ? "-" : "") + text;
    v.real = std::strtod(v.numberText.c_str(), nullptr);
    std::int64_t n = 0;
    const auto [end, ec] = std::from_chars(v.numberText.data(), v.numberText.data() + v.numberText.size(), n);
    v.number = ec == std::errc() && end == v.numberText.data() + v.numberText.size() ? n : 0;
    return v;
}

JsonValue JsonValue::Real(double d)
{
    JsonValue v;
    v.kind = Kind::Number;
    v.integral = false;
    v.real = d;
    return v;
}

JsonValue JsonValue::String(std::string s)
{
    JsonValue v;
    v.kind = Kind::String;
    v.text = std::move(s);
    return v;
}

JsonValue JsonValue::Array()
{
    JsonValue v;
    v.kind = Kind::Array;
    return v;
}

JsonValue JsonValue::Object()
{
    JsonValue v;
    v.kind = Kind::Object;
    return v;
}

const JsonValue* JsonValue::find(const std::string& key) const
{
    if (kind != Kind::Object) {
        return nullptr;
    }
    const auto it =
        std::find_if(members.begin(), members.end(), [&](const auto& member) { return member.first == key; });
    return it == members.end() ? nullptr : &it->second;
}

JsonValue& JsonValue::set(const std::string& key, JsonValue value)
{
    for (auto& [name, member] : members) {
        if (name == key) {
            member = std::move(value);
            return member;
        }
    }
    members.emplace_back(key, std::move(value));
    return members.back().second;
}

JsonValue& JsonValue::push(JsonValue value)
{
    items.push_back(std::move(value));
    return items.back();
}

std::optional<std::uint64_t> JsonValue::asU64() const
{
    if (kind != Kind::Number || !integral || numberText.empty() || numberText[0] == '-') {
        return std::nullopt;
    }
    std::uint64_t n = 0;
    const auto [end, ec] = std::from_chars(numberText.data(), numberText.data() + numberText.size(), n);
    if (ec != std::errc() || end != numberText.data() + numberText.size()) {
        return std::nullopt;
    }
    return n;
}

// ---- reading -----------------------------------------------------------------------------------------------------

namespace {

void appendUtf8(std::string& out, unsigned code)
{
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0U | (code >> 6U));
        out += static_cast<char>(0x80U | (code & 0x3FU));
    } else if (code < 0x10000) {
        out += static_cast<char>(0xE0U | (code >> 12U));
        out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
        out += static_cast<char>(0x80U | (code & 0x3FU));
    } else {
        out += static_cast<char>(0xF0U | (code >> 18U));
        out += static_cast<char>(0x80U | ((code >> 12U) & 0x3FU));
        out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
        out += static_cast<char>(0x80U | (code & 0x3FU));
    }
}

class Parser {
public:
    Parser(const std::string& text, const JsonReading& reading) : s_(text), reading_(reading) {}

    JsonValue document()
    {
        JsonValue v = value(0);
        space();
        if (i_ != s_.size()) {
            fail("text after the value");
        }
        return v;
    }

private:
    [[noreturn]] void fail(const std::string& what) const
    {
        throw JsonError("JSON at byte " + std::to_string(i_) + ": " + what);
    }

    void space()
    {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\r' || s_[i_] == '\n')) {
            ++i_;
        }
    }

    bool word(const char* w)
    {
        std::size_t n = 0;
        while (w[n] != '\0') {
            if (i_ + n >= s_.size() || s_[i_ + n] != w[n]) {
                return false;
            }
            ++n;
        }
        i_ += n;
        return true;
    }

    bool digitAt(std::size_t at) const
    {
        return at < s_.size() && std::isdigit(static_cast<unsigned char>(s_[at])) != 0;
    }

    JsonValue value(int depth)
    {
        // the tools' own files are shallow; the lenient reading allows deeper documents
        if (depth > (reading_.wholeNumbersOnly ? 32 : 512)) {
            fail("nested too deeply");
        }
        space();
        if (i_ >= s_.size()) {
            fail("a value is missing");
        }
        JsonValue v;
        const char c = s_[i_];
        if (c == '{') {
            ++i_;
            v.kind = JsonValue::Kind::Object;
            space();
            if (i_ < s_.size() && s_[i_] == '}') {
                ++i_;
                return v;
            }
            for (;;) {
                space();
                if (i_ >= s_.size() || s_[i_] != '"') {
                    fail("a member name is missing");
                }
                std::string key = string();
                space();
                if (i_ >= s_.size() || s_[i_] != ':') {
                    fail("':' is missing");
                }
                ++i_;
                if (!reading_.repeatedMembers && v.find(key) != nullptr) {
                    fail("the member " + key + " is there twice");
                }
                v.set(key, value(depth + 1)); // a repeated member: the last value, in the first one's place
                space();
                if (i_ < s_.size() && s_[i_] == ',') {
                    ++i_;
                    continue;
                }
                if (i_ < s_.size() && s_[i_] == '}') {
                    ++i_;
                    return v;
                }
                fail("',' or '}' is missing");
            }
        }
        if (c == '[') {
            ++i_;
            v.kind = JsonValue::Kind::Array;
            space();
            if (i_ < s_.size() && s_[i_] == ']') {
                ++i_;
                return v;
            }
            for (;;) {
                v.items.push_back(value(depth + 1));
                space();
                if (i_ < s_.size() && s_[i_] == ',') {
                    ++i_;
                    continue;
                }
                if (i_ < s_.size() && s_[i_] == ']') {
                    ++i_;
                    return v;
                }
                fail("',' or ']' is missing");
            }
        }
        if (c == '"') {
            v.kind = JsonValue::Kind::String;
            v.text = string();
            return v;
        }
        if (word("true")) {
            return JsonValue::Bool(true);
        }
        if (word("false")) {
            return JsonValue::Bool(false);
        }
        if (word("null")) {
            return v;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c)) != 0) {
            return number();
        }
        fail("an unknown value");
    }

    // RFC 8259's number: -? (0 | [1-9][0-9]*) (. [0-9]+)? ([eE] [+-]? [0-9]+)?
    JsonValue number()
    {
        const std::size_t start = i_;
        if (s_[i_] == '-') {
            ++i_;
        }
        if (!digitAt(i_)) {
            fail("a number has no digits");
        }
        if (s_[i_] == '0' && digitAt(i_ + 1)) {
            fail("a number with a leading zero");
        }
        while (digitAt(i_)) {
            ++i_;
        }
        const std::size_t wholeEnd = i_;
        if (i_ < s_.size() && s_[i_] == '.') {
            ++i_;
            if (!digitAt(i_)) {
                fail("a number has no digits after its '.'");
            }
            while (digitAt(i_)) {
                ++i_;
            }
        }
        if (i_ < s_.size() && (s_[i_] == 'e' || s_[i_] == 'E')) {
            ++i_;
            if (i_ < s_.size() && (s_[i_] == '+' || s_[i_] == '-')) {
                ++i_;
            }
            if (!digitAt(i_)) {
                fail("a number has no digits in its exponent");
            }
            while (digitAt(i_)) {
                ++i_;
            }
        }
        const std::string written = s_.substr(start, i_ - start);
        if (i_ == wholeEnd) {
            JsonValue v = JsonValue::BigInteger(written);
            if (reading_.wholeNumbersOnly && v.numberText != "0" && v.number == 0) {
                fail("a number too large");
            }
            return v;
        }
        if (reading_.wholeNumbersOnly) {
            fail("only whole numbers are read");
        }
        // a real past the double range reads as infinity
        return JsonValue::Real(std::strtod(written.c_str(), nullptr));
    }

    unsigned hex4()
    {
        if (i_ + 4 > s_.size()) {
            fail("a short \\u escape");
        }
        unsigned code = 0;
        for (int k = 0; k < 4; ++k) {
            const char h = s_[i_++];
            code <<= 4U;
            if (h >= '0' && h <= '9') {
                code |= static_cast<unsigned>(h - '0');
            } else if (h >= 'a' && h <= 'f') {
                code |= static_cast<unsigned>(h - 'a' + 10);
            } else if (h >= 'A' && h <= 'F') {
                code |= static_cast<unsigned>(h - 'A' + 10);
            } else {
                fail("a bad \\u escape");
            }
        }
        return code;
    }

    std::string string()
    {
        ++i_; // the opening quote
        std::string out;
        while (i_ < s_.size()) {
            const char c = s_[i_++];
            if (c == '"') {
                return out;
            }
            if (static_cast<unsigned char>(c) < 0x20) {
                fail("a control character in a string");
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i_ >= s_.size()) {
                break;
            }
            const char e = s_[i_++];
            switch (e) {
            case '"':
            case '\\':
            case '/':
                out += e;
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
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
            case 'u': {
                unsigned code = hex4();
                if (code >= 0xD800 && code <= 0xDBFF && s_.compare(i_, 2, "\\u") == 0) {
                    // a pair: one character past U+FFFF
                    const std::size_t back = i_;
                    i_ += 2;
                    const unsigned low = hex4();
                    if (low >= 0xDC00 && low <= 0xDFFF) {
                        code = 0x10000 + ((code - 0xD800) << 10U) + (low - 0xDC00);
                    } else {
                        i_ = back;
                    }
                }
                if (code >= 0xD800 && code <= 0xDFFF) {
                    fail("a lone surrogate \\u escape");
                }
                appendUtf8(out, code);
                break;
            }
            default:
                fail("an unknown escape");
            }
        }
        fail("a string is not closed");
    }

    const std::string& s_;
    const JsonReading& reading_;
    std::size_t i_ = 0;
};

// ---- writing -----------------------------------------------------------------------------------------------------

// A double's shortest form: the shortest digits that read back as the same double, with an exponent when the point
// is 4 or more places before the first digit or more than 16 after it, else plain digits with ".0" when they are
// whole.
std::string realText(double d)
{
    if (std::isnan(d)) {
        return "NaN";
    }
    if (std::isinf(d)) {
        return d > 0 ? "Infinity" : "-Infinity";
    }
    if (d == 0) {
        return std::signbit(d) ? "-0.0" : "0.0";
    }
    std::array<char, 64> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), d, std::chars_format::scientific);
    std::string s(buffer.data(), result.ptr); // "-1.2345e+16", "5e-07"
    std::string sign;
    if (s[0] == '-') {
        sign = "-";
        s.erase(0, 1);
    }
    const std::size_t e = s.find('e');
    const int exponent = std::stoi(s.substr(e + 1));
    std::string digits;
    for (std::size_t k = 0; k < e; ++k) {
        if (s[k] != '.') {
            digits += s[k];
        }
    }
    const int point = exponent + 1; // where the point goes, counted from the first digit
    if (point <= -4 || point > 16) {
        std::string out = sign + digits.substr(0, 1);
        if (digits.size() > 1) {
            out += "." + digits.substr(1);
        }
        const std::string power = std::to_string(std::abs(exponent));
        return out + (exponent < 0 ? "e-" : "e+") + (power.size() < 2 ? "0" : "") + power;
    }
    if (point <= 0) {
        return sign + "0." + std::string(static_cast<std::size_t>(-point), '0') + digits;
    }
    const auto at = static_cast<std::size_t>(point);
    if (at >= digits.size()) {
        return sign + digits + std::string(at - digits.size(), '0') + ".0";
    }
    return sign + digits.substr(0, at) + "." + digits.substr(at);
}

// A JSON string literal (quotes, backslashes and control characters escaped): with ensureAscii every character past
// ASCII as \uXXXX, else the UTF-8 as it is
std::string quotedString(const std::string& given, bool ensureAscii)
{
    static const char* const hex = "0123456789abcdef";
    const std::string text = AsUtf8(given);
    std::string out = "\"";
    auto escape = [&](unsigned code) {
        out += "\\u";
        for (int shift = 12; shift >= 0; shift -= 4) {
            out += hex[(code >> static_cast<unsigned>(shift)) & 0x0FU];
        }
    };
    for (std::size_t i = 0; i < text.size();) {
        const auto u = static_cast<unsigned char>(text[i]);
        switch (u) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (u < 0x20 || (ensureAscii && u == 0x7F)) {
                escape(u);
            } else if (u < 0x80 || !ensureAscii) {
                out += text[i];
            } else {
                // one UTF-8 character (AsUtf8 made the text valid)
                const std::size_t length = u >= 0xF0 ? 4 : u >= 0xE0 ? 3 : 2;
                unsigned code = u & (length == 4 ? 0x07U : length == 3 ? 0x0FU : 0x1FU);
                for (std::size_t k = 1; k < length; ++k) {
                    code = (code << 6U) | (static_cast<unsigned char>(text[i + k]) & 0x3FU);
                }
                if (code >= 0x10000) {
                    code -= 0x10000;
                    escape(0xD800 + (code >> 10U));
                    escape(0xDC00 + (code & 0x3FFU));
                } else {
                    escape(code);
                }
                i += length;
                continue;
            }
        }
        ++i;
    }
    out += '"';
    return out;
}

class Writer {
public:
    explicit Writer(const JsonWriting& writing)
        : writing_(writing), item_(writing.item.value_or(writing.indent ? "," : ", "))
    {
    }

    void value(const JsonValue& v, int level)
    {
        switch (v.kind) {
        case JsonValue::Kind::Null:
            out_ += "null";
            return;
        case JsonValue::Kind::Bool:
            out_ += v.boolean ? "true" : "false";
            return;
        case JsonValue::Kind::Number:
            out_ += !v.integral ? realText(v.real) : !v.numberText.empty() ? v.numberText : std::to_string(v.number);
            return;
        case JsonValue::Kind::String:
            out_ += quotedString(v.text, writing_.ensureAscii);
            return;
        case JsonValue::Kind::Array:
            if (v.items.empty()) {
                out_ += "[]";
                return;
            }
            out_ += '[';
            for (std::size_t k = 0; k < v.items.size(); ++k) {
                out_ += k == 0 ? std::string() : item_;
                newline(level + 1);
                value(v.items[k], level + 1);
            }
            newline(level);
            out_ += ']';
            return;
        case JsonValue::Kind::Object: {
            if (v.members.empty()) {
                out_ += "{}";
                return;
            }
            std::vector<const std::pair<std::string, JsonValue>*> members;
            members.reserve(v.members.size());
            for (const auto& member : v.members) {
                members.push_back(&member);
            }
            if (writing_.sortKeys) {
                std::stable_sort(members.begin(), members.end(),
                                 [](const auto* a, const auto* b) { return a->first < b->first; });
            }
            out_ += '{';
            for (std::size_t k = 0; k < members.size(); ++k) {
                out_ += k == 0 ? std::string() : item_;
                newline(level + 1);
                out_ += quotedString(members[k]->first, writing_.ensureAscii) + writing_.key;
                value(members[k]->second, level + 1);
            }
            newline(level);
            out_ += '}';
            return;
        }
        }
    }

    std::string take() { return std::move(out_); }

private:
    void newline(int level)
    {
        if (writing_.indent) {
            out_ += '\n';
            out_.append(static_cast<std::size_t>(std::max(0, *writing_.indent)) * static_cast<std::size_t>(level), ' ');
        }
    }

    const JsonWriting& writing_;
    std::string item_;
    std::string out_;
};

} // namespace

JsonValue ParseJson(const std::string& text, const JsonReading& reading)
{
    return Parser(text, reading).document();
}

std::string WriteJson(const JsonValue& value, const JsonWriting& writing)
{
    Writer writer(writing);
    writer.value(value, 0);
    return writer.take();
}

} // namespace verity::tools
