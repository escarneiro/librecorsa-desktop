#pragma once

#include <cmath>
#include <cstddef>
#include <span>

/// Places and samples around a lap, whose end is its start
namespace lcd {

/// `x` within [0, size), also when it is negative
inline double wrap(double x, double size) {
    return std::fmod(std::fmod(x, size) + size, size);
}

/// The short way round: a distance from -size / 2 to size / 2
inline double wrapHalf(double x, double size) {
    return wrap(x + size / 2.0, size) - size / 2.0;
}

/// `i + by` around a ring of `size`
inline std::size_t around(std::size_t i, int by, std::size_t size) {
    const auto n = static_cast<std::ptrdiff_t>(size);
    return static_cast<std::size_t>(((static_cast<std::ptrdiff_t>(i) + by) % n + n) % n);
}

/// Straight between the values at even places round a lap
/// @param s metres along it, not negative
/// @param step between two of them
template <class T, std::size_t E>
double alongRing(std::span<const T, E> values, double s, double step) {
    const std::size_t n = values.size();
    const double place = s / step;
    const double before = std::floor(place);
    const double t = place - before;
    const std::size_t i = around(0, static_cast<int>(before), n);
    const auto a = static_cast<double>(values[i]);
    const auto b = static_cast<double>(values[around(i, 1, n)]);
    return t == 0.0 || a == b ? a : a + (b - a) * t;
}

} // namespace lcd
