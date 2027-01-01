#pragma once

#include <array>
#include <cstdint>

namespace lcd::net {

/// IEEE 754 half precision: rounded to the nearest, too large to infinity, NaN kept
std::uint16_t toHalf(double value);
double fromHalf(std::uint16_t half);

/// A turn (x, y, z, w) in 32 bits: which part is the largest, and the other three in 10 bits each
std::uint32_t packTurn(const std::array<double, 4>& turn);
std::array<double, 4> unpackTurn(std::uint32_t bits);

} // namespace lcd::net
