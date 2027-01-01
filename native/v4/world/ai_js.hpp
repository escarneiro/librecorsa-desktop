#pragma once

#include "core/exact_math.hpp"
#include "core/jsmath.hpp"

#include <cmath>
#include <limits>

// lc-ai's own small helpers (`js.rs` and Rust's), where they differ from lc-sim's
namespace lcd::v4 {

/// lc-ai's `js::clamp`: `min(hi, max(lo, v))` (the port's `lcd::clamp` takes the other order, which differs
/// when the bounds cross)
inline double aiClamp(double v, double lo, double hi) {
    return js::min(hi, js::max(lo, v));
}

/// lc-ai's `js::pow`: `Math.pow`'s NaN for a NaN power and for ±1 to an infinite one, else the correctly
/// rounded power
inline double aiPow(double x, double y) {
    if (std::isnan(y) || (std::isinf(y) && std::abs(x) == 1.0))
        return std::numeric_limits<double>::quiet_NaN();
    return exact::pow(x, y);
}

/// Rust's `f64::rem_euclid`
inline double remEuclid(double a, double b) {
    const double r = std::fmod(a, b);
    return r < 0.0 ? r + std::abs(b) : r;
}

} // namespace lcd::v4
