#pragma once

#include <cstdint>

namespace lcd {

/// From 0 up to 1, by chance, but the same row of numbers for the same seed: the web's `mulberry32`
class SeededChance {
public:
    explicit SeededChance(std::uint32_t seed) : state_(seed) {}

    double operator()() {
        state_ += 0x6d2b79f5U;
        std::uint32_t t = state_;
        t = (t ^ (t >> 15U)) * (t | 1U);
        t ^= t + (t ^ (t >> 7U)) * (t | 61U);
        return static_cast<double>(t ^ (t >> 14U)) / 4294967296.0;
    }

private:
    std::uint32_t state_;
};

} // namespace lcd
