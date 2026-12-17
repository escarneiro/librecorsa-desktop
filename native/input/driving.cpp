#include "input/driving.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

namespace {

/// Of the right stick, for its pedals: past this short of the stop, the pedal is full
constexpr double kStickPedalOuter = 0.05;
/// How far ahead the slip is guessed from how it changes (s)
constexpr double kSlipAhead = 0.045;
/// How quickly the key pedal's share changes, each second, for each unit of slip below the peak; three times
/// as quickly above it
constexpr double kShareRate = 10.0;
// The player takes the car back from the autopilot with these
constexpr double kTakeOverPedal = 0.15;
constexpr double kTakeOverStick = 0.3;

double lerp(double a, double b, double t) {
    return a + (b - a) * t;
}

/// The web version's `value || otherwise`
double given(double value, double otherwise) {
    return value != 0.0 && !std::isnan(value) ? value : otherwise;
}

/// One pedal from the right stick: up is -1
double stickPedal(double axis, double sign, double deadzone) {
    return js::max(0.0, sign * shapeStick(axis, deadzone, kStickPedalOuter, 1.0));
}

} // namespace

double shapeStick(double x, double deadzone, double outer, double linearity) {
    const double a = std::abs(x);
    if (!(a > deadzone))
        return 0.0;
    const double u = js::min(1.0, (a - deadzone) / js::max(0.01, 1.0 - deadzone - outer));
    return js::sign(x) * js::pow(u, linearity);
}

double rampKeyPedal(double value, double target, double seconds, double rise, double fall) {
    const double step = seconds / (target > value ? rise : fall);
    return value + js::max(-step, js::min(step, target - value));
}

/// Only follows the tyres while the key is held. Let go, it holds while the pedal comes back up, and is 1
/// again once the pedal is.
double KeyPedalHelp::Pedal::update(bool held, double pedal, double slip, double least, double seconds) {
    if (!held) {
        before = std::numeric_limits<double>::quiet_NaN();
        if (pedal <= 0.0)
            scale = 1.0;
        return scale;
    }
    const double rate = std::isfinite(before) && seconds > 0.0 ? (slip - before) / seconds : 0.0;
    before = slip;
    const double ahead = clamp(slip + kSlipAhead * rate, 0.0, 2.0);
    const double drive = ahead < 1.0 ? 1.0 - ahead : 3.0 * (1.0 - ahead);
    scale = clamp(scale + seconds * kShareRate * drive, least, 1.0);
    return scale;
}

void KeyPedalHelp::Pedal::reset() {
    scale = 1.0;
    before = std::numeric_limits<double>::quiet_NaN();
}

double KeyPedalHelp::brake(bool held, double pedal, double slip, double seconds, bool active, double strength) {
    if (!active) {
        brake_.reset();
        return 1.0;
    }
    const double s = clamp(strength, 0.0, 1.0);
    return brake_.update(held, pedal, slip + brakeSlipMargin(s), lerp(0.5, 0.1, s), seconds);
}

double KeyPedalHelp::throttle(bool held, double pedal, double slip, double speed, double seconds, bool active,
                              double strength) {
    if (!active) {
        throttle_.reset();
        return 1.0;
    }
    const double s = clamp(strength, 0.0, 1.0);
    const double kmh = speed * 3.6;
    const double least = js::min(0.9, lerp(0.6, 0.8, clamp((kmh - 40.0) / 120.0, 0.0, 1.0)) - (s - 0.5) * 0.25);
    return throttle_.update(held, pedal, slip - throttleSlipAllowance(kmh, s), least, seconds);
}

void KeyPedalHelp::reset() {
    brake_.reset();
    throttle_.reset();
}

SteeringAssistSettings assistSettings(const PadTuning& pad, const KeyTuning& keys) {
    return steeringAssistSettings(pad.assist, pad.steeringRate, keys.assist, keys.steerRise, keys.steerReturn);
}

DrivingControls::Frame DrivingControls::frame(const HeldKeys& held, const KeyPresses& pressed,
                                              const std::optional<PadReading>& gamepad, const DriveState& car,
                                              double seconds) {
    Frame out;
    PlayerInput& input = out.input;

    // The gamepad: each pedal through its curve, the stick through its dead zones and curve
    double padThrottle = 0.0;
    double padBrake = 0.0;
    std::optional<double> stick;
    if (gamepad) {
        const bool onStick = pad.pedals == PadPedals::RightStick;
        const double throttle =
            onStick ? stickPedal(gamepad->rightY, -1.0, pad.pedalDeadzone) : gamepad->rightTrigger;
        const double brake = onStick ? stickPedal(gamepad->rightY, 1.0, pad.pedalDeadzone) : gamepad->leftTrigger;
        padThrottle = js::pow(throttle, pad.throttleGamma);
        padBrake = js::pow(brake, pad.brakeGamma);
        stick = shapeStick(gamepad->stickX, pad.deadzone, pad.outerDeadzone, pad.linearity);
    }

    // The keys: ramped pedals, eased back past the tyres' grip when the car's own aid is off
    const double throttleTarget = held.throttle ? 1.0 : held.halfThrottle ? keys.halfThrottle : 0.0;
    keyThrottle_ = rampKeyPedal(keyThrottle_, throttleTarget, seconds, given(keys.throttleRise, 0.25), kKeyThrottleFall);
    const double brakeTarget = held.brake ? 1.0 : held.halfBrake ? keys.halfBrake : 0.0;
    keyBrake_ = rampKeyPedal(keyBrake_, brakeTarget, seconds, given(keys.brakeRise, 0.17), kKeyBrakeFall);
    const CarSlip slip = carSlip(car.slips);
    const double brakeShare = help_.brake(brakeTarget > 0.0, keyBrake_, slip.all, seconds,
                                          keys.brakeHelp && car.aids.abs == 0, keys.helpStrength);
    const double throttleShare =
        help_.throttle(throttleTarget > 0.0, keyThrottle_, slip.rear, js::max(0.0, car.place.forwards), seconds,
                       keys.exitHelp && car.aids.traction == 0, keys.helpStrength);

    input.throttle = js::max(keyThrottle_ * throttleShare, padThrottle);
    input.brake = js::max(keyBrake_ * brakeShare, padBrake);
    input.keys = (held.right ? 1.0 : 0.0) - (held.left ? 1.0 : 0.0);
    input.stick = stick;
    // Neither has a clutch until the player gives it one: the car's own works it
    input.hasClutch = false;

    // Gears: keys as pressed, the gamepad's buttons as they go down. Both of its buttons held is neutral, once,
    // when the second goes down.
    const bool padUp = gamepad && gamepad->shiftUp;
    const bool padDown = gamepad && gamepad->shiftDown;
    const bool upNow = padUp && !padUpBefore_;
    const bool downNow = padDown && !padDownBefore_;
    input.shiftUp = pressed.shiftUp || upNow;
    input.shiftDown = pressed.shiftDown || downNow;
    input.neutral = pressed.neutral || (padUp && padDown && (upNow || downNow));
    padUpBefore_ = padUp;
    padDownBefore_ = padDown;

    // The keys take the car back as they go down; the gamepad once its pedals or stick move far enough
    const auto newly = [](bool now, bool before) { return now && !before; };
    const bool keyDown = newly(held.throttle, heldBefore_.throttle) || newly(held.brake, heldBefore_.brake) ||
                         newly(held.left, heldBefore_.left) || newly(held.right, heldBefore_.right) ||
                         newly(held.halfThrottle, heldBefore_.halfThrottle) ||
                         newly(held.halfBrake, heldBefore_.halfBrake);
    heldBefore_ = held;
    out.takesOver = car.autopilot && (keyDown || js::max(padThrottle, padBrake) > kTakeOverPedal ||
                                      std::abs(stick.value_or(0.0)) > kTakeOverStick);
    return out;
}

void DrivingControls::reset() {
    keyThrottle_ = 0.0;
    keyBrake_ = 0.0;
    help_.reset();
}

} // namespace lcd
