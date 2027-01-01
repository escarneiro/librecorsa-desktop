#pragma once

// What the tests of physics V4 share: upstream's answers read from native/tests, to the last bit
#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace lcd::v4test {

using Json = nlohmann::json;

inline Json readReference(const char* name) {
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests" / name);
    REQUIRE(in);
    return Json::parse(in);
}

/// A number of the reference, or what JSON has none for as a word
inline double num(const Json& v) {
    if (v.is_string()) {
        const std::string& s = v.get_ref<const std::string&>();
        if (s == "inf")
            return std::numeric_limits<double>::infinity();
        if (s == "-inf")
            return -std::numeric_limits<double>::infinity();
        REQUIRE(s == "nan");
        return std::numeric_limits<double>::quiet_NaN();
    }
    return v.get<double>();
}

inline std::vector<double> nums(const Json& v) {
    std::vector<double> out;
    out.reserve(v.size());
    for (const Json& x : v)
        out.push_back(num(x));
    return out;
}

/// The same to the bit; any NaN is any other
inline bool bits(double expected, double actual) {
    if (std::isnan(expected) && std::isnan(actual))
        return true;
    return std::bit_cast<std::uint64_t>(expected) == std::bit_cast<std::uint64_t>(actual);
}

/// Each of `actual` against `expected`, to the bit: false at the first that differs, with where it is
inline bool sameList(const std::vector<double>& expected, const std::vector<double>& actual,
                     std::size_t& at) {
    if (expected.size() != actual.size()) {
        at = std::min(expected.size(), actual.size());
        return false;
    }
    for (at = 0; at < expected.size(); ++at)
        if (!bits(expected[at], actual[at]))
            return false;
    return true;
}

} // namespace lcd::v4test
