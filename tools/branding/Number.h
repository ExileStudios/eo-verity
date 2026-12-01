// How the artwork writes its numbers. Every coordinate is rounded to 0.1 for hand-readable SVG; a few attributes
// (an opacity, a badge's scale, the banner's gradient) keep the shortest form of their value instead.
#pragma once

#include <string>

namespace verity::branding {

// `v` rounded to one decimal, ties to even on its exact binary value, with no trailing ".0": 0.25 is "0.2", 0.75
// "0.8", 99.95 "100" (99.95 is just above), 12.0 "12", 0.5 "0.5" (never ".5"); a value that rounds to zero is "0",
// never "-0".
std::string Num(double v);

// The shortest decimal that reads back as `v`, always with a fraction: 0.55, 600.0, 1198.5. Plain digits only, for
// values from 1e-4 to 1e16, which is all the artwork uses.
std::string Shortest(double v);

// `v` rounded to `digits` decimals (ties to even on its exact binary value), as the nearest double.
double RoundTo(double v, int digits);

// The double a decimal ('-', digits, '.' and a fraction) spells, correctly rounded; 0 when `text` starts with none.
// std::from_chars, except on libc++ (macOS), which reads no floating point with it before LLVM 20: strtod there, in
// the C locale the tools never change, which rounds the same.
double ReadDecimal(const std::string& text);

// `v` rounded to a whole number, ties to even: 2.5 is 2, 3.5 is 4.
long long RoundHalfEven(double v);

} // namespace verity::branding
