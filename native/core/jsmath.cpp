#include "core/jsmath.hpp"

#include <src/base/ieee754.h>

#include <array>

namespace lcd::js {

namespace {

namespace v8math = v8::base::ieee754;

constexpr double kInfinity = std::numeric_limits<double>::infinity();

double squareOfRatio(double x, double largest) {
    return (x / largest) * (x / largest);
}

} // namespace

double sin(double x) {
    return v8math::sin(x);
}
double cos(double x) {
    return v8math::cos(x);
}
double tan(double x) {
    return v8math::tan(x);
}
double asin(double x) {
    return v8math::asin(x);
}
double acos(double x) {
    return v8math::acos(x);
}
double atan(double x) {
    return v8math::atan(x);
}
double atan2(double y, double x) {
    return v8math::atan2(y, x);
}
double tanh(double x) {
    return v8math::tanh(x);
}
double atanh(double x) {
    return v8math::atanh(x);
}
double exp(double x) {
    return v8math::exp(x);
}
double log(double x) {
    return v8math::log(x);
}
double log2(double x) {
    return v8math::log2(x);
}
double log10(double x) {
    return v8math::log10(x);
}
double cbrt(double x) {
    return v8math::cbrt(x);
}

// The special cases of V8's src/numbers/ieee754.cc, where JavaScript or V8's compilers part from std::pow
double pow(double x, double y) {
    if (std::isnan(y))
        return std::numeric_limits<double>::quiet_NaN();
    if (std::isinf(y) && (x == 1.0 || x == -1.0))
        return std::numeric_limits<double>::quiet_NaN();
    if (y == 2.0)
        return x * x;
    // + 0.0 turns -0 into 0
    if (y == 0.5)
        return std::isinf(x) ? kInfinity : std::sqrt(x + 0.0);
    return std::pow(x, y);
}

double hypot(double a, double b) {
    a = std::fabs(a);
    b = std::fabs(b);
    // Infinity wins over NaN
    if (a == kInfinity || b == kInfinity)
        return kInfinity;
    const double largest = max(a, b);
    if (std::isnan(largest) || largest == 0.0)
        return largest;
    return std::sqrt(squareOfRatio(a, largest) + squareOfRatio(b, largest)) * largest;
}

double hypot(double a, double b, double c) {
    a = std::fabs(a);
    b = std::fabs(b);
    c = std::fabs(c);
    if (a == kInfinity || b == kInfinity || c == kInfinity)
        return kInfinity;
    const double largest = max(max(a, b), c);
    if (std::isnan(largest) || largest == 0.0)
        return largest;
    const double a2 = squareOfRatio(a, largest);
    const double b2 = squareOfRatio(b, largest);
    const double compensation = (a2 + b2) - a2 - b2;
    const double c2 = squareOfRatio(c, largest) - compensation;
    return std::sqrt(a2 + b2 + c2) * largest;
}

double hypot(double a, double b, double c, double d) {
    const std::array<double, 4> values{std::fabs(a), std::fabs(b), std::fabs(c), std::fabs(d)};
    double largest = 0.0;
    bool anyNaN = false;
    for (const double v : values) {
        if (std::isnan(v))
            anyNaN = true;
        else if (v > largest)
            largest = v;
    }
    if (largest == kInfinity)
        return kInfinity;
    if (anyNaN)
        return std::numeric_limits<double>::quiet_NaN();
    if (largest == 0.0)
        return 0.0;
    // Kahan summation
    double sum = 0.0;
    double compensation = 0.0;
    for (const double v : values) {
        const double summand = squareOfRatio(v, largest) - compensation;
        const double next = sum + summand;
        compensation = (next - sum) - summand;
        sum = next;
    }
    return std::sqrt(sum) * largest;
}

} // namespace lcd::js
