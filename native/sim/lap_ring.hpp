#pragma once

#include <cmath>
#include <cstddef>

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

} // namespace lcd
