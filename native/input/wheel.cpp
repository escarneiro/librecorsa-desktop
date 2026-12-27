#include "input/wheel.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

namespace {

/// The web version's own `clamp` in device-input.ts, in its order
double limit(double v, double lo, double hi) {
    return js::min(hi, js::max(lo, v));
}

/// At the top of its travel, the pedal reads nothing up to this share of it
constexpr double kPedalSlack = 0.02;
/// Too little travel to tell a pedal's ends apart
constexpr double kLeastPedalSpan = 1e-3;
/// A clutch pedal within this share of its whole travel from an end is at that end
constexpr double kClutchAtEnd = 0.05;

/// How far down a pedal is, 0 released to 2 fully down, as the web version's documented pedals measure it
double travel(double raw, const PedalAxis& axis) {
    return 2.0 * (raw - axis.idle) / (axis.full - axis.idle);
}

} // namespace

double carWheelLock(double real, std::optional<double> own) {
    // As `||` takes it: no figure, or 0
    const double car = real != 0.0 && !std::isnan(real) ? real : kCarWheelLock;
    return own && std::isfinite(*own) && *own >= kLeastOwnWheelLock && *own < car ? *own : car;
}

double wheelSteerValue(double raw, const SteeringAxis& axis, double rotation, double deadzone, double carLock) {
    double c = limit((raw - axis.center) * (axis.invert ? -1.0 : 1.0), -1.0, 1.0);
    if (deadzone > 0.0) {
        const double a = std::abs(c);
        c = a <= deadzone ? 0.0 : (js::sign(c) * (a - deadzone)) / (1.0 - deadzone);
    }
    const double lock = carLock > 0.0 ? carLock : kCarWheelLock;
    const double effectiveLock = rotation > 0.0 ? js::min(rotation, lock) : lock;
    return limit((c * rotation) / effectiveLock, -1.0, 1.0);
}

double wheelRimAngle(double raw, const SteeringAxis& axis, double rotation) {
    return (limit((raw - axis.center) * (axis.invert ? -1.0 : 1.0), -1.0, 1.0) * rotation) / 2.0;
}

double pedalValue(double raw, const PedalAxis& axis, double gamma) {
    const double span = axis.full - axis.idle;
    if (std::abs(span) < kLeastPedalSpan)
        return 0.0;
    const double n = limit((raw - axis.idle) / span, 0.0, 1.0);
    const double v = n < kPedalSlack ? 0.0 : (n - kPedalSlack) / (1.0 - kPedalSlack);
    return gamma == 1.0 ? v : js::pow(v, gamma);
}

WheelFrame WheelControls::frame(const WheelReading& wheel, double carLock, double seconds) {
    WheelFrame out;
    const double rotation = wheel.rotation.value_or(tuning.rotation);
    const double target = wheelSteerValue(wheel.steer, wheel.steerAxis, rotation, tuning.deadzone, carLock);
    if (tuning.smoothing > 0.0 && seconds > 0.0)
        smoothed_ += (target - smoothed_) * (1.0 - js::exp(-seconds / tuning.smoothing));
    else
        smoothed_ = target;
    out.steer = smoothed_;
    out.rim = wheelRimAngle(wheel.steer, wheel.steerAxis, rotation);
    out.throttle = pedalValue(wheel.throttle, wheel.throttleAxis, 1.0);
    out.brake = pedalValue(wheel.brake, wheel.brakeAxis, tuning.brakeGamma);

    // The clutch counts once the player uses it, so the car works its own until then. A pedal first seen down
    // may be one turned round in its maker's software, or held: it is left alone.
    if (wheel.clutch && wheel.ownClutch)
        clutchBound_ = true;
    if (wheel.clutch && !clutchBound_ && std::isfinite(*wheel.clutch)) {
        const double down = travel(*wheel.clutch, wheel.clutchAxis);
        if (clutchSeen_ == ClutchSeen::Not) {
            if (down <= 2.0 * kClutchAtEnd)
                clutchSeen_ = ClutchSeen::Released;
            else if (down >= 2.0 - 2.0 * kClutchAtEnd)
                clutchSeen_ = ClutchSeen::PressedFirst;
        } else if (clutchSeen_ == ClutchSeen::Released && down >= 1.0) {
            clutchBound_ = true;
        }
    }
    out.clutchBound = clutchBound_ && wheel.clutch.has_value();
    out.clutch = out.clutchBound ? pedalValue(*wheel.clutch, wheel.clutchAxis, 1.0) : 0.0;
    return out;
}

void WheelControls::reset() {
    smoothed_ = 0.0;
}

} // namespace lcd
