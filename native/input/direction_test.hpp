#pragma once

#include <algorithm>

namespace lcd {

constexpr double kTestPullSeconds = 1.0;
constexpr double kTestGapSeconds = 0.3;
constexpr double kTestForce = 0.25;
constexpr double kDirectionTestSeconds = 2.0 * kTestPullSeconds + kTestGapSeconds;

/// A gentle pull to the right, then one to the left: the web version's test (wheel-ffb.ts,
/// directionTestForce)
/// @param t seconds since the start
/// @returns the force, + to the right. 0 before the start and after the end.
inline double directionTestForce(double t) {
    const auto smoothStep = [](double from, double to, double x) {
        const double u = std::clamp((x - from) / (to - from), 0.0, 1.0);
        return u * u * (3.0 - 2.0 * u);
    };
    const auto pull = [&](double x) { return smoothStep(0.0, 0.2, x) * (1.0 - smoothStep(0.8, 1.0, x)); };
    const double left = kTestPullSeconds + kTestGapSeconds;
    if (t < 0.0 || t >= kDirectionTestSeconds)
        return 0.0;
    if (t < kTestPullSeconds)
        return kTestForce * pull(t / kTestPullSeconds);
    return t < left ? 0.0 : -kTestForce * pull((t - left) / kTestPullSeconds);
}

} // namespace lcd
