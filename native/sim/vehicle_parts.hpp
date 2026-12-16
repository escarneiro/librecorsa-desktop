#pragma once

#include "sim/vehicle.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

/// What the vehicle's own files share
namespace lcd {

inline constexpr double kGravity = 9.81;
// From degrees, to degrees, and the same for rpm and rad/s
inline constexpr double kRadians = std::numbers::pi / 180.0;
inline constexpr double kDegrees = 180.0 / std::numbers::pi;
inline constexpr double kFromRpm = std::numbers::pi / 30.0;
inline constexpr double kToRpm = 30.0 / std::numbers::pi;
/// Of a tyre rolling nearly flat (m)
inline constexpr double kLeastRadius = 0.1;
/// Of the tread's surface in the temperature that grip depends on, on a brush tyre. The rest is the bulk's.
inline constexpr double kSurfaceShareOfGrip = 0.3;

/// `x`, unless it is 0 or NaN
inline double orElse(double x, double other) {
    return x == 0.0 || std::isnan(x) ? other : x;
}

/// Held within what a driver can do, with 0 for what isn't a number
inline DriverInput checked(DriverInput input) {
    const auto hold = [](double& value, double low) {
        value = std::isfinite(value) ? std::clamp(value, low, 1.0) : 0.0;
    };
    for (double* const value :
         {&input.throttle, &input.brake, &input.clutch, &input.handbrake, &input.ignition})
        hold(*value, 0.0);
    for (double& value : input.brakes)
        hold(value, 0.0);
    hold(input.steer, -1.0);
    if (input.select != 1 && input.select != -1)
        input.select = 0;
    return input;
}

} // namespace lcd
