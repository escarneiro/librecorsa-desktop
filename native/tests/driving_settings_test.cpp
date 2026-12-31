// The player's settings as the drive's own tunings (input/driving_settings)
#include "input/driving_settings.hpp"

#include <doctest/doctest.h>

using namespace lcd;

namespace {

void checkSame(const AssistTuning& a, const AssistTuning& b) {
    CHECK(a.selfSteer == b.selfSteer);
    CHECK(a.damping == b.damping);
    CHECK(a.calm == b.calm);
    CHECK(a.gripMargin == b.gripMargin);
    CHECK(a.mostSelfSteer == b.mostSelfSteer);
}

void checkSame(const FfbSettings& a, const FfbSettings& b) {
    CHECK(a.gain == b.gain);
    CHECK(a.minForce == b.minForce);
    CHECK(a.curve == b.curve);
    CHECK(a.filter == b.filter);
    CHECK(a.invert == b.invert);
    CHECK(a.collisionGuard == b.collisionGuard);
    CHECK(a.downforceComp == b.downforceComp);
    CHECK(a.damping == b.damping);
    CHECK(a.kerb == b.kerb);
    CHECK(a.abs == b.abs);
    CHECK(a.slip == b.slip);
    CHECK(a.shift == b.shift);
}

} // namespace

TEST_CASE("the web's default settings are the drive's own defaults") {
    // So a first run drives as before settings were read: the keys, the pad and a belt driven wheel
    const PadTuning pad = padTuning(PadSettings{});
    const PadTuning usualPad;
    CHECK(pad.steeringRate == usualPad.steeringRate);
    CHECK(pad.deadzone == usualPad.deadzone);
    CHECK(pad.outerDeadzone == usualPad.outerDeadzone);
    CHECK(pad.linearity == usualPad.linearity);
    CHECK(pad.throttleGamma == usualPad.throttleGamma);
    CHECK(pad.brakeGamma == usualPad.brakeGamma);
    CHECK(pad.pedalDeadzone == usualPad.pedalDeadzone);
    CHECK(pad.pedals == usualPad.pedals);
    CHECK(pad.steersRight == usualPad.steersRight);
    checkSame(pad.assist, usualPad.assist);

    const KeyTuning keys = keyTuning(KeyboardSettings{}, "semi_pro");
    const KeyTuning usualKeys;
    CHECK(keys.throttleRise == usualKeys.throttleRise);
    CHECK(keys.brakeRise == usualKeys.brakeRise);
    CHECK(keys.steerRise == usualKeys.steerRise);
    CHECK(keys.steerReturn == usualKeys.steerReturn);
    CHECK(keys.steerSensitivity == usualKeys.steerSensitivity);
    CHECK(keys.halfThrottle == usualKeys.halfThrottle);
    CHECK(keys.halfBrake == usualKeys.halfBrake);
    CHECK(keys.exitHelp == usualKeys.exitHelp);
    CHECK(keys.brakeHelp == usualKeys.brakeHelp);
    CHECK(keys.helpStrength == usualKeys.helpStrength);
    checkSame(keys.assist, usualKeys.assist);

    const WheelSettings belt = wheelForBase(WheelSettings{}, "belt_gear");
    const WheelTuning wheel = wheelTuning(belt);
    const WheelTuning usualWheel;
    CHECK(wheel.rotation == usualWheel.rotation);
    CHECK(wheel.deadzone == usualWheel.deadzone);
    CHECK(wheel.smoothing == usualWheel.smoothing);
    CHECK(wheel.brakeGamma == usualWheel.brakeGamma);
    checkSame(ffbSettings(belt), FfbSettings{});
    CHECK(ffbSettings(belt).everyKerb);
}

TEST_CASE("each setting reaches its place") {
    PadSettings p;
    p.steeringRate = 1.1;
    p.deadzone = 0.21;
    p.outerDeadzone = 0.13;
    p.linearity = 2.2;
    p.throttleGamma = 0.7;
    p.brakeGamma = 2.6;
    p.stickPedalDeadzone = 0.17;
    p.steerStick = "right";
    p.assist = {0.11, 0.22, 0.33, -0.2, 7.0};
    const PadTuning pad = padTuning(p);
    CHECK(pad.steeringRate == 1.1);
    CHECK(pad.deadzone == 0.21);
    CHECK(pad.outerDeadzone == 0.13);
    CHECK(pad.linearity == 2.2);
    CHECK(pad.throttleGamma == 0.7);
    CHECK(pad.brakeGamma == 2.6);
    CHECK(pad.pedalDeadzone == 0.17);
    CHECK(pad.steersRight);
    checkSame(pad.assist, {.selfSteer = 0.11, .damping = 0.22, .calm = 0.33, .gripMargin = -0.2, .mostSelfSteer = 7.0});

    KeyboardSettings k;
    k.throttleRiseS = 0.61;
    k.brakeRiseS = 0.62;
    k.steerRiseS = 0.63;
    k.steerReturnS = 0.64;
    k.steerSensitivity = 0.65;
    k.halfThrottle = 0.31;
    k.halfBrake = 0.32;
    k.exitAssist = false;
    k.brakeAssist = false;
    k.pedalAssistStrength = 0.9;
    k.assist = {0.9, 0.8, 0.7, 0.2, 29.0};
    const KeyTuning keys = keyTuning(k, "semi_pro");
    CHECK(keys.throttleRise == 0.61);
    CHECK(keys.brakeRise == 0.62);
    CHECK(keys.steerRise == 0.63);
    CHECK(keys.steerReturn == 0.64);
    CHECK(keys.steerSensitivity == 0.65);
    CHECK(keys.halfThrottle == 0.31);
    CHECK(keys.halfBrake == 0.32);
    CHECK_FALSE(keys.exitHelp);
    CHECK_FALSE(keys.brakeHelp);
    CHECK(keys.helpStrength == 0.9);
    checkSame(keys.assist, {.selfSteer = 0.9, .damping = 0.8, .calm = 0.7, .gripMargin = 0.2, .mostSelfSteer = 29.0});

    // Nor on pro, whatever the switches say
    k.exitAssist = true;
    k.brakeAssist = true;
    for (const char* preset : {"semi_pro", "assisted"}) {
        CHECK(keyTuning(k, preset).exitHelp);
        CHECK(keyTuning(k, preset).brakeHelp);
    }
    CHECK_FALSE(keyTuning(k, "pro").exitHelp);
    CHECK_FALSE(keyTuning(k, "pro").brakeHelp);

    WheelSettings w;
    w.rotationDeg = 540.0;
    w.steerDeadzone = 0.05;
    w.steerSmoothingS = 0.1;
    w.brakeGamma = 1.3;
    w.ffbGain = 1.5;
    w.ffbMinForce = 0.15;
    w.ffbCurve = 1.7;
    w.ffbFilterS = 0.02;
    w.ffbInvert = true;
    w.ffbCollisionGuard = false;
    w.ffbDownforceComp = 0.4;
    w.ffbDamping = 0.6;
    w.ffbKerb = 0.8;
    w.ffbAbs = 0.9;
    w.ffbSlip = 0.3;
    w.ffbShift = 0.45;
    const WheelTuning wheel = wheelTuning(w);
    CHECK(wheel.rotation == 540.0);
    CHECK(wheel.deadzone == 0.05);
    CHECK(wheel.smoothing == 0.1);
    CHECK(wheel.brakeGamma == 1.3);
    checkSame(ffbSettings(w), {.gain = 1.5,
                               .minForce = 0.15,
                               .curve = 1.7,
                               .filter = 0.02,
                               .invert = true,
                               .collisionGuard = false,
                               .downforceComp = 0.4,
                               .damping = 0.6,
                               .kerb = 0.8,
                               .abs = 0.9,
                               .slip = 0.3,
                               .shift = 0.45});

    // A car's own strength and minimum force come before the wheel's, and nothing else of it changes
    w.carForces["mine"] = {0.8, 0.03};
    checkSame(ffbSettings(w, "another"), ffbSettings(w));
    FfbSettings own = ffbSettings(w);
    own.gain = 0.8;
    own.minForce = 0.03;
    checkSame(ffbSettings(w, "mine"), own);
}

TEST_CASE("a base's own settings fill only what the player left alone") {
    WheelSettings own;
    own.rotationDeg = 720.0;
    own.steerSmoothingS = 0.1;
    const WheelSettings belt = wheelForBase(own, "belt_gear");
    CHECK(belt.type == "belt_gear");
    CHECK_FALSE(belt.typeChosen);
    CHECK(belt.rotationDeg == 720.0);
    CHECK(belt.steerSmoothingS == 0.1);
    CHECK(belt.steerDeadzone == 0.01);
    CHECK(belt.ffbMinForce == 0.05);
    // A type the player chose is theirs, even direct drive on a belt driven base
    WheelSettings chosen = withWheelType(WheelSettings{}, "direct_drive");
    const WheelSettings kept = wheelForBase(chosen, "belt_gear");
    CHECK(kept.type == "direct_drive");
    CHECK(kept.rotationDeg == 1080.0);
    CHECK(kept.steerDeadzone == 0.0);
    CHECK(kept.ffbMinForce == 0.0);
}

TEST_CASE("the aid preset picks the car's levels") {
    CarData car;
    car.pro = {.traction = 0, .tractionCut = 6, .abs = 0};
    car.semiPro = {.traction = 5, .tractionCut = 6, .abs = 5};
    car.assisted = {.traction = 8, .tractionCut = 9, .abs = 9};
    CHECK(aidLevels(car, "pro").traction == 0);
    CHECK(aidLevels(car, "semi_pro").abs == 5);
    CHECK(aidLevels(car, "assisted").tractionCut == 9);
    // Anything else: the default preset's
    CHECK(aidLevels(car, "").abs == 5);
}
