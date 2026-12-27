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
    controls.pad.pedals = lcd::pedalSet(lcd::PedalSet::Triggers);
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

TEST_CASE("the right stick steers where the player chose it, and the pedals are on the left one") {
    lcd::DrivingControls controls;
    controls.pad.steersRight = true;
    controls.pad.pedals = lcd::pedalSet(lcd::PedalSet::Stick, true);
    lcd::PadReading pad;
    pad.rightX = 0.515;
    pad.leftY = -1.0;
    lcd::PlayerInput input = after(controls, 1, {}, pad, car()).input;
    REQUIRE(input.stick);
    CHECK(*input.stick == doctest::Approx(0.5));
    CHECK(input.throttle == 1.0);
    CHECK(input.brake == 0.0);
    pad.leftY = 1.0;
    CHECK(after(controls, 1, {}, pad, car()).input.brake == 1.0);
    // The other directions do nothing, either way round
    pad = {.leftX = 1.0, .rightY = -1.0, .buttons = {}};
    input = after(controls, 1, {}, pad, car()).input;
    CHECK(*input.stick == 0.0);
    CHECK(input.throttle == 0.0);
    controls = {};
    pad = {.leftY = -1.0, .rightX = 1.0, .buttons = {}};
    input = after(controls, 1, {}, pad, car()).input;
    CHECK(*input.stick == 0.0);
    CHECK(input.throttle == 0.0);
    // The triggers stay the triggers
    controls.pad.steersRight = true;
    controls.pad.pedals = lcd::pedalSet(lcd::PedalSet::Triggers);
    pad = {.leftY = -1.0, .rightTrigger = 0.5, .buttons = {}};
    CHECK(after(controls, 1, {}, pad, car()).input.throttle == 0.5);
}

TEST_CASE("the handbrake's key pulls it all the way at once, and doesn't take the car from the autopilot") {
    lcd::DrivingControls controls;
    lcd::HeldKeys keys;
    CHECK(after(controls, 1, keys, std::nullopt, car()).input.handbrake == 0.0);
    keys.handbrake = true;
    lcd::DriveState automatic = car();
    automatic.autopilot = true;
    const auto pulled = after(controls, 1, keys, std::nullopt, automatic);
    CHECK(pulled.input.handbrake == 1.0);
    CHECK(pulled.input.brake == 0.0);
    CHECK_FALSE(pulled.takesOver);
    // With a gamepad or a wheel in hand too
    CHECK(after(controls, 1, keys, lcd::PadReading{}, car()).input.handbrake == 1.0);
    keys.handbrake = false;
    CHECK(after(controls, 1, keys, std::nullopt, car()).input.handbrake == 0.0);
}

TEST_CASE("the keys' steering sensitivity reaches the steering assist") {
    lcd::KeyTuning keys;
    CHECK(lcd::assistSettings({}, keys).keySensitivity == 1.0);
    keys.steerSensitivity = 0.6;
    CHECK(lcd::assistSettings({}, keys).keySensitivity == 0.6);
}

TEST_CASE("the left stick and the keys go to the steering assist, and nothing has a clutch") {
    lcd::DrivingControls controls;
    lcd::PadReading pad;
    pad.leftX = -0.515;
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

TEST_CASE("gears change as their keys and buttons are pressed") {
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

    // Buttons: when pressed, not while held
    lcd::ButtonInput buttons;
    lcd::add(buttons.actions.held, lcd::PadAction::ShiftUp);
    CHECK(!controls.frame({}, {}, buttons, std::nullopt, std::nullopt, car(), kFrame).input.shiftUp);
    lcd::add(buttons.actions.pressed, lcd::PadAction::ShiftUp);
    input = controls.frame({}, {}, buttons, std::nullopt, std::nullopt, car(), kFrame).input;
    CHECK(input.shiftUp);
    CHECK(!input.shiftDown);
    CHECK(!input.neutral);
    buttons = {};
    lcd::add(buttons.actions.pressed, lcd::PadAction::ShiftDown);
    lcd::add(buttons.actions.pressed, lcd::PadAction::Neutral);
    input = controls.frame({}, {}, buttons, std::nullopt, std::nullopt, car(), kFrame).input;
    CHECK(!input.shiftUp);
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
    pad.leftX = 0.3;
    CHECK(!controls.frame({}, {}, pad, autopilot, kFrame).takesOver);
    pad.leftX = -0.4;
    CHECK(controls.frame({}, {}, pad, autopilot, kFrame).takesOver);
    pad.leftX = 0.4;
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
    pad.axes = {{-0.3, true}, {0.8, true}, {0.9, true}, {0.6, true}, {0.2, true}, {0.7, true}};
    pad.buttons.resize(15, false);
    pad.buttons[2] = true;
    CHECK(!lcd::readPad({}));
    CHECK(!lcd::readPad({wheel, joystick}));
    const auto read = lcd::readPad({wheel, joystick, pad});
    REQUIRE(read);
    CHECK(read->leftX == -0.3);
    CHECK(read->leftY == 0.8);
    CHECK(read->rightX == 0.9);
    CHECK(read->rightY == 0.6);
    CHECK(read->leftTrigger == 0.2);
    CHECK(read->rightTrigger == 0.7);
    CHECK(read->buttons.to_ulong() == ((1UL << 2) | (1UL << 6) | (1UL << 7)));
    // Axes not heard yet are at rest, and buttons it doesn't have are up
    pad.axes[0].heard = false;
    pad.buttons.resize(1);
    pad.buttons[0] = true;
    const auto unheard = lcd::readPad({pad});
    REQUIRE(unheard);
    CHECK(unheard->leftX == 0.0);
    CHECK(unheard->held(0));
    CHECK(!unheard->held(2));
    // Each by the browser's number: SDL has the triggers as axes
    pad.axes.clear();
    for (const auto& [sdl, theirs] : {std::pair{1, 1},
                                      {3, 3},
                                      {4, 8},
                                      {5, 16},
                                      {6, 9},
                                      {7, 10},
                                      {8, 11},
                                      {9, 4},
                                      {10, 5},
                                      {11, 12},
                                      {12, 13},
                                      {13, 14},
                                      {14, 15}}) {
        CAPTURE(sdl);
        pad.buttons.assign(16, false);
        pad.buttons[static_cast<std::size_t>(sdl)] = true;
        CHECK(lcd::readPad({pad})->buttons.to_ulong() == 1UL << theirs);
    }
}

namespace {

/// A G29 straight and its pedals up
lcd::WheelReading g29(double steer = 0.0) {
    lcd::WheelReading out;
    out.steer = steer;
    out.clutch = 1.0;
    return out;
}

lcd::DrivingControls::Frame onWheel(lcd::DrivingControls& controls, int frames, const lcd::WheelReading& wheel,
                                    const lcd::DriveState& state = car(),
                                    const std::optional<lcd::PadReading>& pad = std::nullopt) {
    lcd::DrivingControls::Frame out;
    for (int i = 0; i < frames; i++)
        out = controls.frame({}, {}, pad, wheel, state, kFrame);
    return out;
}

} // namespace

TEST_CASE("a button already down when the car starts or leaves the pause menu is no press") {
    // Read each frame, in the menus too: the pad's A chose Drive or Resume, and is still down
    lcd::ButtonActions buttons;
    const lcd::PadButtons& layout = lcd::defaultPadButtons();
    lcd::PadReading pad;
    pad.buttons.set(0);
    CHECK(has(buttons.update(layout, pad, false, {}).pressed, lcd::PadAction::ShiftUp));
    lcd::ButtonActions::Frame now = buttons.update(layout, pad, false, {});
    CHECK(now.pressed.none());
    CHECK(has(now.held, lcd::PadAction::ShiftUp));
    buttons.update(layout, lcd::PadReading{}, false, {});
    CHECK(has(buttons.update(layout, pad, false, {}).pressed, lcd::PadAction::ShiftUp));
    // Beside a wheel the pad drives nothing, but still pauses and changes the view
    pad.buttons.set(9);
    lcd::ActionSet paddle;
    lcd::add(paddle, lcd::PadAction::ShiftDown);
    lcd::ButtonActions wheel;
    now = wheel.update(layout, pad, true, paddle);
    CHECK(!has(now.held, lcd::PadAction::ShiftUp));
    CHECK(!has(now.held, lcd::PadAction::Neutral));
    CHECK(has(now.pressed, lcd::PadAction::ShiftDown));
    CHECK(has(now.pressed, lcd::PadAction::Pause));
    // A shifter with neither
    lcd::ButtonActions alone;
    alone.update(layout, std::nullopt, false, {});
    CHECK(has(alone.update(layout, std::nullopt, false, paddle).pressed, lcd::PadAction::ShiftDown));
}

TEST_CASE("the wheel's rim turns the rack as far as the car's steering wheel, through its dead zone and filter") {
    lcd::DrivingControls controls;
    controls.wheelLock = 900.0;
    // Settling through the 25 ms filter
    lcd::PlayerInput input = onWheel(controls, 1, g29(0.5)).input;
    REQUIRE(input.steer);
    CHECK(*input.steer == doctest::Approx((0.49 / 0.99) * (1.0 - std::exp(-(1.0 / 60.0) / 0.025))));
    CHECK(input.steeringWheel);
    CHECK(!input.stick);
    input = onWheel(controls, 30, g29(0.5)).input;
    CHECK(*input.steer == doctest::Approx(0.49 / 0.99));
    // A car with a quicker rack reaches its lock with less of the rim: 90 degrees each way of 360
    controls.wheelLock = 360.0;
    CHECK(*onWheel(controls, 30, g29(0.2)).input.steer == doctest::Approx(0.19 / 0.99 * 900.0 / 360.0));
    CHECK(*onWheel(controls, 30, g29(0.6)).input.steer == doctest::Approx(1.0));
    CHECK(*onWheel(controls, 30, g29(-0.6)).input.steer == doctest::Approx(-1.0));
    // The driver's own rotation counts over the setting: a base at 360 turns 1:1 on that car
    lcd::WheelReading narrow = g29(0.5);
    narrow.rotation = 360.0;
    CHECK(*onWheel(controls, 30, narrow).input.steer == doctest::Approx(0.49 / 0.99));
    // Inside the dead zone, straight
    CHECK(*onWheel(controls, 60, g29(0.009)).input.steer == doctest::Approx(0.0));
    // Without its filter it follows at once
    controls.wheel.tuning.smoothing = 0.0;
    controls.wheelLock = 900.0;
    CHECK(*onWheel(controls, 1, g29(-0.5)).input.steer == doctest::Approx(-0.49 / 0.99));
    // Back to the centre after a pause
    controls.wheel.tuning.smoothing = 0.025;
    controls.reset();
    CHECK(*onWheel(controls, 1, g29(0.0)).input.steer == 0.0);
}

TEST_CASE("a pedal with too little travel to tell its ends apart reads nothing") {
    CHECK(lcd::pedalValue(0.001, {0.0, 0.001}) == 1.0);
    CHECK(lcd::pedalValue(0.001, {0.0, 0.000999}) == 0.0);
}

TEST_CASE("a wheel's pedals are calibrated, the brake has its curve, and the gamepad is left alone") {
    lcd::DrivingControls controls;
    lcd::WheelReading wheel = g29();
    wheel.throttle = 0.0;
    wheel.brake = -0.2;
    lcd::PadReading pad;
    pad.rightY = 1.0;
    pad.leftX = 1.0;
    const lcd::PlayerInput input = onWheel(controls, 1, wheel, car(), pad).input;
    CHECK(input.throttle == doctest::Approx(0.48 / 0.98));
    CHECK(input.brake == doctest::Approx(std::pow(0.58 / 0.98, 2.4)));
    CHECK(!input.stick);
    // Pedals measured otherwise, and a rim that rests aside and turns the other way
    lcd::DrivingControls measured;
    measured.wheel.tuning.smoothing = 0.0;
    lcd::WheelReading mine = g29(0.3);
    mine.steerAxis = {.center = 0.1, .invert = true};
    mine.throttle = 0.2;
    mine.throttleAxis = {.idle = 0.1, .full = 0.3};
    mine.brake = 0.2;
    mine.brakeAxis = {.idle = 0.3, .full = -0.1};
    const lcd::DrivingControls::Frame drives = onWheel(measured, 1, mine);
    CHECK(drives.input.throttle == doctest::Approx(0.48 / 0.98));
    CHECK(drives.input.brake == doctest::Approx(std::pow(0.23 / 0.98, 2.4)));
    CHECK(drives.rim == doctest::Approx(-90.0));
    // Resting pedals read nothing, even a little pressed
    wheel.throttle = 0.97;
    wheel.brake = 1.0;
    CHECK(onWheel(controls, 1, wheel).input.throttle == 0.0);
    CHECK(onWheel(controls, 1, wheel).input.brake == 0.0);
    // The keys still drive with it, the furthest pressed winning
    lcd::HeldKeys keys;
    keys.brake = true;
    CHECK(controls.frame(keys, {}, std::nullopt, wheel, car(), 0.5).input.brake == 1.0);
}

TEST_CASE("the wheel's clutch is the player's once pressed, and the car works its own until then") {
    lcd::DrivingControls controls;
    lcd::WheelReading wheel = g29();
    CHECK(!onWheel(controls, 1, wheel).input.hasClutch);
    wheel.clutch = 0.2;
    CHECK(!onWheel(controls, 1, wheel).input.hasClutch);
    // Past half its travel
    wheel.clutch = -0.1;
    lcd::PlayerInput input = onWheel(controls, 1, wheel).input;
    CHECK(input.hasClutch);
    CHECK(input.clutch == doctest::Approx(0.53 / 0.98));
    wheel.clutch = 1.0;
    input = onWheel(controls, 1, wheel).input;
    CHECK(input.hasClutch);
    CHECK(input.clutch == 0.0);
    // Still after a pause
    controls.reset();
    CHECK(onWheel(controls, 1, wheel).input.hasClutch);
    // Pedals without a clutch
    wheel.clutch.reset();
    CHECK(!onWheel(controls, 1, wheel).input.hasClutch);

    // Calibrated, it is theirs at once, between the ends they measured
    lcd::DrivingControls own;
    wheel.clutch = 0.5;
    wheel.clutchAxis = {.idle = 0.6, .full = 0.4};
    wheel.ownClutch = true;
    input = onWheel(own, 1, wheel).input;
    CHECK(input.hasClutch);
    CHECK(input.clutch == doctest::Approx(0.48 / 0.98));
    wheel.clutchAxis = {};
    wheel.ownClutch = false;

    // First seen down: turned round in its maker's software, or held. Never the player's.
    lcd::DrivingControls held;
    wheel.clutch = -1.0;
    CHECK(!onWheel(held, 1, wheel).input.hasClutch);
    wheel.clutch = 1.0;
    onWheel(held, 1, wheel);
    wheel.clutch = -1.0;
    CHECK(!onWheel(held, 1, wheel).input.hasClutch);
    // Nor with neither end seen first
    lcd::DrivingControls between;
    wheel.clutch = 0.0;
    onWheel(between, 1, wheel);
    wheel.clutch = -1.0;
    CHECK(!onWheel(between, 1, wheel).input.hasClutch);
    // Released within a tenth of its travel, pressed from half of it
    lcd::DrivingControls near;
    wheel.clutch = 0.9;
    onWheel(near, 1, wheel);
    wheel.clutch = 0.005;
    CHECK(!onWheel(near, 1, wheel).input.hasClutch);
    wheel.clutch = 0.0;
    CHECK(onWheel(near, 1, wheel).input.hasClutch);
    lcd::DrivingControls notQuite;
    wheel.clutch = 0.89;
    onWheel(notQuite, 1, wheel);
    wheel.clutch = -1.0;
    CHECK(!onWheel(notQuite, 1, wheel).input.hasClutch);
    lcd::DrivingControls justPast;
    wheel.clutch = 0.8995;
    onWheel(justPast, 1, wheel);
    wheel.clutch = -1.0;
    CHECK(!onWheel(justPast, 1, wheel).input.hasClutch);
    // Down to within a tenth of its travel from the floor is seen pressed first, and never bound
    for (const double first : {-0.9, -0.8995, -0.89}) {
        CAPTURE(first);
        lcd::DrivingControls seen;
        wheel.clutch = first;
        onWheel(seen, 1, wheel);
        wheel.clutch = 1.0;
        onWheel(seen, 1, wheel);
        wheel.clutch = -1.0;
        CHECK(onWheel(seen, 1, wheel).input.hasClutch == (first > -0.9));
    }
    // Nor on a bad reading
    lcd::DrivingControls broken;
    wheel.clutch = std::numeric_limits<double>::quiet_NaN();
    onWheel(broken, 1, wheel);
    wheel.clutch = -1.0;
    CHECK(!onWheel(broken, 1, wheel).input.hasClutch);
}

TEST_CASE("the clutch is the key's, the gamepad's or the wheel's, of what the player drives with") {
    lcd::DrivingControls controls;
    lcd::HeldKeys keys;
    keys.clutch = true;
    // The car's own until a key is for it
    CHECK_FALSE(after(controls, 1, keys, std::nullopt, car()).input.hasClutch);
    controls = {};
    controls.keys.hasClutch = true;
    // In within 0.08 s, out over 0.4 s
    lcd::PlayerInput input = after(controls, 3, keys, std::nullopt, car()).input;
    CHECK(input.hasClutch);
    CHECK(input.clutch == doctest::Approx(3.0 / 60.0 / 0.08));
    CHECK(after(controls, 3, keys, std::nullopt, car()).input.clutch == 1.0);
    CHECK(after(controls, 12, {}, std::nullopt, car()).input.clutch == doctest::Approx(0.5));
    controls.reset();
    CHECK(after(controls, 1, {}, std::nullopt, car()).input.clutch == 0.0);

    // A gamepad plugged in counts until the keys drive, and again once it does
    lcd::PadReading pad;
    controls = {};
    controls.keys.hasClutch = true;
    CHECK_FALSE(after(controls, 1, {}, pad, car()).input.hasClutch);
    keys = {};
    keys.left = true;
    CHECK(after(controls, 1, keys, pad, car()).input.hasClutch);
    CHECK(after(controls, 1, {}, pad, car()).input.hasClutch);
    pad.leftX = 0.09;
    CHECK(after(controls, 1, {}, pad, car()).input.hasClutch);
    pad.leftX = -0.15;
    CHECK_FALSE(after(controls, 1, {}, pad, car()).input.hasClutch);
    pad = {};
    keys = {};
    keys.gearUp = true;
    CHECK(after(controls, 1, keys, pad, car()).input.hasClutch);
    lcd::ButtonInput held;
    lcd::add(held.actions.held, lcd::PadAction::Camera);
    CHECK_FALSE(controls.frame({}, {}, held, pad, std::nullopt, car(), kFrame).input.hasClutch);
    keys = {};
    keys.clutch = true;
    CHECK(after(controls, 1, keys, pad, car()).input.hasClutch);
    pad.rightY = -0.5;
    CHECK_FALSE(after(controls, 1, {}, pad, car()).input.hasClutch);
    // Unplugged: the keys
    CHECK(after(controls, 1, {}, std::nullopt, car()).input.hasClutch);

    // The gamepad's clutch alone takes the car back from the keys, once it is more than a finger resting on
    // it
    controls = {};
    controls.keys.hasClutch = false;
    controls.pad.pedals.clutch = lcd::PedalSource{false, lcd::kLeftTriggerButton, 0};
    pad = {};
    keys = {};
    keys.left = true;
    CHECK_FALSE(after(controls, 1, keys, pad, car()).input.hasClutch);
    pad.leftTrigger = 0.04;
    CHECK_FALSE(after(controls, 1, {}, pad, car()).input.hasClutch);
    pad.leftTrigger = 0.06;
    CHECK(after(controls, 1, {}, pad, car()).input.hasClutch);
    keys = {};
    keys.clutch = true;

    // On a trigger as far as it is pulled, on a button like a key's
    controls = {};
    controls.pad.pedals.clutch = lcd::PedalSource{false, lcd::kLeftTriggerButton, 0};
    pad = {};
    pad.leftTrigger = 0.3;
    input = after(controls, 1, {}, pad, car()).input;
    CHECK(input.hasClutch);
    CHECK(input.clutch == 0.3);
    controls.pad.pedals.clutch = lcd::PedalSource{false, 4, 0};
    pad = {};
    pad.buttons.set(4);
    input = after(controls, 3, {}, pad, car()).input;
    CHECK(input.clutch == doctest::Approx(3.0 / 60.0 / 0.08));
    CHECK(after(controls, 3, {}, pad, car()).input.clutch == 1.0);
    CHECK(after(controls, 12, {}, lcd::PadReading{}, car()).input.clutch == doctest::Approx(0.5));

    // With a wheel, its own pedal's rule stands whatever the keys do
    controls = {};
    controls.keys.hasClutch = true;
    CHECK_FALSE(controls.frame(keys, {}, pad, g29(), car(), kFrame).input.hasClutch);
}

TEST_CASE("the handbrake is a button's or a lever's too, on any device") {
    lcd::DrivingControls controls;
    lcd::ButtonInput buttons;
    buttons.lever = 0.4;
    CHECK(controls.frame({}, {}, buttons, std::nullopt, std::nullopt, car(), kFrame).input.handbrake == 0.4);
    lcd::add(buttons.actions.held, lcd::PadAction::Handbrake);
    CHECK(controls.frame({}, {}, buttons, lcd::PadReading{}, std::nullopt, car(), kFrame).input.handbrake ==
          1.0);
    CHECK(controls.frame({}, {}, buttons, std::nullopt, g29(), car(), kFrame).input.handbrake == 1.0);
}

TEST_CASE("the wheel's pedals take the car from the autopilot, its rim doesn't") {
    lcd::DrivingControls controls;
    const lcd::DriveState autopilot = car(true, true);
    CHECK(!onWheel(controls, 1, g29(0.9), autopilot).takesOver);
    lcd::WheelReading wheel = g29();
    wheel.throttle = 0.75;
    CHECK(!onWheel(controls, 1, wheel, autopilot).takesOver);
    wheel.throttle = 0.6;
    CHECK(onWheel(controls, 1, wheel, autopilot).takesOver);
    wheel = g29();
    wheel.brake = 0.0;
    CHECK(onWheel(controls, 1, wheel, autopilot).takesOver);
    // The gamepad's stick is not read beside a wheel
    lcd::PadReading pad;
    pad.leftX = 1.0;
    CHECK(!onWheel(controls, 1, g29(), autopilot, pad).takesOver);
}
