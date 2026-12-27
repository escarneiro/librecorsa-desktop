#include "content/json_numbers.hpp"

#include <algorithm>
#include <charconv>
#include <system_error>

namespace lcd {

namespace {

bool isDigit(char c) { return c >= '0' && c <= '9'; }

} // namespace


std::string jsonWithoutInfinities(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    bool inString = false;
    for (std::size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (inString) {
            out += c;
            if (c == '\\' && i + 1 < text.size())
                out += text[++i];
            else if (c == '"')
                inString = false;
            i++;
            continue;
        }
        if (c == '"') {
            inString = true;
            out += c;
            i++;
            continue;
        }
        if (c != '-' && !isDigit(c)) {
            out += c;
            i++;
            continue;
        }
        // A number, as 0.d... times ten to `magnitude + exponent`: d its first digit other than 0
        const std::size_t start = i;
        if (text[i] == '-')
            i++;
        long wholeDigits = 0;
        long leadingZeros = 0;
        bool nonZero = false;
        bool afterPoint = false;
        for (; i < text.size() && (isDigit(text[i]) || text[i] == '.'); i++) {
            const char d = text[i];
            if (d == '.')
                afterPoint = true;
            else if (!afterPoint && (nonZero || d != '0'))
                wholeDigits++;
            else if (afterPoint && !nonZero && d == '0')
                leadingZeros++;
            nonZero = nonZero || (d != '0' && d != '.');
        }
        long exponent = 0;
        if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
            std::size_t e = i + 1;
            const bool negative = e < text.size() && text[e] == '-';
            if (e < text.size() && (text[e] == '-' || text[e] == '+'))
                e++;
            for (; e < text.size() && isDigit(text[e]); e++)
                exponent = std::min(exponent * 10 + (text[e] - '0'), 100000L);
            if (negative)
                exponent = -exponent;
            i = e;
        }
        const std::string number = text.substr(start, i - start);
        const long power = (wholeDigits > 0 ? wholeDigits : -leadingZeros) + exponent;
        // Below 10^308 always a double; 10^309 and up never; between, as it rounds
        bool tooBig = nonZero && power > 309;
        if (nonZero && power == 309) {
            double value = 0.0;
            tooBig = std::from_chars(number.data(), number.data() + number.size(), value).ec == std::errc::result_out_of_range;
        }
        out += tooBig ? "null" : number;
    }
    return out;
}

} // namespace lcd
