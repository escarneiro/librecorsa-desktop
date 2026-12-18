#pragma once

#include <algorithm>
#include <cmath>

namespace lcd {

/// How hard and how suddenly a wheel may pull. Forces go from -1, all the wheel has to the left, to 1, to the
/// right.
struct ForceLimits {
    double force;
    /// How much the force may change in a second
    double perSecond;
};

/// What stands between any force asked for and the wheel
class ForceLimiter {
public:
    /// A force not asked for again within this time is over: whoever asked has stalled. As in the web
    /// version.
    static constexpr double kStaleSeconds = 0.15;

    explicit ForceLimiter(ForceLimits limits) : limits_(limits) {}

    /// @param age seconds since `wanted` was asked for
    /// @param dt seconds since the last step
    /// @returns the force to send now
    double step(double wanted, double age, double dt) {
        const bool usable = std::isfinite(wanted) && age <= kStaleSeconds;
        const double target = usable ? std::clamp(wanted, -limits_.force, limits_.force) : 0.0;
        const double change = limits_.perSecond * dt;
        force_ = std::clamp(target, force_ - change, force_ + change);
        return force_;
    }

private:
    ForceLimits limits_;
    double force_ = 0.0;
};

} // namespace lcd
