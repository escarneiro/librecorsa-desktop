#include "input/driving.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

namespace {

/// Of the right stick, for its pedals: past this short of the stop, the pedal is full
constexpr double kStickPedalOuter = 0.05;
/// How far ahead the slip is guessed from how it changes (s)
constexpr double kSlipAhead = 0.045;
// How quickly the key pedal's share grows, each second, for each unit of slip below where it eases off, and
// how quickly it falls above it: a held key keeps clear of the tyres' peak
constexpr double kShareRise = 3.0;
constexpr double kShareFall = 28.0;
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

/// One pedal from a stick: up is -1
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
    const double change = (ahead < 1.0 ? kShareRise : kShareFall) * (1.0 - ahead);
    scale = clamp(scale + seconds * change, least, 1.0);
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
    return brake_.update(held, pedal, slip + keyBrakeMargin(s), lerp(0.5, 0.1, s), seconds);
}

double KeyPedalHelp::throttle(bool held, double pedal, double slip, double speed, double seconds, bool active,
                              double strength) {
    if (!active) {
        throttle_.reset();
        return 1.0;
    }
    const double s = clamp(strength, 0.0, 1.0);
    const double kmh = speed * 3.6;
    const double least =
        js::min(0.85, lerp(0.48, 0.72, clamp((kmh - 40.0) / 120.0, 0.0, 1.0)) - (s - 0.5) * 0.25);
    return throttle_.update(held, pedal, slip - keyThrottleAllowance(kmh, s), least, seconds);
}

void KeyPedalHelp::reset() {
    brake_.reset();
    throttle_.reset();
}

SteeringAssistSettings assistSettings(const PadTuning& pad, const KeyTuning& keys) {
    return steeringAssistSettings(pad.assist, pad.steeringRate, keys.assist, keys.steerRise, keys.steerReturn,
                                  keys.steerSensitivity);
}

DrivingControls::Frame DrivingControls::frame(const HeldKeys& held, const KeyPresses& pressed,
                                              const std::optional<PadReading>& gamepad,
                                              const std::optional<WheelReading>& steeringWheel,
                                              const DriveState& car, double seconds) {
    Frame out;
    PlayerInput& input = out.input;

    // A wheel: the rim through its filter onto the car's lock, the pedals through their calibration
    std::optional<WheelFrame> rim;
    if (steeringWheel) {
        rim = wheel.frame(*steeringWheel, wheelLock, seconds);
        out.rim = rim->rim;
    }
    // Or the gamepad: each pedal through its curve, the stick through its dead zones and curve
    double devThrottle = 0.0;
    double devBrake = 0.0;
    std::optional<double> stick;
    if (rim) {
        devThrottle = rim->throttle;
        devBrake = rim->brake;
    } else if (gamepad) {
        const bool onStick = pad.pedals == PadPedals::Stick;
        const double pedals = pad.steersRight ? gamepad->leftY : gamepad->rightY;
        const double throttle = onStick ? stickPedal(pedals, -1.0, pad.pedalDeadzone) : gamepad->rightTrigger;
        const double brake = onStick ? stickPedal(pedals, 1.0, pad.pedalDeadzone) : gamepad->leftTrigger;
        devThrottle = js::pow(throttle, pad.throttleGamma);
        devBrake = js::pow(brake, pad.brakeGamma);
        stick = shapeStick(pad.steersRight ? gamepad->rightX : gamepad->leftX, pad.deadzone,
                           pad.outerDeadzone, pad.linearity);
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

    input.throttle = js::max(keyThrottle_ * throttleShare, devThrottle);
    input.brake = js::max(keyBrake_ * brakeShare, devBrake);
    input.handbrake = held.handbrake ? 1.0 : 0.0;
    input.keys = (held.right ? 1.0 : 0.0) - (held.left ? 1.0 : 0.0);
    input.stick = stick;
    if (rim) {
        // Straight to the rack, as fast as the driver's hands turn it
        input.steer = rim->steer;
        input.steeringWheel = true;
    }
    // No clutch until the player uses the wheel's pedal: the car's own works it
    input.hasClutch = rim && rim->clutchBound;
    input.clutch = input.hasClutch ? rim->clutch : 0.0;

    // Gears: keys as pressed, the gamepad's buttons or the wheel's paddles as they go down. Both held is
    // neutral, once, when the second goes down. On another device than before, what is held already is no press.
    const Buttons buttons = rim ? Buttons::Wheel : gamepad ? Buttons::Pad : Buttons::None;
    const bool up = rim ? steeringWheel->shiftUp : gamepad && gamepad->shiftUp;
    const bool down = rim ? steeringWheel->shiftDown : gamepad && gamepad->shiftDown;
    const bool switched = buttonsBefore_ != Buttons::None && buttons != Buttons::None && buttons != buttonsBefore_;
    const bool upNow = !switched && up && !upBefore_;
    const bool downNow = !switched && down && !downBefore_;
    input.shiftUp = pressed.shiftUp || upNow;
    input.shiftDown = pressed.shiftDown || downNow;
    input.neutral = pressed.neutral || (up && down && (upNow || downNow));
    buttonsBefore_ = buttons;
    upBefore_ = up;
    downBefore_ = down;

    // The keys take the car back as they go down; a gamepad or wheel once its pedals or the stick move far
    // enough. Not the rim, which the wheel's force feedback turns by itself.
    const auto newly = [](bool now, bool before) { return now && !before; };
    const bool keyDown = newly(held.throttle, heldBefore_.throttle) || newly(held.brake, heldBefore_.brake) ||
                         newly(held.left, heldBefore_.left) || newly(held.right, heldBefore_.right) ||
                         newly(held.halfThrottle, heldBefore_.halfThrottle) ||
                         newly(held.halfBrake, heldBefore_.halfBrake);
    heldBefore_ = held;
    out.takesOver = car.autopilot && (keyDown || js::max(devThrottle, devBrake) > kTakeOverPedal ||
                                      std::abs(stick.value_or(0.0)) > kTakeOverStick);
    return out;
}

void DrivingControls::holdAsBefore(const std::optional<PadReading>& gamepad,
                                   const std::optional<WheelReading>& steeringWheel) {
    buttonsBefore_ = steeringWheel ? Buttons::Wheel : gamepad ? Buttons::Pad : Buttons::None;
    upBefore_ = steeringWheel ? steeringWheel->shiftUp : gamepad && gamepad->shiftUp;
    downBefore_ = steeringWheel ? steeringWheel->shiftDown : gamepad && gamepad->shiftDown;
}

void DrivingControls::reset() {
    keyThrottle_ = 0.0;
    keyBrake_ = 0.0;
    help_.reset();
    wheel.reset();
}

} // namespace lcd
