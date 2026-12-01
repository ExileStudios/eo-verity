#include <compat/SysUtils.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>

namespace Sysutils {

namespace {

constexpr std::uint32_t kDecimalLimit = 0x7FFFFFFFU / 10U;
constexpr std::uint32_t kHexLimit = 0x0FFFFFFFU;
constexpr int kHexDigitBase = 10;
constexpr unsigned kHexShift = 4;

AnsiString fromStd(const std::string& s)
{
    return AnsiString(std::string_view(s));
}

// Windows-1252 (the "ANSI" code page of an English Windows): the letters outside ASCII that CharLower and
// CharUpper map. 0xD7 (multiplication sign) and 0xF7 (division sign) are not letters; 0xDF (sharp s) has no upper
// case in one byte; 0xFF (y diaeresis) maps to 0x9F.
unsigned char ansiLower(unsigned char c)
{
    if (c >= 'A' && c <= 'Z') {
        return static_cast<unsigned char>(c + ('a' - 'A'));
    }
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) {
        return static_cast<unsigned char>(c + 0x20);
    }
    switch (c) {
    case 0x8A:
        return 0x9A;
    case 0x8C:
        return 0x9C;
    case 0x8E:
        return 0x9E;
    case 0x9F:
        return 0xFF;
    default:
        return c;
    }
}

unsigned char ansiUpper(unsigned char c)
{
    if (c >= 'a' && c <= 'z') {
        return static_cast<unsigned char>(c - ('a' - 'A'));
    }
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) {
        return static_cast<unsigned char>(c - 0x20);
    }
    switch (c) {
    case 0x9A:
        return 0x8A;
    case 0x9C:
        return 0x8C;
    case 0x9E:
        return 0x8E;
    case 0xFF:
        return 0x9F;
    default:
        return c;
    }
}

template <typename Fn> AnsiString mapBytes(const AnsiString& s, Fn fn)
{
    std::string out(s.view());
    for (char& ch : out) {
        ch = static_cast<char>(fn(static_cast<unsigned char>(ch)));
    }
    return fromStd(out);
}

} // namespace

// FmtStr('%d'): plain signed decimal.
AnsiString IntToStr(int value)
{
    return AnsiString(value);
}
AnsiString IntToStr(long long value)
{
    return AnsiString(value);
}
AnsiString IntToStr(unsigned int value)
{
    return AnsiString(static_cast<int>(value));
}
AnsiString IntToStr(unsigned long value)
{
    return AnsiString(static_cast<int>(static_cast<std::uint32_t>(value)));
}

AnsiString IntToStr(long value)
{
    return AnsiString(static_cast<int>(static_cast<std::int32_t>(value)));
}

// FmtStr('%.*x'): upper case, at least `digits` digits, the 32-bit pattern of a negative value.
AnsiString IntToHex(int value, int digits)
{
    char buf[32]; // NOLINT(cppcoreguidelines-avoid-c-arrays)
    const int n = std::snprintf(buf, sizeof buf, "%.*X", std::max(digits, 0), static_cast<unsigned int>(value));
    return AnsiString(buf, static_cast<unsigned int>(n));
}

AnsiString IntToHex(long long value, int digits)
{
    char buf[48]; // NOLINT(cppcoreguidelines-avoid-c-arrays)
    const int n = std::snprintf(buf, sizeof buf, "%.*llX", std::max(digits, 0), static_cast<unsigned long long>(value));
    return AnsiString(buf, static_cast<unsigned int>(n));
}

// System._ValLong, step for step. The text ends at the first NUL, as with the PChar the assembly walks.
int ValLong(const AnsiString& s, int& code)
{
    const char* const start = s.c_str();
    if (s.IsEmpty()) {
        code = 1;
        return 0;
    }
    const char* p = start;
    auto fail = [&](const char* at) {
        code = static_cast<int>(at - start);
        return 0;
    };
    std::uint32_t value = 0;
    unsigned char ch = 0;
    do {
        ch = static_cast<unsigned char>(*p++);
    } while (ch == ' ');
    bool negative = false;
    bool hex = false;
    if (ch == '-' || ch == '+') {
        negative = ch == '-';
        ch = static_cast<unsigned char>(*p++);
        if (ch == 0) {
            return fail(p);
        }
    } else if (ch == '$' || ch == 'x' || ch == 'X') {
        hex = true;
    } else if (ch == '0') {
        ch = static_cast<unsigned char>(*p++);
        if (ch == 'x' || ch == 'X') {
            hex = true;
        } else if (ch == 0) {
            code = 0;
            return 0;
        }
    } else if (ch == 0) {
        return fail(p);
    }
    if (hex) {
        ch = static_cast<unsigned char>(*p++);
        if (ch == 0) {
            return fail(p + 1);
        }
        while (ch != 0) {
            unsigned char c = ch;
            if (c >= 'a') {
                c = static_cast<unsigned char>(c - ('a' - 'A'));
            }
            int digit = c - '0';
            if (digit < 0 || digit > 9) {
                digit = c - 'A';
                if (digit < 0 || digit > 5) {
                    return fail(p);
                }
                digit += kHexDigitBase;
            }
            if (value > kHexLimit) {
                return fail(p);
            }
            value = (value << kHexShift) + static_cast<std::uint32_t>(digit);
            ch = static_cast<unsigned char>(*p++);
        }
        code = 0;
        return static_cast<int>(value); // any 32-bit pattern; the RTL takes no sign before hex digits
    }
    while (ch != 0) {
        const int digit = ch - '0';
        if (digit < 0 || digit > 9) {
            return fail(p);
        }
        if (value > kDecimalLimit) {
            return fail(p);
        }
        value = value * 10U + static_cast<std::uint32_t>(digit);
        ch = static_cast<unsigned char>(*p++);
    }
    if (negative) {
        if (value > 0x80000000U) {
            return fail(p);
        }
        code = 0;
        return static_cast<int>(0U - value);
    }
    if (value > 0x7FFFFFFFU) {
        return fail(p);
    }
    code = 0;
    return static_cast<int>(value);
}

int StrToInt(const AnsiString& s)
{
    int code = 0;
    const int result = ValLong(s, code);
    if (code != 0) {
        std::string msg = "'" + s.str() + "' is not a valid integer value";
        throw EConvertError(AnsiString(std::string_view(msg)));
    }
    return result;
}

int StrToIntDef(const AnsiString& s, int defaultValue)
{
    int code = 0;
    const int result = ValLong(s, code);
    return code != 0 ? defaultValue : result;
}

AnsiString LowerCase(const AnsiString& s)
{
    return mapBytes(
        s, [](unsigned char c) { return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + ('a' - 'A')) : c; });
}

AnsiString UpperCase(const AnsiString& s)
{
    return mapBytes(
        s, [](unsigned char c) { return (c >= 'a' && c <= 'z') ? static_cast<unsigned char>(c - ('a' - 'A')) : c; });
}

AnsiString AnsiLowerCase(const AnsiString& s)
{
    return mapBytes(s, ansiLower);
}
AnsiString AnsiUpperCase(const AnsiString& s)
{
    return mapBytes(s, ansiUpper);
}

// CompareString(LOCALE_USER_DEFAULT, ...) on an English Windows, approximated (SEMANTICS.md S-COLLATE):
// "word sort" ignores '-' and '\'' unless the strings are otherwise equal; symbols sort before digits, digits
// before letters; accented Windows-1252 letters sort with their base letter, the accent breaking ties.
namespace {

unsigned char baseLetter(unsigned char c)
{
    c = ansiLower(c);
    if (c >= 0xE0 && c <= 0xE5) {
        return 'a';
    }
    if (c == 0xE7) {
        return 'c';
    }
    if (c >= 0xE8 && c <= 0xEB) {
        return 'e';
    }
    if (c >= 0xEC && c <= 0xEF) {
        return 'i';
    }
    if (c == 0xF1) {
        return 'n';
    }
    if ((c >= 0xF2 && c <= 0xF6) || c == 0xF8) {
        return 'o';
    }
    if (c >= 0xF9 && c <= 0xFC) {
        return 'u';
    }
    if (c == 0xFD || c == 0xFF) {
        return 'y';
    }
    if (c == 0x9A) {
        return 's';
    }
    if (c == 0x9E) {
        return 'z';
    }
    return c;
}

// Primary weight: symbols (by byte) < digits < letters.
constexpr int kDigitBand = 0x100;
constexpr int kLetterBand = 0x200;

int primaryWeight(unsigned char c)
{
    const unsigned char b = baseLetter(c);
    if (b >= '0' && b <= '9') {
        return kDigitBand + b;
    }
    if (b >= 'a' && b <= 'z') {
        return kLetterBand + b;
    }
    return b;
}

int compareWith(const std::string& a, const std::string& b, bool skipWordChars, bool primary)
{
    std::size_t i = 0;
    std::size_t j = 0;
    auto skip = [&](const std::string& s, std::size_t& k) {
        while (skipWordChars && k < s.size() && (s[k] == '-' || s[k] == '\'')) {
            ++k;
        }
    };
    for (;;) {
        skip(a, i);
        skip(b, j);
        if (i == a.size() || j == b.size()) {
            break;
        }
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[j]);
        const int wa = primary ? primaryWeight(ca) : ansiLower(ca);
        const int wb = primary ? primaryWeight(cb) : ansiLower(cb);
        if (wa != wb) {
            return wa < wb ? -1 : 1;
        }
        ++i;
        ++j;
    }
    const bool endA = i == a.size();
    const bool endB = j == b.size();
    if (endA && endB) {
        return 0;
    }
    return endA ? -1 : 1;
}

} // namespace

int AnsiCompareStr(const AnsiString& a, const AnsiString& b)
{
    const int r = AnsiCompareText(a, b);
    if (r != 0) {
        return r;
    }
    const int c = a.str().compare(b.str());
    return c < 0 ? -1 : (c > 0 ? 1 : 0);
}

int AnsiCompareText(const AnsiString& a, const AnsiString& b)
{
    int r = compareWith(a.str(), b.str(), true, true);
    if (r == 0) {
        r = compareWith(a.str(), b.str(), true, false);
    }
    if (r == 0) {
        // Equal but for '-' and the apostrophe: the one with fewer of them first ("coop" before "co-op").
        auto count = [](const std::string& s) {
            return std::count(s.begin(), s.end(), '-') + std::count(s.begin(), s.end(), '\'');
        };
        const auto ca = count(a.str());
        const auto cb = count(b.str());
        r = ca < cb ? -1 : (ca > cb ? 1 : 0);
    }
    return r;
}

AnsiString Trim(const AnsiString& s)
{
    const std::string& d = s.str();
    std::size_t i = 0;
    std::size_t len = d.size();
    while (i < len && static_cast<unsigned char>(d[i]) <= ' ') {
        ++i;
    }
    if (i == len) {
        return {};
    }
    while (static_cast<unsigned char>(d[len - 1]) <= ' ') {
        --len;
    }
    return AnsiString(std::string_view(d).substr(i, len - i));
}

AnsiString TrimLeft(const AnsiString& s)
{
    const std::string& d = s.str();
    std::size_t i = 0;
    while (i < d.size() && static_cast<unsigned char>(d[i]) <= ' ') {
        ++i;
    }
    return AnsiString(std::string_view(d).substr(i));
}

AnsiString TrimRight(const AnsiString& s)
{
    const std::string& d = s.str();
    std::size_t len = d.size();
    while (len > 0 && static_cast<unsigned char>(d[len - 1]) <= ' ') {
        --len;
    }
    return AnsiString(std::string_view(d).substr(0, len));
}

int LastDelimiter(const AnsiString& delimiters, const AnsiString& s)
{
    for (int i = s.Length(); i >= 1; --i) {
        if (delimiters.str().find(s[i]) != std::string::npos) {
            return i;
        }
    }
    return 0;
}

bool IsDelimiter(const AnsiString& delimiters, const AnsiString& s, int index)
{
    if (index <= 0 || index > s.Length()) {
        return false;
    }
    return delimiters.str().find(s[index]) != std::string::npos;
}

// FloatToStrF(ffGeneral, 15, 0): up to 15 significant digits, no trailing zeros, exponent only when needed,
// written "1E20" / "1E-5" (no '+', no leading zeros in the exponent).
AnsiString FloatToStr(double value)
{
    char buf[64]; // NOLINT(cppcoreguidelines-avoid-c-arrays)
    std::snprintf(buf, sizeof buf, "%.15G", value);
    std::string s(buf);
    const auto e = s.find('E');
    if (e != std::string::npos) {
        std::string mant = s.substr(0, e);
        std::string exp = s.substr(e + 1);
        std::string sign;
        if (!exp.empty() && (exp[0] == '+' || exp[0] == '-')) {
            if (exp[0] == '-') {
                sign = "-";
            }
            exp.erase(0, 1);
        }
        exp.erase(0, std::min(exp.find_first_not_of('0'), exp.size() - 1));
        s = mant + "E" + sign + exp;
    }
    return fromStd(s);
}

} // namespace Sysutils
