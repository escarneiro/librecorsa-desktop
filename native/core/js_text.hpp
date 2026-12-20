#pragma once

#include <string>

/// Numbers as JavaScript writes them, for text the web version shows: the same digits, the same rounding
namespace lcd::js {

/// String(x): the shortest digits that read back as x, in fixed notation from 1e-6 up to 1e21 and with an exponent
/// outside ("1e+21", "5e-7"); "NaN", "Infinity", "-Infinity"; -0 is "0"
std::string text(double x);

/// x.toFixed(digits), digits 0 to 100: x's exact value rounded to that many decimals, a tie going to the larger
/// (printf takes a tie to the even one). From 1e21 up it is String(x). -0.0004 to three is "-0.000", -0 is "0"
std::string toFixed(double x, int digits);

/// Number(x.toFixed(digits)): x rounded to that many decimals, as the nearest double to them
double fixed(double x, int digits);

/// s.padStart(length, fill) for a fill of one character
std::string padStart(const std::string& s, std::size_t length, char fill);

} // namespace lcd::js
