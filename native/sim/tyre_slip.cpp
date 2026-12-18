#include "sim/tyre_slip.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

/// The peak's slip sideways over that along the wheel, for splitting a combined slip
constexpr double kSideOverAlong = 1.2;

double mean(double a, double b, double loadA, double loadB) {
    const double load = loadA + loadB;
    return load > 1e-6 ? (a * loadA + b * loadB) / load : 0.5 * (a + b);
}

double mean(const std::array<double, 4>& values, const std::array<double, 4>& loads) {
    const double load = loads[0] + loads[1] + loads[2] + loads[3];
    return load > 1e-6
               ? (values[0] * loads[0] + values[1] * loads[1] + values[2] * loads[2] + values[3] * loads[3]) /
                     load
               : 0.25 * (values[0] + values[1] + values[2] + values[3]);
}

double brakingSlip(const WheelSlip& wheel) {
    const double side = js::tan(wheel.angle) / kSideOverAlong;
    const double size = js::hypot(wheel.ratio, side);
    if (!(size > 1e-9))
        return wheel.combined;
    return (wheel.combined * js::max(0.0, -wheel.ratio)) / size;
}

} // namespace

CarSlip carSlip(const std::array<WheelSlip, 4>& wheels) {
    std::array<double, 4> loads{};
    std::array<double, 4> combined{};
    std::array<double, 4> braking{};
    for (std::size_t i = 0; i < wheels.size(); i++) {
        loads[i] = js::max(0.0, wheels[i].load);
        combined[i] = wheels[i].combined;
        braking[i] = brakingSlip(wheels[i]);
    }
    const auto& [left, right, rearLeft, rearRight] = wheels;
    return {
        .frontAngleDegrees = mean(std::abs(left.angle), std::abs(right.angle), loads[0], loads[1]) *
                             (180.0 / std::numbers::pi),
        .front = mean(left.combined, right.combined, loads[0], loads[1]),
        .rear = mean(rearLeft.combined, rearRight.combined, loads[2], loads[3]),
        .all = mean(combined, loads),
        .braking = mean(braking, loads),
        .frontRatio = js::max(std::abs(left.ratio), std::abs(right.ratio)),
        .frontOnRoad = left.onRoad && right.onRoad,
        .frontGrounded = loads[0] > 1.0 || loads[1] > 1.0,
    };
}

double throttleSlipAllowance(double speedKmh, double strength) {
    return 0.25 + (0.35 - 0.25) * clamp((speedKmh - 40.0) / 120.0, 0.0, 1.0) +
           (0.5 - clamp(strength, 0.0, 1.0)) * 0.4;
}

double brakeSlipMargin(double strength) {
    return -0.05 + (0.35 - -0.05) * clamp(strength, 0.0, 1.0);
}

} // namespace lcd
