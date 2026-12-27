#include "core/js_text.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace lcd::js {

std::string text(double x) {
    if (std::isnan(x))
        return "NaN";
    if (std::isinf(x))
        return x > 0 ? "Infinity" : "-Infinity";
    if (x == 0.0)
        return "0";
    const std::string sign = x < 0 ? "-" : "";
    // The shortest digits that read back as |x| (as V8 finds them), and where the point goes
    std::array<char, 64> buffer{};
    const auto [end, error] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), std::abs(x),
                                            std::chars_format::scientific);
    if (error != std::errc())
        throw std::logic_error("js::text: no room");
    const std::string scientific(buffer.data(), end);
    const std::size_t e = scientific.find('e');
    std::string digits;
    for (std::size_t i = 0; i < e; i++)
        if (scientific[i] != '.')
            digits += scientific[i];
    // ECMA-262 Number::toString: digits d1..dk, and n with the value d1.d2..dk × 10^(n-1)
    const int k = static_cast<int>(digits.size());
    const int n = std::stoi(scientific.substr(e + 1)) + 1;
    if (k <= n && n <= 21)
        return sign + digits + std::string(static_cast<std::size_t>(n - k), '0');
    if (0 < n && n <= 21)
        return sign + digits.substr(0, static_cast<std::size_t>(n)) + "." + digits.substr(static_cast<std::size_t>(n));
    if (-6 < n && n <= 0)
        return sign + "0." + std::string(static_cast<std::size_t>(-n), '0') + digits;
    const std::string exponent = (n - 1 < 0 ? "-" : "+") + std::to_string(std::abs(n - 1));
    if (k == 1)
        return sign + digits + "e" + exponent;
    return sign + digits.substr(0, 1) + "." + digits.substr(1) + "e" + exponent;
}

std::string toFixed(double x, int digits) {
    if (digits < 0 || digits > 100)
        throw std::range_error("toFixed() digits argument must be between 0 and 100");
    if (std::isnan(x))
        return "NaN";
    if (std::abs(x) >= 1e21)
        return text(x);
    // Its exact decimal value (a double below 1e21 has at most 1074 decimals, all of which printf writes), then
    // rounded by hand: up when the next digit is 5 or more, so a tie goes to the larger
    std::vector<char> exact(1200);
    const int written = std::snprintf(exact.data(), exact.size(), "%.1080f", std::abs(x));
    if (written < 0 || static_cast<std::size_t>(written) >= exact.size())
        throw std::logic_error("js::toFixed: no room");
    std::string all(exact.data(), static_cast<std::size_t>(written));
    const std::size_t point = all.find('.');
    std::string kept = all.substr(0, point) + all.substr(point + 1, static_cast<std::size_t>(digits));
    if (all[point + 1 + static_cast<std::size_t>(digits)] >= '5') {
        std::size_t i = kept.size();
        while (i > 0) {
            i--;
            if (kept[i] == '9') {
                kept[i] = '0';
            } else {
                kept[i]++;
                break;
            }
            if (i == 0)
                kept.insert(kept.begin(), '1');
        }
    }
    const std::size_t whole = kept.size() - static_cast<std::size_t>(digits);
    std::string out = kept.substr(0, whole);
    if (digits > 0)
        out += "." + kept.substr(whole);
    // A negative number keeps its sign even when it rounds to nothing; -0 does not (it is not below 0)
    return (x < 0 ? "-" : "") + out;
}

double fixed(double x, int digits) {
    if (!std::isfinite(x))
        return x;
    const std::string written = toFixed(x, digits);
    double out = 0.0;
    std::from_chars(written.data(), written.data() + written.size(), out);
    // "-0.000" reads as -0, which Number() keeps too
    return out;
}

std::string padStart(const std::string& s, std::size_t length, char fill) {
    return s.size() >= length ? s : std::string(length - s.size(), fill) + s;
}

} // namespace lcd::js
