#pragma once

#include "core/exact_math.hpp"

#include <cmath>
#include <cstdint>
#include <initializer_list>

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

/// V8's `Math.hypot` as lc-sim's `js::hypot`/`hypot3` compute it: the largest magnitude times the square root
/// of the Kahan-summed squares over it, in the values' order; ∞ beats NaN
inline double jsHypot(std::initializer_list<double> vs) {
    double m = 0.0;
    bool nan = false;
    for (const double v : vs) {
        if (std::isnan(v))
            nan = true;
        else if (std::fabs(v) > m)
            m = std::fabs(v);
    }
    if (m == INFINITY)
        return INFINITY;
    if (nan)
        return NAN;
    if (m == 0.0)
        return 0.0;
    double sum = 0.0;
    double comp = 0.0;
    for (const double v : vs) {
        const double n = std::fabs(v) / m;
        const double summand = n * n - comp;
        const double pre = sum + summand;
        comp = (pre - sum) - summand;
        sum = pre;
    }
    return std::sqrt(sum) * m;
}
inline double jsHypot(double x, double y) {
    return jsHypot({x, y});
}
inline double jsHypot(double x, double y, double z) {
    return jsHypot({x, y, z});
}
/// JavaScript's ToInt32
inline std::int32_t toInt32(double x) {
    if (!std::isfinite(x))
        return 0;
    const double m = std::fmod(std::trunc(x), 4'294'967'296.0);
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(m)));
}
/// lc-sim's `js::finite_or`
inline double finiteOr(double x, double fallback) {
    return std::isfinite(x) ? x : fallback;
}

} // namespace lcd::v4
