#include "input/controls.hpp"
#include "input/driving.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <optional>
#include <vector>

// What the frame does with keys and a gamepad, as drive-session.ts and device-input.ts do it

namespace {

constexpr double kFrame = 1.0 / 60.0;

/// A car with its ABS and traction control on, the autopilot not driving, at rest
lcd::DriveState car(bool aids = true, bool autopilot = false) {
    lcd::DriveState out;
    out.aids = aids ? lcd::AidLevels{3, 3, 3} : lcd::AidLevels{};
    out.autopilot = autopilot;
    return out;
}

/// The tyres sliding far past their grip
lcd::DriveState sliding(double speed) {
    lcd::DriveState out = car(false);
    out.place.forwards = speed;
    for (lcd::WheelSlip& wheel : out.slips)
        wheel = {.load = 3000.0, .angle = 0.0, .combined = 1.8, .ratio = -0.3, .onRoad = true};
    return out;
}

lcd::DrivingControls::Frame after(lcd::DrivingControls& controls, int frames, const lcd::HeldKeys& keys,
                                  const std::optional<lcd::PadReading>& pad, const lcd::DriveState& state) {
    lcd::DrivingControls::Frame out;
    for (int i = 0; i < frames; i++)
        out = controls.frame(keys, {}, pad, state, kFrame);
    return out;
}

} // namespace

TEST_CASE("the keys' pedals ramp up and back, and half way with their own keys") {
    lcd::DrivingControls controls;
    lcd::HeldKeys keys;
    keys.throttle = true;
    // 0.25 s to the floor
    CHECK(after(controls, 6, keys, std::nullopt, car()).input.throttle == doctest::Approx(0.4));
    CHECK(after(controls, 9, keys, std::nullopt, car()).input.throttle == doctest::Approx(1.0));
    // 0.1 s back up
    CHECK(after(controls, 3, {}, std::nullopt, car()).input.throttle == doctest::Approx(0.5));
    // Rounding leaves a hair above 0, as in the web version
    CHECK(after(controls, 3, {}, std::nullopt, car()).input.throttle == doctest::Approx(0.0));

    keys = {};
    keys.brake = true;
    // 0.17 s down, 0.08 s up
    CHECK(after(controls, 5, keys, std::nullopt, car()).input.brake == doctest::Approx(5.0 / 60.0 / 0.17));
    CHECK(after(controls, 10, keys, std::nullopt, car()).input.brake == doctest::Approx(1.0));
    CHECK(after(controls, 3, {}, std::nullopt, car()).input.brake == doctest::Approx(1.0 - 3.0 / 60.0 / 0.08));

    keys = {};
    keys.halfThrottle = true;
    keys.halfBrake = true;
    const lcd::PlayerInput half = after(controls, 60, keys, std::nullopt, car()).input;
    CHECK(half.throttle == doctest::Approx(0.5));
    CHECK(half.brake == doctest::Approx(0.5));
    keys.throttle = true;
    CHECK(after(controls, 60, keys, std::nullopt, car()).input.throttle == doctest::Approx(1.0));

    // A rise time of 0 is the usual one, as `||` has it in the web version
    lcd::DrivingControls zero;
    zero.keys.throttleRise = 0.0;
    zero.keys.brakeRise = std::numeric_limits<double>::quiet_NaN();
    keys = {};
    keys.throttle = keys.brake = true;
    const lcd::PlayerInput usual = after(zero, 6, keys, std::nullopt, car()).input;
    CHECK(usual.throttle == doctest::Approx(0.4));
    CHECK(usual.brake == doctest::Approx(6.0 / 60.0 / 0.17));
    zero.reset();
    CHECK(after(zero, 1, {}, std::nullopt, car()).input.throttle == 0.0);
}

TEST_CASE("the keys' pedals ease off past the tyres' grip only with the car's own aid off") {
    lcd::HeldKeys keys;
    keys.brake = true;
    lcd::DrivingControls controls;
    CHECK(after(controls, 60, keys, std::nullopt, sliding(30.0)).input.brake < 0.6);
    lcd::DriveState abs = sliding(30.0);
    abs.aids.abs = 2;
    CHECK(after(controls, 60, keys, std::nullopt, abs).input.brake == doctest::Approx(1.0));
    lcd::DrivingControls off;
    off.keys.brakeHelp = false;
    CHECK(after(off, 60, keys, std::nullopt, sliding(30.0)).input.brake == doctest::Approx(1.0));

    keys = {};
    keys.throttle = true;
    CHECK(after(controls, 60, keys, std::nullopt, sliding(10.0)).input.throttle < 0.7);
    lcd::DriveState traction = sliding(10.0);
    traction.aids.traction = 1;
    CHECK(after(controls, 60, keys, std::nullopt, traction).input.throttle == doctest::Approx(1.0));
    off.keys.exitHelp = false;
    CHECK(after(off, 60, keys, std::nullopt, sliding(10.0)).input.throttle == doctest::Approx(1.0));
    // A gentler help backs off less
    lcd::DrivingControls gentle;
    gentle.keys.helpStrength = 0.0;
    lcd::DrivingControls strong;
    strong.keys.helpStrength = 1.0;
    CHECK(after(gentle, 60, keys, std::nullopt, sliding(10.0)).input.throttle >
          after(strong, 60, keys, std::nullopt, sliding(10.0)).input.throttle);
    // Sliding backwards counts as standing still
    lcd::DrivingControls back;
    CHECK(after(back, 60, keys, std::nullopt, sliding(-20.0)).input.throttle ==
          doctest::Approx(after(controls, 60, keys, std::nullopt, sliding(0.0)).input.throttle));
}

TEST_CASE("the right stick is the throttle up and the brake down, through its dead zone and curves") {
    lcd::DrivingControls controls;
    lcd::PadReading pad;
    pad.rightY = -1.0;
    lcd::PlayerInput input = after(controls, 1, {}, pad, car()).input;
    CHECK(input.throttle == 1.0);
    CHECK(input.brake == 0.0);
    // Full a little before the stop
    pad.rightY = -0.96;
    CHECK(after(controls, 1, {}, pad, car()).input.throttle == 1.0);
    pad.rightY = 0.08;
    CHECK(after(controls, 1, {}, pad, car()).input.brake == 0.0);
    pad.rightY = 0.55;
    // Half way between the dead zone and the stop, then the brake's curve
    input = after(controls, 1, {}, pad, car()).input;
    CHECK(input.brake == doctest::Approx(std::pow(0.45 / 0.85, 1.8)));
    CHECK(input.throttle == 0.0);
    controls.pad.throttleGamma = 2.0;
    pad.rightY = -0.55;
    CHECK(after(controls, 1, {}, pad, car()).input.throttle == doctest::Approx(std::pow(0.45 / 0.85, 2.0)));

    // Or the triggers
    controls.pad.pedals = lcd::PadPedals::Triggers;
    pad = {};
    pad.rightY = -1.0;
    pad.rightTrigger = 0.5;
    pad.leftTrigger = 0.25;
    input = after(controls, 1, {}, pad, car()).input;
    CHECK(input.throttle == doctest::Approx(0.25));
    CHECK(input.brake == doctest::Approx(std::pow(0.25, 1.8)));

    // The pedal pressed furthest wins
    lcd::HeldKeys keys;
    keys.throttle = true;
    pad = {};
    pad.rightY = -0.5;
    controls = {};
    input = after(controls, 1, keys, pad, car()).input;
    CHECK(input.throttle == doctest::Approx((0.4 / 0.85)));
    input = after(controls, 30, keys, pad, car()).input;
    CHECK(input.throttle == doctest::Approx(1.0));
}

TEST_CASE("the left stick and the keys go to the steering assist, and nothing has a clutch") {
    lcd::DrivingControls controls;
    lcd::PadReading pad;
    pad.stickX = -0.515;
    lcd::HeldKeys keys;
    keys.right = true;
    lcd::PlayerInput input = after(controls, 1, keys, pad, car()).input;
    // Half way past the dead zone of 0.05 and short of the outer one of 0.02
    REQUIRE(input.stick);
    CHECK(*input.stick == doctest::Approx(-0.5));
    REQUIRE(input.keys);
    CHECK(*input.keys == 1.0);
    CHECK(!input.steer);
    CHECK(!input.hasClutch);
    keys.left = true;
    CHECK(*after(controls, 1, keys, pad, car()).input.keys == 0.0);
    keys.right = false;
    CHECK(*after(controls, 1, keys, pad, car()).input.keys == -1.0);
    // Without a gamepad, no stick; the keys are always there
    input = after(controls, 1, {}, std::nullopt, car()).input;
    CHECK(!input.stick);
    CHECK(input.keys == 0.0);

    const lcd::SteeringAssistSettings settings = lcd::assistSettings(controls.pad, controls.keys);
    CHECK(settings.stickRate == 0.5);
    CHECK(settings.keyRise == doctest::Approx(1.0));
}

TEST_CASE("gears change once a press, and both gamepad buttons together are neutral") {
    lcd::DrivingControls controls;
    lcd::KeyPresses pressed;
    pressed.shiftUp = true;
    lcd::PlayerInput input = controls.frame({}, pressed, std::nullopt, car(), kFrame).input;
    CHECK(input.shiftUp);
    CHECK(!input.shiftDown);
    CHECK(!input.neutral);
    pressed = {};
    pressed.shiftDown = true;
    pressed.neutral = true;
    input = controls.frame({}, pressed, std::nullopt, car(), kFrame).input;
    CHECK(!input.shiftUp);
    CHECK(input.shiftDown);
    CHECK(input.neutral);

    lcd::PadReading pad;
    pad.shiftUp = true;
    input = controls.frame({}, {}, pad, car(), kFrame).input;
    CHECK(input.shiftUp);
    CHECK(!input.neutral);
    // Held: no more
    input = controls.frame({}, {}, pad, car(), kFrame).input;
    CHECK(!input.shiftUp);
    pad.shiftDown = true;
    input = controls.frame({}, {}, pad, car(), kFrame).input;
    CHECK(input.shiftDown);
    CHECK(input.neutral);
    input = controls.frame({}, {}, pad, car(), kFrame).input;
    CHECK(!input.shiftDown);
    CHECK(!input.neutral);
    pad = {};
    controls.frame({}, {}, pad, car(), kFrame);
    pad.shiftDown = true;
    input = controls.frame({}, {}, pad, car(), kFrame).input;
    CHECK(input.shiftDown);
    CHECK(!input.shiftUp);
    CHECK(!input.neutral);
    // Both going down at once
    pad = {};
    controls.frame({}, {}, pad, car(), kFrame);
    pad.shiftUp = pad.shiftDown = true;
    input = controls.frame({}, {}, pad, car(), kFrame).input;
    CHECK(input.shiftUp);
    CHECK(input.shiftDown);
    CHECK(input.neutral);
}

TEST_CASE("the player takes the car from the autopilot with a key going down, a pedal or the stick") {
    const lcd::DriveState autopilot = car(true, true);
    lcd::DrivingControls controls;
    CHECK(!controls.frame({}, {}, std::nullopt, autopilot, kFrame).takesOver);
    for (bool lcd::HeldKeys::*key : {&lcd::HeldKeys::throttle, &lcd::HeldKeys::brake, &lcd::HeldKeys::left,
                                     &lcd::HeldKeys::right, &lcd::HeldKeys::halfThrottle,
                                     &lcd::HeldKeys::halfBrake}) {
        lcd::HeldKeys keys;
        keys.*key = true;
        CHECK(controls.frame(keys, {}, std::nullopt, autopilot, kFrame).takesOver);
        // Held from before: the autopilot was given the car since
        CHECK(!controls.frame(keys, {}, std::nullopt, autopilot, kFrame).takesOver);
        controls.frame({}, {}, std::nullopt, autopilot, kFrame);
    }
    lcd::HeldKeys keys;
    keys.throttle = true;
    // Not while the player drives
    CHECK(!controls.frame(keys, {}, std::nullopt, car(), kFrame).takesOver);

    lcd::PadReading pad;
    pad.rightY = -0.2;
    CHECK(!controls.frame({}, {}, pad, autopilot, kFrame).takesOver);
    pad.rightY = -0.3;
    CHECK(controls.frame({}, {}, pad, autopilot, kFrame).takesOver);
    pad.rightY = 0.4;
    CHECK(controls.frame({}, {}, pad, autopilot, kFrame).takesOver);
    pad = {};
    pad.stickX = 0.3;
    CHECK(!controls.frame({}, {}, pad, autopilot, kFrame).takesOver);
    pad.stickX = -0.4;
    CHECK(controls.frame({}, {}, pad, autopilot, kFrame).takesOver);
    pad.stickX = 0.4;
    CHECK(controls.frame({}, {}, pad, autopilot, kFrame).takesOver);
}

TEST_CASE("the gamepad to drive with is the first that isn't a known wheel") {
    lcd::InputDevice wheel;
    wheel.vendor = 0x046d;
    wheel.product = 0xc24f;
    wheel.gamepad = true;
    wheel.axes.resize(6, {0.9, true});
    wheel.buttons.resize(15, true);
    lcd::InputDevice joystick;
    joystick.axes.resize(6, {0.9, true});
    joystick.buttons.resize(4, true);
    lcd::InputDevice pad;
    pad.gamepad = true;
    pad.axes = {{-0.3, true}, {0.9, true}, {0.9, true}, {0.6, true}, {0.2, true}, {0.7, true}};
    pad.buttons.resize(15, false);
    pad.buttons[2] = true;
    CHECK(!lcd::readPad({}));
    CHECK(!lcd::readPad({wheel, joystick}));
    const auto read = lcd::readPad({wheel, joystick, pad});
    REQUIRE(read);
    CHECK(read->stickX == -0.3);
    CHECK(read->rightY == 0.6);
    CHECK(read->leftTrigger == 0.2);
    CHECK(read->rightTrigger == 0.7);
    CHECK(!read->shiftUp);
    CHECK(read->shiftDown);
    // Axes not heard yet are at rest, and buttons it doesn't have are up
    pad.axes[0].heard = false;
    pad.buttons.resize(1);
    pad.buttons[0] = true;
    const auto unheard = lcd::readPad({pad});
    REQUIRE(unheard);
    CHECK(unheard->stickX == 0.0);
    CHECK(unheard->shiftUp);
    CHECK(!unheard->shiftDown);
}
