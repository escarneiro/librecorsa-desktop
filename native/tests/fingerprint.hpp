#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <limits>
#include <numbers>
#include <string>

/// The inputs and the hashing of tools/fingerprint.ts, done the same way

struct Reference {
    const char* name;
    std::uint32_t a;
    std::uint32_t b;
};

class Inputs {
public:
    double at(std::uint32_t i) {
        const std::uint32_t hi = next();
        const std::uint32_t lo = next();
        if (i % 16 == 15)
            return special(hi);
        if (i % 4 == 0)
            return fromWords(hi, lo);
        if (i % 4 == 1)
            return fromWords((hi & 0x800fffffu) | ((983u + ((hi >> 20) & 63u)) << 20), lo);
        const double unit = hi / 4294967296.0 - 0.5;
        return i % 4 == 2 ? unit * 20.0 : unit * 2.0;
    }
    double within(double low, double high) {
        const std::uint32_t hi = next();
        next();
        return low + (hi / 4294967296.0) * (high - low);
    }
    double around(double low, double high) {
        const std::uint32_t hi = next();
        const std::uint32_t lo = next();
        return lo % 64 == 0 ? special(hi) : low + (hi / 4294967296.0) * (high - low);
    }

private:
    static double special(std::uint32_t pick) {
        constexpr double pi = std::numbers::pi;
        constexpr double inf = std::numeric_limits<double>::infinity();
        constexpr double nan = std::numeric_limits<double>::quiet_NaN();
        constexpr double biggest = std::numeric_limits<double>::max();
        constexpr double values[] = {0.0,    -0.0,    1.0,  -1.0,     0.5,     -0.5,    2.0,      -2.0,
                                     inf,    -inf,    nan,  5e-324,   -5e-324, biggest, -biggest, pi,
                                     pi / 2, -pi / 4, 1e22, 709.7827, -745.14, 3.0,     10.0,     0.1};
        return values[pick % std::size(values)];
    }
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

class Fingerprint {
public:
    void add(double value) {
        const std::uint64_t bits =
            std::isnan(value) ? 0x7ff8000000000000u : std::bit_cast<std::uint64_t>(value);
        for (const std::uint32_t word :
             {static_cast<std::uint32_t>(bits >> 32), static_cast<std::uint32_t>(bits)}) {
            a_ = (a_ ^ word) * 0x01000193u;
            a_ ^= a_ >> 15;
            b_ = (b_ ^ word) * 0x5bd1e995u;
            b_ ^= b_ >> 13;
        }
    }
    /// As the tools write it where they keep many
    std::string text() const {
        char out[24];
        const int length = std::snprintf(out, sizeof out, "%x.%x", a_, b_);
        return {out, static_cast<std::size_t>(length)};
    }
    bool matches(const Reference& r) const { return a_ == r.a && b_ == r.b; }

private:
    std::uint32_t a_ = 0x811c9dc5u;
    std::uint32_t b_ = 0x1234567u;
};
