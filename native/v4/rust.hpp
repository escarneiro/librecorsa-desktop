#pragma once

#include "core/exact_math.hpp"

#include <cmath>

/// Rust's own `f64` ways, where upstream's V4 uses them rather than JavaScript's (`lcd::js`):
/// - `f64::max`, `f64::min`: a NaN on one side gives the other (C's `fmax`, `fmin`);
/// - `f64::clamp`: a NaN stays NaN;
/// - `js::pow` of lc-sim: `det64::powf`, but NaN for a NaN power and for ±1 to an infinite one.
namespace lcd::v4 {

inline double rmax(double a, double b) {
    return std::fmax(a, b);
}
inline double rmin(double a, double b) {
    return std::fmin(a, b);
}
inline double rclamp(double x, double low, double high) {
    return x < low ? low : x > high ? high : x;
}
inline double jsPow(double x, double y) {
    if (std::isnan(y) || (std::isinf(y) && std::fabs(x) == 1.0))
        return NAN;
    return exact::pow(x, y);
}

} // namespace lcd::v4
