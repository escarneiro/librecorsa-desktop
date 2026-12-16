#include "sim/suspension_flex.hpp"

#include "core/jsmath.hpp"

#include <numbers>

namespace lcd {

namespace {

/// s
constexpr double kSettling = 0.015;

double radiansPerNewton(double degreesPerKilonewton) {
    return (degreesPerKilonewton * (std::numbers::pi / 180.0)) / 1000.0;
}

} // namespace

SuspensionFlex suspensionFlex(double camber, double toeSideways, double toeAlong, bool front) {
    return {.camber = radiansPerNewton(camber),
            .toeSideways = front ? 0.0 : radiansPerNewton(toeSideways),
            .toeAlong = front ? 0.0 : radiansPerNewton(toeAlong)};
}

void stepFlex(FlexedWheel& wheel, const SuspensionFlex& flex, bool left, double along, double sideways,
              double step) {
    const double share = js::min(1.0, step / kSettling);
    if (flex.camber != 0.0)
        wheel.camber += (-flex.camber * sideways - wheel.camber) * share;
    if (flex.toeSideways != 0.0 || flex.toeAlong != 0.0) {
        const double steer = flex.toeSideways * sideways + (left ? -1.0 : 1.0) * (flex.toeAlong * along);
        wheel.steer += (steer - wheel.steer) * share;
    }
}

} // namespace lcd
