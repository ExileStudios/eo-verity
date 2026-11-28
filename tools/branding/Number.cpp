#include "Number.h"

#include <charconv>
#include <cmath>
#include <stdexcept>
#include <system_error>

namespace verity::branding {

namespace {

// `v` in fixed notation with `digits` decimals, correctly rounded (std::to_chars rounds the exact binary value, ties
// to even).
std::string Fixed(double v, int digits)
{
    char buf[400];
    const auto [end, ec] = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, digits);
    if (ec != std::errc()) {
        throw std::runtime_error("a number too large to write");
    }
    return std::string(buf, end);
}

} // namespace

std::string Num(double v)
{
    std::string s = Fixed(v, 1);
    // "12.0" -> "12": the one decimal goes when it is zero
    if (s.size() >= 2 && s.ends_with(".0")) {
        s.resize(s.size() - 2);
    }
    return s == "-0" ? "0" : s;
}

std::string Shortest(double v)
{
    char buf[400];
    const auto [end, ec] = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed);
    if (ec != std::errc()) {
        throw std::runtime_error("a number too large to write");
    }
    std::string s(buf, end);
    if (s.find('.') == std::string::npos) {
        s += ".0";
    }
    return s;
}

double RoundTo(double v, int digits)
{
    const std::string s = Fixed(v, digits);
    double out = 0.0;
    std::from_chars(s.data(), s.data() + s.size(), out);
    return out;
}

long long RoundHalfEven(double v)
{
    double r = std::round(v); // ties away from zero
    if (std::fabs(v - std::trunc(v)) == 0.5) {
        r = 2.0 * std::round(v / 2.0);
    }
    return static_cast<long long>(r);
}

} // namespace verity::branding
