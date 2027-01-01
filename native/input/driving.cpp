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

// A clutch on a key or a button goes in at once and out over its own time, slipping (s)
constexpr double kClutchIn = 0.08;
constexpr double kClutchOut = 0.4;

double rampClutch(double value, bool down, double seconds) {
    return rampKeyPedal(value, down ? 1.0 : 0.0, seconds, kClutchIn, kClutchOut);
}

} // namespace

double shapeStick(double x, double deadzone, double outer, double linearity) {
    const double a = std::abs(x);
    if (!(a > deadzone))
        return 0.0;
    const double u = js::min(1.0, (a - deadzone) / js::max(0.01, 1.0 - deadzone - outer));
    return js::sign(x) * js::pow(u, linearity);
}

double padPedal(const PadReading& pad, const std::optional<PedalSource>& source, double deadzone) {
    if (!source)
        return 0.0;
    if (!source->axis)
        return pad.travel(source->number);
    return js::max(0.0, source->sign * shapeStick(pad.axis(source->number), deadzone, kStickPedalOuter, 1.0));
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
                                              const ButtonInput& buttons,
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
    double devClutch = 0.0;
    std::optional<double> stick;
    if (rim) {
        devThrottle = rim->throttle;
        devBrake = rim->brake;
        devClutch = rim->clutchBound ? rim->clutch : 0.0;
    } else if (gamepad) {
        devThrottle = js::pow(padPedal(*gamepad, pad.pedals.throttle, pad.pedalDeadzone), pad.throttleGamma);
        devBrake = js::pow(padPedal(*gamepad, pad.pedals.brake, pad.pedalDeadzone), pad.brakeGamma);
        devClutch = padPedal(*gamepad, pad.pedals.clutch, pad.pedalDeadzone);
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
    const double lever = has(buttons.actions.held, PadAction::Handbrake) ? 1.0 : buttons.lever;
    input.handbrake = js::max(held.handbrake ? 1.0 : 0.0, lever);
    input.keys = (held.right ? 1.0 : 0.0) - (held.left ? 1.0 : 0.0);
    input.stick = stick;
    if (rim) {
        // Straight to the rack, as fast as the driver's hands turn it
        input.steer = rim->steer;
        input.steeringWheel = true;
    }

    // What the player drives with: a gamepad lying on the desk doesn't take the clutch from the keyboard
    if ((drivenWith_ == Device::Pad && !gamepad) || (drivenWith_ == Device::Wheel && !rim))
        drivenWith_ = Device::None;
    if (rim)
        drivenWith_ = Device::Wheel;
    else if (held.left || held.right || held.throttle || held.brake || held.halfThrottle || held.halfBrake)
        drivenWith_ = Device::Keys;
    else if (gamepad && (devThrottle > 0.02 || devBrake > 0.02 || std::abs(*stick) > 0.05))
        drivenWith_ = Device::Pad;
    else if (held.clutch || held.gearUp)
        drivenWith_ = Device::Keys;
    else if (gamepad && (devClutch > 0.05 || buttons.actions.held.any()))
        drivenWith_ = Device::Pad;
    const Device device = drivenWith_ != Device::None ? drivenWith_ : gamepad ? Device::Pad : Device::Keys;
    // Without a clutch there the car's own works it, on a wheel until the player first uses its pedal
    input.hasClutch = device == Device::Wheel ? rim->clutchBound
                      : device == Device::Pad ? pad.pedals.clutch.has_value()
                                              : keys.hasClutch;
    keyClutch_ = rampClutch(keyClutch_, held.clutch, seconds);
    const auto& clutch = pad.pedals.clutch;
    const bool onButton = device == Device::Pad && clutch && !clutch->axis &&
                          clutch->number != kLeftTriggerButton && clutch->number != kRightTriggerButton;
    buttonClutch_ = onButton ? rampClutch(buttonClutch_, devClutch > 0.0, seconds) : 0.0;
    input.clutch = js::max(keyClutch_, onButton ? buttonClutch_ : devClutch);

    // Gears: as pressed. Both together are neutral.
    input.shiftUp = pressed.shiftUp || has(buttons.actions.pressed, PadAction::ShiftUp);
    input.shiftDown = pressed.shiftDown || has(buttons.actions.pressed, PadAction::ShiftDown);
    input.neutral = pressed.neutral || has(buttons.actions.pressed, PadAction::Neutral);
    input.flaps = pressed.flaps || has(buttons.actions.pressed, PadAction::Aero);
    input.overtake = pressed.overtake || has(buttons.actions.pressed, PadAction::Overtake);
    input.push = held.boost || has(buttons.actions.held, PadAction::Boost);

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

void DrivingControls::reset() {
    keyThrottle_ = 0.0;
    keyBrake_ = 0.0;
    keyClutch_ = 0.0;
    buttonClutch_ = 0.0;
    help_.reset();
    wheel.reset();
}

} // namespace lcd
