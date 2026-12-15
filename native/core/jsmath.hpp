#pragma once

#include <cmath>
#include <limits>

/// JavaScript's Math functions where C++ has none or defines them differently. The physics port calls these,
/// so that it computes what the web version does.
namespace lcd::js {

/// Math.round: halves go up, towards +infinity (std::round takes them away from zero). Keeps the sign of
/// zero.
inline double round(double x) {
    const double up = std::ceil(x);
    return up - 0.5 > x ? up - 1.0 : up;
}

/// Math.sign: -1, 1, or x itself for a zero or NaN
inline double sign(double x) {
    return x > 0.0 ? 1.0 : x < 0.0 ? -1.0 : x;
}

/// Math.max: NaN when either is (std::max and std::fmax lose it), and +0 is above -0
inline double max(double a, double b) {
    if (std::isnan(a) || std::isnan(b))
        return std::numeric_limits<double>::quiet_NaN();
    if (a == b)
        return std::signbit(a) ? b : a;
    return a > b ? a : b;
}

/// Math.min: NaN when either is, and -0 is below +0
inline double min(double a, double b) {
    if (std::isnan(a) || std::isnan(b))
        return std::numeric_limits<double>::quiet_NaN();
    if (a == b)
        return std::signbit(a) ? a : b;
    return a < b ? a : b;
}

// These are V8's own code: the standard library's differ from it in the last bits, and from one system to
// another.
double sin(double x);
double cos(double x);
double tan(double x);
double asin(double x);
double acos(double x);
double atan(double x);
double atan2(double y, double x);
double tanh(double x);
double atanh(double x);
double exp(double x);
double log(double x);
double log2(double x);
double log10(double x);

/// Math.pow and `**`. V8 itself calls the system's pow, so the last bits depend on the system there as well
/// as here.
double pow(double x, double y);

/// Math.hypot. The language leaves its rounding open: these follow the steps of V8 14.6
/// (src/builtins/math.tq), which sums differently for two, three and four values. They don't give what
/// std::hypot does.
double hypot(double a, double b);
double hypot(double a, double b, double c);
double hypot(double a, double b, double c, double d);

} // namespace lcd::js
