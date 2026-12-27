#include "sim/dice.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

double Dice::operator()() {
    state_ += 0x6d2b79f5u;
    std::uint32_t t = state_;
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
}

double Dice::around() {
    const double u = js::max(1e-12, (*this)());
    const double far = std::sqrt(-2.0 * js::log(u));
    return far * js::cos(2.0 * std::numbers::pi * (*this)());
}

std::uint32_t seedOf(std::string_view name) {
    std::uint32_t h = 2166136261u;
    for (const char c : name)
        h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    return h;
}

} // namespace lcd
