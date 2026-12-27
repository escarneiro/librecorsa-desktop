#pragma once

#include <cstdint>
#include <string_view>

namespace lcd {

/// Numbers by chance, from 0 to below 1: the same ones each time from the same seed (the web's `seededRng`),
/// so that a race can be driven again
class Dice {
public:
    explicit Dice(std::uint32_t seed = 0) : state_(seed) {}
    double operator()();
    /// Around 0, two thirds of them within 1 (`gaussian`)
    double around();

private:
    std::uint32_t state_;
};

/// A number for a name, to give each driver dice of their own (`hashString`)
std::uint32_t seedOf(std::string_view name);

} // namespace lcd
