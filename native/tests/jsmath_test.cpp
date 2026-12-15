#include "core/jsmath.hpp"

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <iterator>
#include <numbers>
#include <string>
#include <string_view>

namespace js = lcd::js;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// Equal to the bit, so that -0 is not 0
bool same(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

struct Reference {
    const char* name;
    std::uint32_t a;
    std::uint32_t b;
};

#include "jsmath_reference.inc"

/// The inputs of tools/jsmath-reference.ts, made the same way
class Inputs {
public:
    double at(std::uint32_t i) {
        constexpr double pi = std::numbers::pi;
        constexpr double biggest = std::numeric_limits<double>::max();
        constexpr double special[] = {0.0,    -0.0,    1.0,  -1.0,     0.5,     -0.5,    2.0,      -2.0,
                                      kInf,   -kInf,   kNaN, 5e-324,   -5e-324, biggest, -biggest, pi,
                                      pi / 2, -pi / 4, 1e22, 709.7827, -745.14, 3.0,     10.0,     0.1};
        const std::uint32_t hi = next();
        const std::uint32_t lo = next();
        if (i % 16 == 15)
            return special[hi % std::size(special)];
        if (i % 4 == 0)
            return fromWords(hi, lo);
        if (i % 4 == 1)
            return fromWords((hi & 0x800fffffu) | ((983u + ((hi >> 20) & 63u)) << 20), lo);
        const double unit = hi / 4294967296.0 - 0.5;
        return i % 4 == 2 ? unit * 20.0 : unit * 2.0;
    }

private:
    static double fromWords(std::uint32_t hi, std::uint32_t lo) {
        return std::bit_cast<double>((std::uint64_t{hi} << 32) | lo);
    }
    std::uint32_t next() {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return state_;
    }
    std::uint32_t state_ = 0x9e3779b9u;
};

double resultAt(std::string_view name, Inputs& in, std::uint32_t i) {
    const double x = in.at(i);
    if (name == "sin")
        return js::sin(x);
    if (name == "cos")
        return js::cos(x);
    if (name == "tan")
        return js::tan(x);
    if (name == "asin")
        return js::asin(x);
    if (name == "acos")
        return js::acos(x);
    if (name == "atan")
        return js::atan(x);
    if (name == "tanh")
        return js::tanh(x);
    if (name == "atanh")
        return js::atanh(x);
    if (name == "exp")
        return js::exp(x);
    if (name == "log")
        return js::log(x);
    if (name == "log2")
        return js::log2(x);
    if (name == "log10")
        return js::log10(x);
    if (name == "round")
        return js::round(x);
    if (name == "sign")
        return js::sign(x);
    if (name == "pow") {
        constexpr double exponents[] = {0.5, 2.0, 1.5, 3.0, -1.0, 0.25, 0.7, 1.7};
        const double y = in.at(i + 1);
        return js::pow(i % 4 == 0 ? x : std::fabs(x), (i & 4u) != 0 ? exponents[(i >> 3) & 7u] : y);
    }
    const double y = in.at(i);
    if (name == "atan2")
        return js::atan2(x, y);
    if (name == "min")
        return js::min(x, y);
    if (name == "max")
        return js::max(x, y);
    if (name == "hypot2")
        return js::hypot(x, y);
    const double z = in.at(i);
    if (name == "hypot3")
        return js::hypot(x, y, z);
    const double w = in.at(i);
    if (name == "hypot4")
        return js::hypot(x, y, z, w);
    FAIL("no such function: ", std::string(name));
    return kNaN;
}

} // namespace

TEST_CASE("every function gives JavaScript's results to the last bit") {
    for (const Reference& r : kReferences) {
#ifndef __GLIBC__
        // The system's own, as in V8: the fingerprint is from a computer with glibc
        if (std::string_view(r.name) == "pow")
            continue;
#endif
        Inputs in;
        std::uint32_t a = 0x811c9dc5u;
        std::uint32_t b = 0x1234567u;
        for (std::uint32_t i = 0; i < kReferenceCount; i++) {
            const double y = resultAt(r.name, in, i);
            const std::uint64_t bits = std::isnan(y) ? 0x7ff8000000000000u : std::bit_cast<std::uint64_t>(y);
            for (const std::uint32_t word :
                 {static_cast<std::uint32_t>(bits >> 32), static_cast<std::uint32_t>(bits)}) {
                a = (a ^ word) * 0x01000193u;
                a ^= a >> 15;
                b = (b ^ word) * 0x5bd1e995u;
                b ^= b >> 13;
            }
        }
        CHECK_MESSAGE((a == r.a && b == r.b), std::string(r.name));
    }
}

TEST_CASE("round takes halves up and keeps the sign of zero") {
    CHECK(same(js::round(2.5), 3.0));
    CHECK(same(js::round(-2.5), -2.0));
    CHECK(same(js::round(-2.6), -3.0));
    CHECK(same(js::round(-0.5), -0.0));
    CHECK(same(js::round(-0.2), -0.0));
    CHECK(same(js::round(-0.0), -0.0));
    // floor(x + 0.5) gets these two wrong: the sum itself rounds up
    CHECK(same(js::round(0.49999999999999994), 0.0));
    CHECK(same(js::round(4503599627370497.0), 4503599627370497.0));
    CHECK(same(js::round(-kInf), -kInf));
    CHECK(std::isnan(js::round(kNaN)));
}

TEST_CASE("sign passes zeros and NaN through") {
    CHECK(same(js::sign(-3.0), -1.0));
    CHECK(same(js::sign(5e-324), 1.0));
    CHECK(same(js::sign(-0.0), -0.0));
    CHECK(std::isnan(js::sign(kNaN)));
}

TEST_CASE("min and max keep NaN and order the zeros") {
    CHECK(std::isnan(js::max(kNaN, 1.0)));
    CHECK(std::isnan(js::max(1.0, kNaN)));
    CHECK(std::isnan(js::min(kNaN, 1.0)));
    CHECK(std::isnan(js::min(1.0, kNaN)));
    CHECK(same(js::max(-0.0, 0.0), 0.0));
    CHECK(same(js::max(0.0, -0.0), 0.0));
    CHECK(same(js::min(-0.0, 0.0), -0.0));
    CHECK(same(js::min(0.0, -0.0), -0.0));
    CHECK(same(js::max(-2.0, 1.0), 1.0));
    CHECK(same(js::min(-2.0, 1.0), -2.0));
}

TEST_CASE("hypot handles zeros, infinities, NaN and large values") {
    CHECK(same(js::hypot(0.0, -0.0), 0.0));
    CHECK(same(js::hypot(-0.0, -0.0, -0.0), 0.0));
    CHECK(same(js::hypot(-0.0, -0.0, -0.0, -0.0), 0.0));
    CHECK(same(js::hypot(kNaN, -kInf), kInf));
    CHECK(same(js::hypot(kNaN, 1.0, kInf), kInf));
    CHECK(same(js::hypot(kNaN, 1.0, kInf, 2.0), kInf));
    CHECK(std::isnan(js::hypot(kNaN, 1.0)));
    CHECK(std::isnan(js::hypot(1.0, 2.0, kNaN)));
    CHECK(std::isnan(js::hypot(0.0, 0.0, kNaN, 0.0)));
    CHECK(js::hypot(-3.0, 4.0) == doctest::Approx(5.0));
    CHECK(js::hypot(2.0, -3.0, 6.0) == doctest::Approx(7.0));
    CHECK(js::hypot(2.0, 4.0, -5.0, 6.0) == doctest::Approx(9.0));
    CHECK(std::isfinite(js::hypot(1e308, 1e308)));
}
