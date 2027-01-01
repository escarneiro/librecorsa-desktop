#include "input/driving_settings.hpp"


namespace lcd {

AssistTuning assistTuning(const AssistSliders& s) {
    return {.selfSteer = s.selfSteerStrength,
            .damping = s.dampingStrength,
            .calm = s.speedSensitivity,
            .gripMargin = s.slipLimitMargin,
            .mostSelfSteer = s.maxSelfSteerAngleDeg};
}

PadTuning padTuning(const PadSettings& p) {
    PadTuning out;
    out.steeringRate = p.steeringRate;
    out.deadzone = p.deadzone;
    out.outerDeadzone = p.outerDeadzone;
    out.linearity = p.linearity;
    out.throttleGamma = p.throttleGamma;
    out.brakeGamma = p.brakeGamma;
    out.pedalDeadzone = p.stickPedalDeadzone;
    out.steersRight = p.steerStick == "right";
    out.pedals = p.pedals;
    out.assist = assistTuning(p.assist);
    return out;
}

KeyTuning keyTuning(const KeyboardSettings& k, const std::string& preset) {
    KeyTuning out;
    out.throttleRise = k.throttleRiseS;
    out.brakeRise = k.brakeRiseS;
    out.steerRise = k.steerRiseS;
    out.steerReturn = k.steerReturnS;
    out.steerSensitivity = k.steerSensitivity;
    out.halfThrottle = k.halfThrottle;
    out.halfBrake = k.halfBrake;
    const bool helped = preset != "pro";
    out.exitHelp = helped && k.exitAssist;
    out.brakeHelp = helped && k.brakeAssist;
    out.helpStrength = k.pedalAssistStrength;
    out.assist = assistTuning(k.assist);
    return out;
}

WheelTuning wheelTuning(const WheelSettings& w) {
    return {.rotation = w.rotationDeg,
            .deadzone = w.steerDeadzone,
            .smoothing = w.steerSmoothingS,
            .brakeGamma = w.brakeGamma};
}

FfbSettings ffbSettings(const WheelSettings& w, const std::string& car) {
    const auto own = w.carForces.find(car);
    const CarForce force = own != w.carForces.end() ? own->second : CarForce{w.ffbGain, w.ffbMinForce};
    return {.gain = force.gain,
            .minForce = force.minForce,
            .curve = w.ffbCurve,
            .filter = w.ffbFilterS,
            .invert = w.ffbInvert,
            .collisionGuard = w.ffbCollisionGuard,
            .downforceComp = w.ffbDownforceComp,
            .damping = w.ffbDamping,
            .kerb = w.ffbKerb,
            .abs = w.ffbAbs,
            .slip = w.ffbSlip,
            .shift = w.ffbShift,
            .everyKerb = true};
}

WheelSettings wheelForBase(const WheelSettings& wheel, const std::string& baseType) {
    if (wheel.typeChosen)
        return wheel;
    const WheelSettings usual;
    WheelSettings base = withWheelType(usual, baseType);
    base.typeChosen = false;
    WheelSettings out = wheel;
    out.type = base.type;
    const auto take = [](double& value, double usualValue, double baseValue) {
        if (value == usualValue)
            value = baseValue;
    };
    take(out.rotationDeg, usual.rotationDeg, base.rotationDeg);
    take(out.steerDeadzone, usual.steerDeadzone, base.steerDeadzone);
    take(out.steerSmoothingS, usual.steerSmoothingS, base.steerSmoothingS);
    take(out.ffbMinForce, usual.ffbMinForce, base.ffbMinForce);
    return out;
}

AidLevels aidLevels(const CarData& car, const std::string& preset) {
    if (preset == "pro")
        return car.pro;
    if (preset == "assisted")
        return car.assisted;
    return car.semiPro;
}

} // namespace lcd
